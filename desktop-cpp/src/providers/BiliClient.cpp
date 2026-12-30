#include "providers/BiliClient.hpp"

#include "core/LyricsEngine.hpp"
#include "core/QualityLadder.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>

namespace arris {

namespace {

constexpr const char* kNavUrl = "https://api.bilibili.com/x/web-interface/nav";
constexpr const char* kSearchUrl = "https://api.bilibili.com/x/web-interface/wbi/search/type";
constexpr const char* kViewUrl = "https://api.bilibili.com/x/web-interface/view";
constexpr const char* kPlayUrl = "https://api.bilibili.com/x/player/playurl";
constexpr const char* kWbiPlayUrl = "https://api.bilibili.com/x/player/wbi/playurl";
constexpr const char* kPlayerV2Url = "https://api.bilibili.com/x/player/wbi/v2";
constexpr const char* kFingerUrl = "https://api.bilibili.com/x/frontend/finger/spi";
constexpr const char* kAudioInfoUrl = "https://www.bilibili.com/audio/music-service-c/web/song/info";
constexpr const char* kAudioUrl = "https://api.bilibili.com/audio/music-service-c/url";
constexpr const char* kAudioLyricUrl = "https://www.bilibili.com/audio/music-service-c/web/song/lyric";
constexpr const char* kSubtitleCdnBase = "https://aisubtitle.hdslb.com";
constexpr const char* kQrGenerateUrl = "https://passport.bilibili.com/x/passport-login/web/qrcode/generate";
constexpr const char* kQrPollUrl = "https://passport.bilibili.com/x/passport-login/web/qrcode/poll";

constexpr int kPollCodeSuccess = 0;
constexpr int kPollCodeExpired = 86038;
constexpr int kPollCodeScanned = 86090;
constexpr int kPollCodePending = 86101;
constexpr int kNavCodeNotLogin = -101;

constexpr int kDashIdDolby = 30250;
constexpr int kDashIdFlac = 30251;
constexpr int kSearchTimeoutMs = 5000;

const std::array<const char*, 5> kBiliRefererSuffixes = {
    "bilivideo.com",
    "bilivideo.cn",
    "hdslb.com",
    "bilibili.com",
    "akamaized.net",
};

const std::array<const char*, 5> kAuthCookieWhitelist = {
    "SESSDATA",
    "bili_jct",
    "DedeUserID",
    "DedeUserID__ckMd5",
    "sid",
};

// Bounded 64-entry LRU of learned PCDN hosts
struct LearnedHostCache {
    std::mutex mutex;
    std::list<QString> order; // front = most recently used
    std::unordered_map<QString, std::list<QString>::iterator> index;

    void touch(const QString& host) {
        std::lock_guard<std::mutex> lock(mutex);
        auto it = index.find(host);
        if (it != index.end()) {
            order.splice(order.begin(), order, it->second);
            return;
        }
        order.push_front(host);
        index[host] = order.begin();
        while (order.size() > BiliClient::kLearnedHostLimit) {
            const QString evicted = order.back();
            order.pop_back();
            index.erase(evicted);
        }
    }

    bool contains(const QString& host) {
        std::lock_guard<std::mutex> lock(mutex);
        auto it = index.find(host);
        if (it == index.end()) return false;
        order.splice(order.begin(), order, it->second);
        return true;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex);
        order.clear();
        index.clear();
    }

    size_t size() {
        std::lock_guard<std::mutex> lock(mutex);
        return order.size();
    }
};

LearnedHostCache& learnedHosts() {
    static LearnedHostCache cache;
    return cache;
}

bool hostMatchesSuffix(const QString& host, const char* suffix) {
    const QString s = QString::fromLatin1(suffix);
    return host == s || host.endsWith(QLatin1Char('.') + s);
}

QString extractLowerHost(const QString& rawUrl) {
    const QString trimmed = rawUrl.trimmed();
    if (!trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) &&
        !trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
        return {};
    }
    return QUrl(trimmed).host().trimmed().toLower();
}

int64_t nowMsUtc() {
    return QDateTime::currentMSecsSinceEpoch();
}

QString formatLrcStamp(int64_t ms) {
    const int64_t safe = ms < 0 ? 0 : ms;
    const int64_t totalCs = safe / 10;
    const int64_t cs = totalCs % 100;
    const int64_t totalSec = totalCs / 100;
    const int64_t sec = totalSec % 60;
    const int64_t min = totalSec / 60;
    return QStringLiteral("[%1:%2.%3]")
        .arg(min, 2, 10, QLatin1Char('0'))
        .arg(sec, 2, 10, QLatin1Char('0'))
        .arg(cs, 2, 10, QLatin1Char('0'));
}

QString stripNoteMarks(const QString& raw) {
    QString s = raw;
    s.remove(QChar(0x266A)); // ♪
    s.remove(QChar(0x266B)); // ♫
    return s.trimmed();
}

std::vector<QJsonObject> dashNodesFromValue(const QJsonValue& val) {
    std::vector<QJsonObject> out;
    if (val.isArray()) {
        const auto arr = val.toArray();
        out.reserve(static_cast<size_t>(arr.size()));
        for (const auto& item : arr) {
            if (item.isObject()) out.push_back(item.toObject());
        }
    } else if (val.isObject()) {
        out.push_back(val.toObject());
    }
    return out;
}

QString dashQualityLabel(const QString& codecs, int64_t bandwidth, BiliAudioKind kind) {
    if (kind == BiliAudioKind::Flac || codecs.contains(QStringLiteral("flac"), Qt::CaseInsensitive)) {
        return QStringLiteral("FLAC");
    }
    if (kind == BiliAudioKind::Dolby) {
        return QStringLiteral("杜比");
    }
    if (bandwidth >= 256'000) return QStringLiteral("320K");
    if (bandwidth >= 160'000) return QStringLiteral("192K");
    if (bandwidth >= 96'000) return QStringLiteral("128K");
    return QStringLiteral("未知");
}

QString dashContainer(const QString& mime, const QString& codecs, BiliAudioKind kind) {
    if (kind == BiliAudioKind::Flac || codecs.contains(QStringLiteral("flac"), Qt::CaseInsensitive)) {
        return QStringLiteral("flac");
    }
    if (kind == BiliAudioKind::Dolby) {
        return QStringLiteral("mp4");
    }
    if (mime.contains(QStringLiteral("flac"), Qt::CaseInsensitive)) {
        return QStringLiteral("flac");
    }
    return QStringLiteral("m4a");
}

std::optional<BiliStream> streamFromDashNode(const QJsonObject& node,
                                             BiliAudioKind defaultKind,
                                             int64_t nowMs) {
    QString url = node.value(QStringLiteral("baseUrl")).toString().trimmed();
    if (url.isEmpty()) {
        url = node.value(QStringLiteral("base_url")).toString().trimmed();
    }

    QStringList backups;
    auto collectBackups = [&](const QJsonArray& arr) {
        for (const auto& bv : arr) {
            const QString u = bv.toString().trimmed();
            if (!u.isEmpty() && u != url && !backups.contains(u)) {
                backups.push_back(u);
            }
        }
    };
    collectBackups(node.value(QStringLiteral("backupUrl")).toArray());
    collectBackups(node.value(QStringLiteral("backup_url")).toArray());

    if (url.isEmpty() && !backups.isEmpty()) {
        url = backups.takeFirst();
    }
    if (url.isEmpty()) return std::nullopt;

    const int streamId = node.value(QStringLiteral("id")).toInt(0);
    const int64_t bw = node.value(QStringLiteral("bandwidth")).toInteger(0);
    const QString mime = node.value(QStringLiteral("mimeType")).toString();
    const QString codecs = node.value(QStringLiteral("codecs")).toString();

    BiliAudioKind kind = defaultKind;
    if (streamId == kDashIdFlac || codecs.contains(QStringLiteral("flac"), Qt::CaseInsensitive)) {
        kind = BiliAudioKind::Flac;
    } else if (streamId == kDashIdDolby || codecs.contains(QStringLiteral("ec-3"), Qt::CaseInsensitive) ||
               codecs.contains(QStringLiteral("ac-3"), Qt::CaseInsensitive)) {
        kind = BiliAudioKind::Dolby;
    }

    BiliStream s;
    s.url = url;
    s.expiresAtMs = BiliClient::expiryFromUrl(url, std::nullopt, nowMs);
    s.qualityLabel = dashQualityLabel(codecs, bw, kind);
    s.brBps = bw;
    s.container = dashContainer(mime, codecs, kind);
    s.kind = kind;
    s.streamId = streamId;
    s.backupUrls = std::move(backups);
    return s;
}

QString canonicalAuthCookieName(const QString& name) {
    for (const char* allowed : kAuthCookieWhitelist) {
        const QString c = QString::fromLatin1(allowed);
        if (name.compare(c, Qt::CaseInsensitive) == 0) return c;
    }
    return {};
}

QString serializeCookieMap(const std::vector<std::pair<QString, QString>>& pairs) {
    QStringList out;
    out.reserve(static_cast<qsizetype>(pairs.size()));
    for (const auto& [k, v] : pairs) {
        out.push_back(k + QLatin1Char('=') + v);
    }
    return out.join(QStringLiteral("; "));
}

SongUrlResult failedResult(ResolveFailureKind kind,
                           const std::string& requestedLevel,
                           const QString& msg) {
    SongUrlResult r;
    r.ok = false;
    r.requestedLevel = requestedLevel;
    r.failure = kind;
    r.errorMessage = msg.toStdString();
    return r;
}

std::string levelFromAudioQn(int qn) {
    switch (qn) {
        case 3: return "lossless";
        case 2: return "exhigh";
        case 1: return "higher";
        default: return "standard";
    }
}

std::string levelFromAudioStream(const BiliStream& stream, int requestedQn) {
    int effectiveQn = (stream.actualQn >= 0) ? stream.actualQn : requestedQn;
    std::string level = levelFromAudioQn(effectiveQn);
    // Never claim lossless if actual container is not FLAC
    if (level == "lossless" && stream.container != QLatin1String("flac")) {
        if (stream.qualityLabel.startsWith(QLatin1String("320"))) return "exhigh";
        if (stream.qualityLabel.startsWith(QLatin1String("192"))) return "higher";
        return "standard";
    }
    return level;
}

std::string levelFromDashStream(const BiliStream& s) {
    if (s.kind == BiliAudioKind::Flac) {
        if (s.brBps >= QualityLadder::HIRES_BR_BPS) return "hires";
        return "lossless";
    }
    if (s.kind == BiliAudioKind::Dolby) return "dolby";
    if (s.brBps >= 256'000) return "exhigh";
    if (s.brBps >= 160'000) return "higher";
    return "standard";
}

QString biliMediaCacheKey(const QString& url) {
    const QString path = url.section(QLatin1Char('?'), 0, 0);
    const QString fileName = path.section(QLatin1Char('/'), -1);
    if (fileName.isEmpty() || !fileName.contains(QLatin1Char('.'))) return {};
    return QStringLiteral("bili:") + fileName;
}

QList<QByteArray> collectRawSetCookies(QNetworkReply* reply) {
    QList<QByteArray> out;
    if (!reply) return out;
    const QByteArray raw = reply->rawHeader("Set-Cookie");
    if (!raw.isEmpty()) {
        // Qt joins multiple Set-Cookie headers with '\n'
        const auto lines = raw.split('\n');
        for (const auto& line : lines) {
            const auto trimmed = line.trimmed();
            if (!trimmed.isEmpty()) out.push_back(trimmed);
        }
    }
    return out;
}

SongUrlResult buildDashUrlResult(const BiliStream& picked, const std::string& requestedLevel) {
    BiliClient::markStreamUrl(picked.url);
    for (const QString& backup : picked.backupUrls) {
        BiliClient::markStreamUrl(backup);
    }
    SongUrlResult r;
    r.ok = true;
    r.url = picked.url.toStdString();
    r.requestedLevel = requestedLevel;
    r.actualLevel = levelFromDashStream(picked);
    r.br = picked.brBps;
    r.type = picked.container.toStdString();
    r.expiresAtMs = picked.expiresAtMs;
    r.levelFromFile = (picked.kind != BiliAudioKind::Aac);
    r.httpHeaders = BiliClient::mediaHeaders();
    r.cacheKey = biliMediaCacheKey(picked.url).toStdString();
    return r;
}

} // namespace

// ---------------------------------------------------------------------------
// BiliWbi
// ---------------------------------------------------------------------------
namespace BiliWbi {

QString fileStem(const QString& urlOrKey) {
    const QString raw = urlOrKey.trimmed();
    if (raw.isEmpty()) return {};
    const qsizetype slash = raw.lastIndexOf(QLatin1Char('/'));
    const QString afterSlash = (slash >= 0) ? raw.mid(slash + 1) : raw;
    const qsizetype dot = afterSlash.lastIndexOf(QLatin1Char('.'));
    return (dot >= 0) ? afterSlash.left(dot) : afterSlash;
}

QString deriveMixinKey(const QString& imgKey, const QString& subKey) {
    const QString raw = fileStem(imgKey) + fileStem(subKey);
    if (raw.size() < static_cast<qsizetype>(kMixinKeyEncTab.size())) return {};
    QString out;
    out.reserve(kMixinKeyLen);
    for (int i = 0; i < kMixinKeyLen; ++i) {
        out.append(raw.at(kMixinKeyEncTab[static_cast<size_t>(i)]));
    }
    return out;
}

QString filterValue(const QString& value) {
    QString out;
    out.reserve(value.size());
    for (QChar ch : value) {
        if (ch == QLatin1Char('!') || ch == QLatin1Char('\'') ||
            ch == QLatin1Char('(') || ch == QLatin1Char(')') ||
            ch == QLatin1Char('*')) {
            continue;
        }
        out.append(ch);
    }
    return out;
}

QString formUrlEncode(const QString& value) {
    const QByteArray utf8 = value.toUtf8();
    QByteArray out;
    out.reserve(utf8.size() * 3);
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (unsigned char c : utf8) {
        const bool isUnreserved =
            (c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~' || c == '*';
        if (isUnreserved) {
            out.append(static_cast<char>(c));
        } else if (c == ' ') {
            out.append('+');
        } else {
            out.append('%');
            out.append(kHex[(c >> 4) & 0x0F]);
            out.append(kHex[c & 0x0F]);
        }
    }
    return QString::fromLatin1(out);
}

QString md5Hex(const QString& text) {
    const QByteArray digest = QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Md5);
    return QString::fromLatin1(digest.toHex());
}

QString signParams(const std::map<QString, QString>& params,
                   const QString& mixinKey,
                   int64_t unixSec) {
    std::map<QString, QString> merged;
    for (const auto& [k, v] : params) {
        if (k != QStringLiteral("wts") && k != QStringLiteral("w_rid")) {
            merged[k] = v;
        }
    }
    merged[QStringLiteral("wts")] = QString::number(unixSec);

    QStringList parts;
    parts.reserve(static_cast<qsizetype>(merged.size()));
    for (const auto& [k, v] : merged) {
        parts.push_back(k + QLatin1Char('=') + formUrlEncode(filterValue(v)));
    }
    const QString query = parts.join(QLatin1Char('&'));
    if (mixinKey.isEmpty()) return query;
    const QString rid = md5Hex(query + mixinKey);
    return query + QStringLiteral("&w_rid=") + rid;
}

} // namespace BiliWbi

// ---------------------------------------------------------------------------
// BiliClient Construction, Destruction & Session
// ---------------------------------------------------------------------------
BiliClient::BiliClient(QObject* parent)
    : QObject(parent),
      nam_(new QNetworkAccessManager(this)),
      directCnConnection_(true) {
    nam_->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
}

BiliClient::~BiliClient() {
    if (nam_) {
        const auto replies = nam_->findChildren<QNetworkReply*>();
        for (QNetworkReply* r : replies) {
            if (!r) continue;
            r->disconnect(this);
            r->abort();
        }
    }
}

void BiliClient::setDirectCnConnection(bool direct) {
    directCnConnection_ = direct;
    if (nam_) {
        nam_->setProxy(direct
                           ? QNetworkProxy(QNetworkProxy::NoProxy)
                           : QNetworkProxy(QNetworkProxy::DefaultProxy));
    }
}

bool BiliClient::directCnConnection() const {
    return directCnConnection_;
}

void BiliClient::setCookie(const QString& cookieStr) {
    const QString trimmed = cookieStr.trimmed();
    if (cookie_ != trimmed) {
        cookie_ = trimmed;
        wbiImgUrl_.clear();
        wbiSubUrl_.clear();
        wbiFetchedAtMs_ = 0;
        buvid3_.clear();
        buvid4_.clear();
    }
}

QString BiliClient::cookie() const {
    return cookie_;
}

bool BiliClient::hasSession() const {
    return !cookie_.isEmpty();
}

void BiliClient::clearSession() {
    cookie_.clear();
    wbiImgUrl_.clear();
    wbiSubUrl_.clear();
    wbiFetchedAtMs_ = 0;
    buvid3_.clear();
    buvid4_.clear();
}

QString BiliClient::extractDedeUserId() const {
    const auto parts = cookie_.split(QLatin1Char(';'));
    for (const QString& part : parts) {
        const QString p = part.trimmed();
        const qsizetype eq = p.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        if (p.left(eq).trimmed().compare(QLatin1String("DedeUserID"), Qt::CaseInsensitive) == 0) {
            const QString val = p.mid(eq + 1).trimmed();
            if (!val.isEmpty()) return val;
        }
    }
    return QStringLiteral("0");
}

// ---------------------------------------------------------------------------
// Host & Header Helpers
// ---------------------------------------------------------------------------
bool BiliClient::isBiliApiHost(const QString& host) {
    const QString h = host.trimmed().toLower();
    if (h.isEmpty()) return false;
    return hostMatchesSuffix(h, "bilibili.com");
}

bool BiliClient::isBiliRefererHost(const QString& host) {
    const QString h = host.trimmed().toLower();
    if (h.isEmpty()) return false;
    for (const char* suffix : kBiliRefererSuffixes) {
        if (hostMatchesSuffix(h, suffix)) return true;
    }
    return false;
}

bool BiliClient::isBiliMediaHost(const QString& host) {
    if (isBiliRefererHost(host)) return true;
    const QString h = host.trimmed().toLower();
    if (h.isEmpty()) return false;
    return learnedHosts().contains(h);
}

void BiliClient::markStreamUrl(const QString& url) {
    const QString host = extractLowerHost(url);
    if (host.isEmpty() || isBiliRefererHost(host)) return;
    learnedHosts().touch(host);
}

void BiliClient::clearLearnedHosts() {
    learnedHosts().clear();
}

size_t BiliClient::learnedHostCount() {
    return learnedHosts().size();
}

std::vector<std::pair<std::string, std::string>> BiliClient::mediaHeaders() {
    return {
        {"Referer", kReferer},
        {"User-Agent", kUserAgent},
    };
}

// ---------------------------------------------------------------------------
// Pure Parsing & Selection Helpers
// ---------------------------------------------------------------------------
std::optional<int64_t> BiliClient::parseAuidKeyword(const QString& keyword) {
    static const QRegularExpression kAuRegex(
        QStringLiteral(R"(^(?:https?://(?:www\.)?bilibili\.com/audio/)?au(\d+)(?:[/?#].*)?$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto m = kAuRegex.match(keyword.trimmed());
    if (!m.hasMatch()) return std::nullopt;
    bool ok = false;
    const int64_t id = m.captured(1).toLongLong(&ok);
    if (!ok || id <= 0) return std::nullopt;
    return id;
}

QString BiliClient::cleanHtmlTitle(const QString& raw) {
    static const QRegularExpression kEmTag(QStringLiteral("</?em[^>]*>"),
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kAnyTag(QStringLiteral("<[^>]+>"));
    QString s = raw;
    s.remove(kEmTag);
    s.remove(kAnyTag);
    // Decode named entities carefully (&amp; last so we never double-unescape)
    s.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    s.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return s.trimmed();
}

int64_t BiliClient::parseDurationMs(const QString& raw) {
    const QString text = raw.trimmed();
    if (text.isEmpty()) return 0;
    if (text.contains(QLatin1Char(':'))) {
        const auto parts = text.split(QLatin1Char(':'));
        int64_t acc = 0;
        for (const auto& p : parts) {
            bool ok = false;
            const int64_t v = p.trimmed().toLongLong(&ok);
            if (!ok || v < 0) return 0;
            acc = acc * 60 + v;
        }
        return acc * 1000;
    }
    bool ok = false;
    const int64_t sec = text.toLongLong(&ok);
    if (!ok || sec <= 0) return 0;
    return sec * 1000;
}

QString BiliClient::normalizeCoverUrl(const QString& raw) {
    const QString v = raw.trimmed();
    if (v.isEmpty()) return {};
    if (v.startsWith(QStringLiteral("//"))) return QStringLiteral("https:") + v;
    if (v.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)) {
        return QStringLiteral("https://") + v.mid(7);
    }
    return v;
}

std::optional<int64_t> BiliClient::deadlineOfUrl(const QString& url) {
    const qsizetype q = url.indexOf(QLatin1Char('?'));
    if (q < 0 || q + 1 >= url.size()) return std::nullopt;
    const QString rawQuery = url.mid(q + 1);
    const QString decoded = QUrl::fromPercentEncoding(rawQuery.toUtf8());
    const auto pairs = decoded.split(QLatin1Char('&'));
    for (const auto& pair : pairs) {
        const qsizetype eq = pair.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        if (pair.left(eq) != QStringLiteral("deadline")) continue;
        const QString val = pair.mid(eq + 1);
        QString digits;
        for (QChar ch : val) {
            if (ch.isDigit()) digits.append(ch);
            else break;
        }
        bool ok = false;
        const int64_t sec = digits.toLongLong(&ok);
        if (ok && sec > 0) return sec;
    }
    return std::nullopt;
}

int64_t BiliClient::expiryFromUrl(const QString& url,
                                  std::optional<int64_t> timeoutSeconds,
                                  int64_t nowMs) {
    const auto deadlineSec = deadlineOfUrl(url);
    if (deadlineSec && *deadlineSec > 0) {
        return (*deadlineSec * 1000) - kExpirySafetyMarginMs;
    }
    const int64_t ttlMs = (timeoutSeconds && *timeoutSeconds > 0)
        ? (*timeoutSeconds * 1000)
        : kDefaultTtlMs;
    return nowMs + ttlMs - kExpirySafetyMarginMs;
}

std::optional<BiliClient::ParsedSourceId> BiliClient::parseSourceId(
    const std::optional<std::string>& sourceId) {
    if (!sourceId) return std::nullopt;
    const QString v = QString::fromStdString(*sourceId).trimmed();
    if (v.isEmpty()) return std::nullopt;

    if (v.startsWith(QStringLiteral("au:"))) {
        bool ok = false;
        const int64_t auid = v.mid(3).toLongLong(&ok);
        if (!ok || auid <= 0) return std::nullopt;
        ParsedSourceId p;
        p.auid = auid;
        return p;
    }
    if (v.startsWith(QStringLiteral("bv:"))) {
        const auto parts = v.mid(3).split(QLatin1Char(':'));
        if (parts.isEmpty() || parts[0].trimmed().isEmpty()) return std::nullopt;
        ParsedSourceId p;
        p.bvid = parts[0].trimmed();
        if (parts.size() >= 2) {
            bool ok = false;
            const int64_t cid = parts[1].toLongLong(&ok);
            if (ok && cid > 0) p.cid = cid;
        }
        return p;
    }
    return std::nullopt;
}

std::vector<SongItem> BiliClient::parseSearchResponse(const QByteArray& jsonBody, int limit) {
    std::vector<SongItem> out;
    if (limit <= 0) return out;
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return out;

    const auto result = doc.object()
                            .value(QStringLiteral("data")).toObject()
                            .value(QStringLiteral("result")).toArray();
    for (const auto& v : result) {
        if (static_cast<int>(out.size()) >= limit) break;
        const auto item = v.toObject();
        if (item.value(QStringLiteral("type")).toString() != QStringLiteral("video")) continue;
        const QString bvid = item.value(QStringLiteral("bvid")).toString().trimmed();
        const int64_t aid = item.value(QStringLiteral("aid")).toInteger(0);
        if (bvid.isEmpty() || aid <= 0) continue;

        SongItem s;
        s.id = makeBiliVideoId(aid);
        s.name = cleanHtmlTitle(item.value(QStringLiteral("title")).toString()).toStdString();
        const QString author = cleanHtmlTitle(item.value(QStringLiteral("author")).toString());
        ArtistItem ar;
        ar.name = author.isEmpty() ? std::string("Bilibili") : author.toStdString();
        s.artists.push_back(std::move(ar));

        const QString pic = normalizeCoverUrl(item.value(QStringLiteral("pic")).toString());
        if (!pic.isEmpty()) {
            AlbumItem al;
            al.picUrl = pic.toStdString();
            s.album = std::move(al);
        }

        const auto durVal = item.value(QStringLiteral("duration"));
        const QString durStr = durVal.isString()
            ? durVal.toString()
            : QString::number(durVal.toInteger(0));
        const int64_t durMs = parseDurationMs(durStr);
        if (durMs > 0) s.durationMs = durMs;

        s.source = std::string(sourceKey(MusicSource::Bilibili));
        s.sourceId = QStringLiteral("bv:%1:0").arg(bvid).toStdString();
        out.push_back(std::move(s));
    }
    return out;
}

std::optional<SongItem> BiliClient::parseAudioInfoResponse(const QByteArray& jsonBody) {
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const auto root = doc.object();
    if (root.value(QStringLiteral("code")).toInt(-1) != 0) return std::nullopt;
    const auto data = root.value(QStringLiteral("data")).toObject();
    const int64_t auid = data.value(QStringLiteral("id")).toInteger(0);
    if (auid <= 0) return std::nullopt;

    SongItem s;
    s.id = makeBiliAudioId(auid);
    s.name = cleanHtmlTitle(data.value(QStringLiteral("title")).toString()).toStdString();
    QString author = cleanHtmlTitle(data.value(QStringLiteral("author")).toString());
    if (author.isEmpty()) author = cleanHtmlTitle(data.value(QStringLiteral("uname")).toString());
    ArtistItem ar;
    ar.name = author.isEmpty() ? std::string("Bilibili") : author.toStdString();
    s.artists.push_back(std::move(ar));

    const QString cover = normalizeCoverUrl(data.value(QStringLiteral("cover")).toString());
    if (!cover.isEmpty()) {
        AlbumItem al;
        al.picUrl = cover.toStdString();
        s.album = std::move(al);
    }

    const auto durVal = data.value(QStringLiteral("duration"));
    const int64_t durMs = parseDurationMs(
        durVal.isString() ? durVal.toString() : QString::number(durVal.toInteger(0)));
    if (durMs > 0) s.durationMs = durMs;

    s.source = std::string(sourceKey(MusicSource::Bilibili));
    s.sourceId = QStringLiteral("au:%1").arg(auid).toStdString();
    return s;
}

std::optional<int64_t> BiliClient::parseCidResponse(const QByteArray& jsonBody) {
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const auto data = doc.object().value(QStringLiteral("data")).toObject();
    const int64_t cid = data.value(QStringLiteral("cid")).toInteger(0);
    if (cid > 0) return cid;
    const auto pages = data.value(QStringLiteral("pages")).toArray();
    if (!pages.isEmpty()) {
        const int64_t p0 = pages.first().toObject().value(QStringLiteral("cid")).toInteger(0);
        if (p0 > 0) return p0;
    }
    return std::nullopt;
}

std::vector<BiliStream> BiliClient::parseDashAudios(const QByteArray& jsonBody, int64_t nowMs) {
    std::vector<BiliStream> out;
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return out;

    const auto dash = doc.object()
                          .value(QStringLiteral("data")).toObject()
                          .value(QStringLiteral("dash")).toObject();
    if (dash.isEmpty()) return out;

    // 1. Hi-Res FLAC (dash.flac.audio — single object or array)
    for (const auto& node : dashNodesFromValue(dash.value(QStringLiteral("flac")).toObject()
                                                   .value(QStringLiteral("audio")))) {
        if (auto s = streamFromDashNode(node, BiliAudioKind::Flac, nowMs)) {
            out.push_back(std::move(*s));
        }
    }

    // 2. Dolby Atmos (dash.dolby.audio — array or single object)
    for (const auto& node : dashNodesFromValue(dash.value(QStringLiteral("dolby")).toObject()
                                                   .value(QStringLiteral("audio")))) {
        if (auto s = streamFromDashNode(node, BiliAudioKind::Dolby, nowMs)) {
            out.push_back(std::move(*s));
        }
    }

    // 3. dash.audio[] — recognize 30251 (FLAC) / 30250 (Dolby) if present; sort AAC by bandwidth desc
    std::vector<BiliStream> aac;
    const auto audios = dash.value(QStringLiteral("audio")).toArray();
    for (const auto& item : audios) {
        if (!item.isObject()) continue;
        if (auto s = streamFromDashNode(item.toObject(), BiliAudioKind::Aac, nowMs)) {
            if (s->kind == BiliAudioKind::Flac || s->kind == BiliAudioKind::Dolby) {
                out.push_back(std::move(*s));
            } else {
                aac.push_back(std::move(*s));
            }
        }
    }
    std::stable_sort(aac.begin(), aac.end(), [](const BiliStream& a, const BiliStream& b) {
        return a.brBps > b.brBps;
    });
    for (auto& s : aac) out.push_back(std::move(s));
    return out;
}

std::optional<BiliStream> BiliClient::selectDashStream(const std::vector<BiliStream>& candidates,
                                                       const std::string& requestedLevel,
                                                       bool preferFlac) {
    if (candidates.empty()) return std::nullopt;

    const auto findKind = [&](BiliAudioKind kind) -> std::optional<BiliStream> {
        std::optional<BiliStream> best;
        for (const auto& c : candidates) {
            if (c.kind != kind) continue;
            if (!best || c.brBps > best->brBps) best = c;
        }
        return best;
    };

    const bool wantsDolby = (requestedLevel == "dolby");
    const bool wantsFlac = preferFlac && QualityLadder::isFlacTier(requestedLevel);

    if (wantsDolby) {
        if (auto d = findKind(BiliAudioKind::Dolby)) return d;
        if (preferFlac) {
            if (auto f = findKind(BiliAudioKind::Flac)) return f;
        }
    } else if (wantsFlac) {
        if (auto f = findKind(BiliAudioKind::Flac)) return f;
    }

    if (auto a = findKind(BiliAudioKind::Aac)) return a;
    if (auto f = findKind(BiliAudioKind::Flac)) return f;
    if (auto d = findKind(BiliAudioKind::Dolby)) return d;
    return candidates.front();
}

std::optional<BiliStream> BiliClient::parseAudioStreamResponse(const QByteArray& jsonBody,
                                                               int64_t nowMs) {
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const auto root = doc.object();
    if (root.value(QStringLiteral("code")).toInt(-1) != 0) return std::nullopt;
    const auto data = root.value(QStringLiteral("data")).toObject();
    const auto cdns = data.value(QStringLiteral("cdns")).toArray();

    QString picked;
    QStringList backups;
    for (const auto& v : cdns) {
        const QString u = v.toString().trimmed();
        if (u.isEmpty()) continue;
        if (picked.isEmpty()) picked = u;
        else if (u != picked) backups.push_back(u);
    }
    if (picked.isEmpty()) return std::nullopt;

    const int64_t timeoutSec = data.value(QStringLiteral("timeout")).toInteger(0);
    std::optional<int64_t> timeoutOpt;
    if (timeoutSec > 0) timeoutOpt = timeoutSec;

    BiliStream s;
    s.url = picked;
    s.expiresAtMs = expiryFromUrl(picked, timeoutOpt, nowMs);
    s.qualityLabel = qualityLabelFromFileName(picked);
    s.brBps = 0; // response carries file byte size, not bitrate
    s.container = containerFromUrl(picked);
    s.kind = (s.container == QStringLiteral("flac")) ? BiliAudioKind::Flac : BiliAudioKind::Aac;
    if (data.contains(QStringLiteral("type")) && !data.value(QStringLiteral("type")).isNull()) {
        s.actualQn = data.value(QStringLiteral("type")).toInt(-1);
    }
    s.backupUrls = std::move(backups);
    return s;
}

QString BiliClient::qualityLabelFromFileName(const QString& url) {
    static const QRegularExpression kRateRe(QStringLiteral(R"(-(\d+)k\.)"),
                                            QRegularExpression::CaseInsensitiveOption);
    const QString name = url.section(QLatin1Char('?'), 0, 0).section(QLatin1Char('/'), -1);
    const auto m = kRateRe.match(name);
    if (m.hasMatch()) return m.captured(1) + QLatin1Char('K');
    if (containerFromUrl(url) == QStringLiteral("flac")) return QStringLiteral("FLAC");
    return QStringLiteral("未知");
}

QString BiliClient::containerFromUrl(const QString& url) {
    const QString name = url.section(QLatin1Char('?'), 0, 0).section(QLatin1Char('/'), -1);
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot < 0 || dot + 1 >= name.size()) return QStringLiteral("m4a");
    return name.mid(dot + 1).toLower();
}

std::vector<int> BiliClient::audioQualityFallbackLadder(const std::string& requestedLevel) {
    int startQn = 2;
    if (QualityLadder::isFlacTier(requestedLevel) || requestedLevel == "dolby") {
        startQn = 3;
    } else if (requestedLevel == "exhigh") {
        startQn = 2;
    } else if (requestedLevel == "higher") {
        startQn = 1;
    } else {
        startQn = 0;
    }
    std::vector<int> ladder;
    for (int qn = startQn; qn >= 0; --qn) ladder.push_back(qn);
    return ladder;
}

// ---------------------------------------------------------------------------
// Subtitle -> LRC Helpers
// ---------------------------------------------------------------------------
std::vector<BiliSubtitleTrack> BiliClient::parseSubtitleTracks(const QByteArray& jsonBody) {
    std::vector<BiliSubtitleTrack> out;
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return out;
    const auto root = doc.object();
    if (root.value(QStringLiteral("code")).toInt(-1) != 0) return out;

    const auto subs = root.value(QStringLiteral("data")).toObject()
                          .value(QStringLiteral("subtitle")).toObject()
                          .value(QStringLiteral("subtitles")).toArray();
    for (const auto& item : subs) {
        const auto o = item.toObject();
        const QString lan = o.value(QStringLiteral("lan")).toString().trimmed();
        const QString url = o.value(QStringLiteral("subtitle_url")).toString().trimmed();
        if (lan.isEmpty() || url.isEmpty()) continue;

        BiliSubtitleTrack t;
        t.lan = lan;
        t.lanDoc = o.value(QStringLiteral("lan_doc")).toString().trimmed();
        t.url = url;
        t.isAi = lan.startsWith(QStringLiteral("ai-"), Qt::CaseInsensitive) ||
                 o.value(QStringLiteral("type")).toInt(0) == 1;
        out.push_back(std::move(t));
    }
    return out;
}

std::optional<BiliSubtitleTrack> BiliClient::pickSubtitleTrack(
    const std::vector<BiliSubtitleTrack>& tracks,
    const QStringList& preferredTags,
    bool allowAi) {
    if (tracks.empty()) return std::nullopt;
    for (const auto& rawTag : preferredTags) {
        const QString tag = rawTag.trimmed();
        if (tag.isEmpty()) continue;
        for (const auto& t : tracks) {
            if (t.lan.compare(tag, Qt::CaseInsensitive) == 0) return t;
        }
    }
    for (const auto& rawTag : preferredTags) {
        const QString primary = rawTag.trimmed().section(QLatin1Char('-'), 0, 0).toLower();
        if (primary.isEmpty()) continue;
        for (const auto& t : tracks) {
            if (t.lan.section(QLatin1Char('-'), 0, 0).toLower() == primary) return t;
        }
    }
    for (const auto& t : tracks) {
        if (!t.isAi) return t;
    }
    if (allowAi) return tracks.front();
    return std::nullopt;
}

QString BiliClient::normalizeSubtitleUrl(const QString& raw) {
    const QString u = raw.trimmed();
    if (u.isEmpty()) return {};
    if (u.startsWith(QStringLiteral("//"))) return QStringLiteral("https:") + u;
    if (u.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
        u.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
        return u;
    }
    if (u.startsWith(QLatin1Char('/'))) {
        return QString::fromLatin1(kSubtitleCdnBase) + u;
    }
    return {};
}

std::vector<BiliSubtitleCue> BiliClient::parseSubtitleCues(const QByteArray& jsonBody) {
    std::vector<BiliSubtitleCue> out;
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return out;
    const auto body = doc.object().value(QStringLiteral("body")).toArray();

    for (const auto& v : body) {
        const auto o = v.toObject();
        const QString content = o.value(QStringLiteral("content")).toString().trimmed();
        if (content.isEmpty() || !o.contains(QStringLiteral("from"))) continue;
        const double fromSec = o.value(QStringLiteral("from")).toDouble(-1.0);
        if (!std::isfinite(fromSec) || fromSec < 0.0) continue;
        const int64_t fromMs = static_cast<int64_t>(std::llround(fromSec * 1000.0));
        const double toSec = o.contains(QStringLiteral("to"))
            ? o.value(QStringLiteral("to")).toDouble(fromSec)
            : fromSec;
        const int64_t toMs = std::isfinite(toSec)
            ? std::max(fromMs, static_cast<int64_t>(std::llround(toSec * 1000.0)))
            : fromMs;

        BiliSubtitleCue cue;
        cue.fromMs = fromMs;
        cue.toMs = toMs;
        cue.text = content;
        cue.music = o.value(QStringLiteral("music")).toDouble(0.0);
        out.push_back(std::move(cue));
    }
    return out;
}

bool BiliClient::isLyricCue(const BiliSubtitleCue& cue) noexcept {
    return cue.music > kMusicConfidenceMin || cue.text.contains(QChar(0x266A));
}

std::vector<BiliSubtitleCue> BiliClient::filterLyricCues(
    const std::vector<BiliSubtitleCue>& cues) {
    if (cues.empty()) return {};
    std::vector<BiliSubtitleCue> kept;
    kept.reserve(std::min(cues.size(), static_cast<size_t>(kLyricCueMax)));
    for (const auto& cue : cues) {
        if (isLyricCue(cue)) kept.push_back(cue);
    }
    if (static_cast<int>(kept.size()) < kLyricCueMin) return {};
    const double ratio = static_cast<double>(kept.size()) / static_cast<double>(cues.size());
    if (ratio < kLyricRatioMin) return {};
    if (static_cast<int>(kept.size()) > kLyricCueMax) {
        kept.resize(static_cast<size_t>(kLyricCueMax));
    }
    return kept;
}

QString BiliClient::cuesToLrc(const std::vector<BiliSubtitleCue>& cues) {
    QString out;
    for (const auto& cue : cues) {
        const QString cleaned = stripNoteMarks(cue.text);
        if (cleaned.isEmpty()) continue;
        const QString stamp = formatLrcStamp(cue.fromMs);
        const auto lines = cleaned.split(QLatin1Char('\n'));
        for (const auto& line : lines) {
            const QString t = line.trimmed();
            if (!t.isEmpty()) out += stamp + t + QLatin1Char('\n');
        }
    }
    return out;
}

std::optional<QString> BiliClient::parseAudioLyricResponse(const QByteArray& jsonBody) {
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const auto root = doc.object();
    if (root.value(QStringLiteral("code")).toInt(-1) != 0) return std::nullopt;
    if (!root.contains(QStringLiteral("data"))) return std::nullopt;
    return root.value(QStringLiteral("data")).toString();
}

bool BiliClient::looksLikeUrl(const QString& value) {
    const QString v = value.trimmed();
    return v.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
           v.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive) ||
           v.startsWith(QStringLiteral("//"));
}

// ---------------------------------------------------------------------------
// Auth / Nav Parsing Helpers
// ---------------------------------------------------------------------------
std::optional<QrSession> BiliClient::parseQrGenerateResponse(const QByteArray& jsonBody) {
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const auto root = doc.object();
    if (root.value(QStringLiteral("code")).toInt(-1) != 0) return std::nullopt;
    const auto data = root.value(QStringLiteral("data")).toObject();
    const QString key = data.value(QStringLiteral("qrcode_key")).toString().trimmed();
    const QString url = data.value(QStringLiteral("url")).toString().trimmed();
    if (key.isEmpty() || url.isEmpty()) return std::nullopt;

    QrSession s;
    s.source = MusicSource::Bilibili;
    s.key = key;
    s.qrUrl = url;
    s.state = QrLoginState::Waiting;
    return s;
}

QString BiliClient::extractCookiesFromSetCookie(const QList<QByteArray>& rawSetCookieHeaders) {
    std::vector<std::pair<QString, QString>> found;
    auto upsert = [&](const QString& k, const QString& v) {
        for (auto& [ek, ev] : found) {
            if (ek == k) {
                ev = v;
                return;
            }
        }
        found.emplace_back(k, v);
    };

    for (const auto& header : rawSetCookieHeaders) {
        const QString line = QString::fromLatin1(header);
        const QString pair = line.section(QLatin1Char(';'), 0, 0).trimmed();
        const qsizetype eq = pair.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString name = canonicalAuthCookieName(pair.left(eq).trimmed());
        const QString value = pair.mid(eq + 1).trimmed(); // preserve raw percent-encoding!
        if (name.isEmpty() || value.isEmpty()) continue;
        upsert(name, value);
    }
    return serializeCookieMap(found);
}

QString BiliClient::extractCookiesFromUrl(const QString& url) {
    const qsizetype q = url.indexOf(QLatin1Char('?'));
    if (q < 0 || q + 1 >= url.size()) return {};
    const QString query = url.mid(q + 1).section(QLatin1Char('#'), 0, 0);
    std::vector<std::pair<QString, QString>> found;
    auto upsert = [&](const QString& k, const QString& v) {
        for (auto& [ek, ev] : found) {
            if (ek == k) {
                ev = v;
                return;
            }
        }
        found.emplace_back(k, v);
    };

    const auto parts = query.split(QLatin1Char('&'));
    for (const auto& part : parts) {
        const qsizetype eq = part.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString name = canonicalAuthCookieName(part.left(eq).trimmed());
        const QString value = part.mid(eq + 1).trimmed(); // raw non-URL-decoded!
        if (name.isEmpty() || value.isEmpty()) continue;
        upsert(name, value);
    }
    return serializeCookieMap(found);
}

QString BiliClient::mergeCookieStrings(const QString& baseCookie, const QString& extraCookie) {
    std::vector<std::pair<QString, QString>> merged;
    auto addFrom = [&](const QString& str) {
        const auto parts = str.split(QLatin1Char(';'));
        for (const auto& raw : parts) {
            const QString pair = raw.trimmed();
            const qsizetype eq = pair.indexOf(QLatin1Char('='));
            if (eq <= 0) continue;
            const QString name = canonicalAuthCookieName(pair.left(eq).trimmed());
            const QString value = pair.mid(eq + 1).trimmed();
            if (name.isEmpty() || value.isEmpty()) continue;
            bool updated = false;
            for (auto& [ek, ev] : merged) {
                if (ek == name) {
                    ev = value;
                    updated = true;
                    break;
                }
            }
            if (!updated) merged.emplace_back(name, value);
        }
    };
    addFrom(baseCookie);
    addFrom(extraCookie);
    return serializeCookieMap(merged);
}

BiliQrPollResult BiliClient::parseQrPollResponse(const QByteArray& jsonBody,
                                                 const QList<QByteArray>& rawSetCookieHeaders) {
    BiliQrPollResult res;
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        res.state = QrLoginState::Failed;
        res.message = QStringLiteral("响应不是有效 JSON");
        return res;
    }
    const auto root = doc.object();
    const int outer = root.value(QStringLiteral("code")).toInt(-1);
    if (outer != 0) {
        res.state = QrLoginState::Failed;
        res.message = QStringLiteral("顶层 code=%1 %2")
                          .arg(outer)
                          .arg(root.value(QStringLiteral("message")).toString())
                          .trimmed();
        return res;
    }
    const auto data = root.value(QStringLiteral("data")).toObject();
    if (!data.contains(QStringLiteral("code"))) {
        res.state = QrLoginState::Failed;
        res.message = QStringLiteral("缺少 data.code");
        return res;
    }

    const int code = data.value(QStringLiteral("code")).toInt(-1);
    switch (code) {
        case kPollCodePending:
            res.state = QrLoginState::Waiting;
            break;
        case kPollCodeScanned:
            res.state = QrLoginState::Scanned;
            break;
        case kPollCodeExpired:
            res.state = QrLoginState::Expired;
            break;
        case kPollCodeSuccess: {
            const QString fromHeader = extractCookiesFromSetCookie(rawSetCookieHeaders);
            const QString fromUrl = extractCookiesFromUrl(data.value(QStringLiteral("url")).toString());
            const QString merged = mergeCookieStrings(fromHeader, fromUrl);
            if (!merged.contains(QStringLiteral("SESSDATA="))) {
                res.state = QrLoginState::Failed;
                res.message = QStringLiteral("扫码成功但未收到 SESSDATA");
            } else {
                res.state = QrLoginState::Success;
                res.cookieHeader = merged;
                res.timestampMs = data.value(QStringLiteral("timestamp")).toInteger(0);
            }
            break;
        }
        default:
            res.state = QrLoginState::Failed;
            res.message = QStringLiteral("未知 data.code=%1 %2")
                              .arg(code)
                              .arg(data.value(QStringLiteral("message")).toString())
                              .trimmed();
            break;
    }
    return res;
}

AccountProfile BiliClient::parseNavResponse(const QByteArray& jsonBody,
                                            QString* wbiImgUrlOut,
                                            QString* wbiSubUrlOut,
                                            int* apiCodeOut) {
    AccountProfile p;
    p.source = MusicSource::Bilibili;
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (apiCodeOut) *apiCodeOut = -999;
        return p;
    }
    const auto root = doc.object();
    const int code = root.value(QStringLiteral("code")).toInt(-1);
    if (apiCodeOut) *apiCodeOut = code;
    const auto data = root.value(QStringLiteral("data")).toObject();

    const auto wbi = data.value(QStringLiteral("wbi_img")).toObject();
    if (wbiImgUrlOut) *wbiImgUrlOut = wbi.value(QStringLiteral("img_url")).toString().trimmed();
    if (wbiSubUrlOut) *wbiSubUrlOut = wbi.value(QStringLiteral("sub_url")).toString().trimmed();

    const bool isLogin = data.value(QStringLiteral("isLogin")).toBool(false);
    if (code == 0 && isLogin) {
        p.loggedIn = true;
        const int64_t mid = data.value(QStringLiteral("mid")).toInteger(0);
        p.userId = mid > 0 ? QString::number(mid) : QString{};
        p.nickname = data.value(QStringLiteral("uname")).toString();
        p.avatarUrl = normalizeCoverUrl(data.value(QStringLiteral("face")).toString());
        const int vipType = data.value(QStringLiteral("vipType")).toInt(0);
        const int vipStatus = data.value(QStringLiteral("vipStatus")).toInt(0);
        p.isVip = (vipStatus == 1 && vipType >= 1);
        if (p.isVip) {
            p.vipLabel = (vipType >= 2) ? QStringLiteral("年度大会员") : QStringLiteral("大会员");
        }
        p.vipExpireMs = data.value(QStringLiteral("vipDueDate")).toInteger(0);
    } else if (code == kNavCodeNotLogin || (code == 0 && !isLogin)) {
        p.loggedIn = false;
        p.sessionExpired = (code == kNavCodeNotLogin);
    }
    return p;
}

// ---------------------------------------------------------------------------
// Request Builder (Cookie ONLY to *.bilibili.com)
// ---------------------------------------------------------------------------
QNetworkRequest BiliClient::makeRequest(const QUrl& url,
                                        bool includeCookie,
                                        bool includeOrigin,
                                        int timeoutMs) const {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    const QString host = url.host().toLower();
    if (isBiliRefererHost(host)) {
        req.setRawHeader("Referer", kReferer);
    }
    if (includeOrigin && isBiliApiHost(host)) {
        req.setRawHeader("Origin", kOrigin);
    }
    if (includeCookie && isBiliApiHost(host)) {
        QString cookieHeader = cookie_;
        if (!buvid3_.isEmpty() && !cookieHeader.contains(QStringLiteral("buvid3="))) {
            if (!cookieHeader.isEmpty()) cookieHeader += QStringLiteral("; ");
            cookieHeader += QStringLiteral("buvid3=") + buvid3_;
        }
        if (!buvid4_.isEmpty() && !cookieHeader.contains(QStringLiteral("buvid4="))) {
            if (!cookieHeader.isEmpty()) cookieHeader += QStringLiteral("; ");
            cookieHeader += QStringLiteral("buvid4=") + buvid4_;
        }
        if (!cookieHeader.isEmpty()) {
            req.setRawHeader("Cookie", cookieHeader.toUtf8());
        }
    }
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : 15000);
    return req;
}

void BiliClient::ensureWbiKeys(
    bool forceRefresh,
    std::function<void(const QString& imgUrl, const QString& subUrl)> callback,
    int timeoutMs) {
    const int64_t now = nowMsUtc();
    if (!forceRefresh && !wbiImgUrl_.isEmpty() && !wbiSubUrl_.isEmpty() &&
        (now - wbiFetchedAtMs_ < kWbiKeyTtlMs)) {
        if (callback) callback(wbiImgUrl_, wbiSubUrl_);
        return;
    }
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(QUrl(QString::fromLatin1(kNavUrl)), true, true, timeoutMs));
    connect(reply, &QNetworkReply::finished, this, [self, reply, callback = std::move(callback)]() {
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (!self) return;
        QString img, sub;
        if (err == QNetworkReply::NoError) {
            parseNavResponse(body, &img, &sub, nullptr);
            if (!img.isEmpty() && !sub.isEmpty()) {
                self->wbiImgUrl_ = img;
                self->wbiSubUrl_ = sub;
                self->wbiFetchedAtMs_ = nowMsUtc();
            }
        }
        if (callback) callback(self->wbiImgUrl_, self->wbiSubUrl_);
    });
}

void BiliClient::ensureBuvid3(std::function<void(const QString& buvid3)> callback, int timeoutMs) {
    if (!buvid3_.isEmpty()) {
        if (callback) callback(buvid3_);
        return;
    }
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(QUrl(QString::fromLatin1(kFingerUrl)), false, true, timeoutMs));
    connect(reply, &QNetworkReply::finished, this, [self, reply, callback = std::move(callback)]() {
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (!self) return;
        if (err == QNetworkReply::NoError) {
            const QJsonObject data = QJsonDocument::fromJson(body).object()
                                         .value(QStringLiteral("data")).toObject();
            const QString b3 = data.value(QStringLiteral("b_3")).toString().trimmed();
            const QString b4 = data.value(QStringLiteral("b_4")).toString().trimmed();
            if (!b3.isEmpty()) self->buvid3_ = b3;
            if (!b4.isEmpty()) self->buvid4_ = b4;
        }
        if (callback) callback(self->buvid3_);
    });
}

// ---------------------------------------------------------------------------
// Async Search
// ---------------------------------------------------------------------------
void BiliClient::searchVideos(const QString& keyword, int limit, SearchCallback callback) {
    const QString kw = keyword.trimmed();
    if (kw.isEmpty() || limit <= 0) {
        if (callback) callback({}, {});
        return;
    }
    if (const auto auid = parseAuidKeyword(kw)) {
        QUrl url(QString::fromLatin1(kAudioInfoUrl));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("sid"), QString::number(*auid));
        url.setQuery(q);
        QPointer<BiliClient> self(this);
        auto* reply = nam_->get(makeRequest(url, true, true, kSearchTimeoutMs));
        connect(reply, &QNetworkReply::finished, this,
                [self, reply, callback = std::move(callback)]() {
                    const auto err = reply->error();
                    const QString errStr = reply->errorString();
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (!self) return;
                    if (err != QNetworkReply::NoError) {
                        if (callback) callback({}, errStr);
                        return;
                    }
                    if (auto song = parseAudioInfoResponse(body)) {
                        if (callback) callback({std::move(*song)}, {});
                    } else {
                        if (callback) callback({}, QStringLiteral("未找到该 B 站音频"));
                    }
                });
        return;
    }
    searchVideosSigned(kw, limit, true, std::move(callback));
}

void BiliClient::searchVideosSigned(const QString& keyword,
                                    int limit,
                                    bool allowRefresh,
                                    SearchCallback callback) {
    struct PrepState {
        int remaining = 2;
        QString imgUrl;
        QString subUrl;
        SearchCallback callback;
    };
    auto prep = std::make_shared<PrepState>();
    prep->callback = std::move(callback);

    QPointer<BiliClient> self(this);
    auto proceed = [self, prep, keyword, limit, allowRefresh]() {
        if (!self) return;
        if (--prep->remaining > 0) return;

        const QString mixin = BiliWbi::deriveMixinKey(prep->imgUrl, prep->subUrl);
        if (mixin.isEmpty()) {
            if (prep->callback) {
                prep->callback({}, QStringLiteral("获取 B 站 WBI 签名密钥失败"));
            }
            return;
        }

        const std::map<QString, QString> params = {
            {QStringLiteral("search_type"), QStringLiteral("video")},
            {QStringLiteral("keyword"), keyword},
            {QStringLiteral("page_size"), QString::number(std::clamp(limit, 1, 50))},
        };
        const QString signedQuery =
            BiliWbi::signParams(params, mixin, QDateTime::currentSecsSinceEpoch());
        const QUrl url(QString::fromLatin1(kSearchUrl) + QLatin1Char('?') + signedQuery);
        auto* reply = self->nam_->get(self->makeRequest(url, true, true, kSearchTimeoutMs));
        auto cb = std::move(prep->callback);
        connect(reply, &QNetworkReply::finished, self,
                [self, reply, keyword, limit, allowRefresh, cb = std::move(cb)]() mutable {
                    const int httpCode = reply->attribute(
                        QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const auto err = reply->error();
                    const QString errStr = reply->errorString();
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (!self) return;
                    if ((httpCode == 412 || httpCode == 403) && allowRefresh) {
                        self->searchVideosSigned(keyword, limit, false, std::move(cb));
                        return;
                    }
                    if (err != QNetworkReply::NoError) {
                        if (cb) cb({}, errStr);
                        return;
                    }
                    const auto doc = QJsonDocument::fromJson(body);
                    const int code = doc.object().value(QStringLiteral("code")).toInt(0);
                    if ((code == -403 || code == -352) && allowRefresh) {
                        self->searchVideosSigned(keyword, limit, false, std::move(cb));
                        return;
                    }
                    if (code != 0) {
                        if (cb) cb({}, QStringLiteral("B 站搜索失败 (code=%1)").arg(code));
                        return;
                    }
                    if (cb) cb(parseSearchResponse(body, limit), {});
                });
    };

    ensureWbiKeys(!allowRefresh,
                  [prep, proceed](const QString& imgUrl, const QString& subUrl) {
                      prep->imgUrl = imgUrl;
                      prep->subUrl = subUrl;
                      proceed();
                  },
                  kSearchTimeoutMs);

    ensureBuvid3([proceed](const QString&) {
        proceed();
    }, kSearchTimeoutMs);
}

// ---------------------------------------------------------------------------
// Async Play URL Resolution
// ---------------------------------------------------------------------------
void BiliClient::resolvePlayUrl(const SongItem& song,
                                const std::string& requestedLevel,
                                bool preferFlac,
                                PlayUrlCallback callback) {
    const auto payload = parseSourceId(song.sourceId);
    if (!payload) {
        if (callback) {
            callback(failedResult(ResolveFailureKind::Unresolvable, requestedLevel,
                                  QStringLiteral("无效的 B 站曲目标识")));
        }
        return;
    }

    if (payload->isAudioZone()) {
        auto ladder = audioQualityFallbackLadder(requestedLevel);
        resolveAudioZoneStream(*payload->auid, requestedLevel, std::move(ladder), 0,
                               std::move(callback));
        return;
    }

    const QString bvid = payload->bvid;
    if (payload->cid && *payload->cid > 0) {
        resolveVideoDashStream(bvid, *payload->cid, requestedLevel, preferFlac,
                               std::move(callback));
        return;
    }

    QUrl viewUrl(QString::fromLatin1(kViewUrl));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("bvid"), bvid);
    viewUrl.setQuery(q);
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(viewUrl, true, true));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, bvid, requestedLevel, preferFlac,
             callback = std::move(callback)]() mutable {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (!self) return;
                if (err != QNetworkReply::NoError) {
                    if (callback) {
                        callback(failedResult(ResolveFailureKind::Network, requestedLevel, errStr));
                    }
                    return;
                }
                const auto cid = parseCidResponse(body);
                if (!cid || *cid <= 0) {
                    if (callback) {
                        callback(failedResult(ResolveFailureKind::Unresolvable, requestedLevel,
                                              QStringLiteral("无法获取视频 cid")));
                    }
                    return;
                }
                self->resolveVideoDashStream(bvid, *cid, requestedLevel, preferFlac,
                                             std::move(callback));
            });
}

void BiliClient::resolveAudioZoneStream(int64_t auid,
                                        const std::string& requestedLevel,
                                        std::vector<int> qnLadder,
                                        size_t idx,
                                        PlayUrlCallback callback) {
    if (idx >= qnLadder.size()) {
        if (callback) {
            callback(failedResult(ResolveFailureKind::Unresolvable, requestedLevel,
                                  QStringLiteral("B 站音频区无可用播放地址")));
        }
        return;
    }
    const int qn = qnLadder[idx];
    QUrl url(QString::fromLatin1(kAudioUrl));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("songid"), QString::number(auid));
    q.addQueryItem(QStringLiteral("quality"), QString::number(qn));
    q.addQueryItem(QStringLiteral("privilege"), QStringLiteral("2"));
    q.addQueryItem(QStringLiteral("mid"), extractDedeUserId());
    q.addQueryItem(QStringLiteral("platform"), QStringLiteral("pc"));
    url.setQuery(q);

    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(url, true, true));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, auid, requestedLevel, qnLadder = std::move(qnLadder), idx, qn,
             callback = std::move(callback)]() mutable {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (!self) return;
                // Short-circuit immediately on network error instead of 4x15s retries
                if (err != QNetworkReply::NoError) {
                    if (callback) {
                        callback(failedResult(ResolveFailureKind::Network, requestedLevel, errStr));
                    }
                    return;
                }
                if (auto stream = parseAudioStreamResponse(body, nowMsUtc())) {
                    markStreamUrl(stream->url);
                    SongUrlResult r;
                    r.ok = true;
                    r.url = stream->url.toStdString();
                    r.requestedLevel = requestedLevel;
                    r.actualLevel = levelFromAudioStream(*stream, qn);
                    r.br = stream->brBps;
                    r.type = stream->container.toStdString();
                    r.expiresAtMs = stream->expiresAtMs;
                    r.levelFromFile = true;
                    r.httpHeaders = mediaHeaders();
                    r.cacheKey = biliMediaCacheKey(stream->url).toStdString();
                    if (callback) callback(r);
                    return;
                }
                self->resolveAudioZoneStream(auid, requestedLevel, std::move(qnLadder), idx + 1,
                                             std::move(callback));
            });
}

void BiliClient::resolveVideoDashStream(const QString& bvid,
                                        int64_t cid,
                                        const std::string& requestedLevel,
                                        bool preferFlac,
                                        PlayUrlCallback callback) {
    QPointer<BiliClient> self(this);
    if (!hasSession()) {
        ensureBuvid3([self, bvid, cid, requestedLevel, preferFlac,
                      callback = std::move(callback)](const QString&) mutable {
            if (!self) return;
            self->fetchVideoDashLegacy(bvid, cid, requestedLevel, preferFlac, std::move(callback));
        });
        return;
    }

    // Logged in: try WBI-signed /x/player/wbi/playurl for VIP Hi-Res FLAC (30251) / Dolby (30250)
    struct DashPrep {
        int remaining = 2;
        QString imgUrl;
        QString subUrl;
        PlayUrlCallback callback;
    };
    auto prep = std::make_shared<DashPrep>();
    prep->callback = std::move(callback);

    auto proceed = [self, prep, bvid, cid, requestedLevel, preferFlac]() {
        if (!self) return;
        if (--prep->remaining > 0) return;

        const QString mixin = BiliWbi::deriveMixinKey(prep->imgUrl, prep->subUrl);
        if (mixin.isEmpty()) {
            self->fetchVideoDashLegacy(bvid, cid, requestedLevel, preferFlac,
                                       std::move(prep->callback));
            return;
        }

        const std::map<QString, QString> params = {
            {QStringLiteral("bvid"), bvid},
            {QStringLiteral("cid"), QString::number(cid)},
            {QStringLiteral("fnval"), QStringLiteral("4048")},
            {QStringLiteral("fnver"), QStringLiteral("0")},
            {QStringLiteral("fourk"), QStringLiteral("1")},
        };
        const QString signedQuery =
            BiliWbi::signParams(params, mixin, QDateTime::currentSecsSinceEpoch());
        const QUrl url(QString::fromLatin1(kWbiPlayUrl) + QLatin1Char('?') + signedQuery);

        auto* reply = self->nam_->get(self->makeRequest(url, true, true));
        auto cb = std::move(prep->callback);
        connect(reply, &QNetworkReply::finished, self,
                [self, reply, bvid, cid, requestedLevel, preferFlac, cb = std::move(cb)]() mutable {
                    const auto err = reply->error();
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (!self) return;
                    if (err == QNetworkReply::NoError) {
                        const auto candidates = parseDashAudios(body, nowMsUtc());
                        if (const auto picked = selectDashStream(candidates, requestedLevel, preferFlac)) {
                            if (cb) cb(buildDashUrlResult(*picked, requestedLevel));
                            return;
                        }
                    }
                    // Fallback to legacy unsigned /x/player/playurl
                    self->fetchVideoDashLegacy(bvid, cid, requestedLevel, preferFlac, std::move(cb));
                });
    };

    ensureWbiKeys(false, [prep, proceed](const QString& imgUrl, const QString& subUrl) {
        prep->imgUrl = imgUrl;
        prep->subUrl = subUrl;
        proceed();
    });
    ensureBuvid3([proceed](const QString&) {
        proceed();
    });
}

void BiliClient::fetchVideoDashLegacy(const QString& bvid,
                                      int64_t cid,
                                      const std::string& requestedLevel,
                                      bool preferFlac,
                                      PlayUrlCallback callback) {
    QUrl url(QString::fromLatin1(kPlayUrl));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("bvid"), bvid);
    q.addQueryItem(QStringLiteral("cid"), QString::number(cid));
    q.addQueryItem(QStringLiteral("fnval"), QStringLiteral("4048"));
    q.addQueryItem(QStringLiteral("fnver"), QStringLiteral("0"));
    q.addQueryItem(QStringLiteral("fourk"), QStringLiteral("1"));
    url.setQuery(q);

    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(url, true, true));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, requestedLevel, preferFlac, callback = std::move(callback)]() {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (!self) return;
                if (err != QNetworkReply::NoError) {
                    if (callback) {
                        callback(failedResult(ResolveFailureKind::Network, requestedLevel, errStr));
                    }
                    return;
                }
                const auto candidates = parseDashAudios(body, nowMsUtc());
                const auto picked = selectDashStream(candidates, requestedLevel, preferFlac);
                if (!picked) {
                    if (callback) {
                        callback(failedResult(ResolveFailureKind::Unresolvable, requestedLevel,
                                              QStringLiteral("未找到可用音频流")));
                    }
                    return;
                }
                if (callback) callback(buildDashUrlResult(*picked, requestedLevel));
            });
}

// ---------------------------------------------------------------------------
// Async Lyrics (Audio Zone LRC / Video Subtitles -> LRC)
// ---------------------------------------------------------------------------
void BiliClient::fetchLyrics(const SongItem& song, LyricsCallback callback) {
    const auto payload = parseSourceId(song.sourceId);
    if (!payload) {
        if (callback) callback(std::nullopt, QStringLiteral("无效的 B 站曲目标识"));
        return;
    }
    if (payload->isAudioZone()) {
        fetchAudioZoneLyric(*payload->auid, std::move(callback));
        return;
    }
    const QString bvid = payload->bvid;
    if (payload->cid && *payload->cid > 0) {
        fetchVideoSubtitleLyric(bvid, *payload->cid, std::move(callback));
        return;
    }
    QUrl viewUrl(QString::fromLatin1(kViewUrl));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("bvid"), bvid);
    viewUrl.setQuery(q);
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(viewUrl, true, true));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, bvid, callback = std::move(callback)]() mutable {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (!self) return;
                if (err != QNetworkReply::NoError) {
                    if (callback) callback(std::nullopt, errStr);
                    return;
                }
                const auto cid = parseCidResponse(body);
                if (!cid || *cid <= 0) {
                    if (callback) callback(std::nullopt, QStringLiteral("无法获取视频 cid"));
                    return;
                }
                self->fetchVideoSubtitleLyric(bvid, *cid, std::move(callback));
            });
}

void BiliClient::fetchAudioZoneLyric(int64_t auid, LyricsCallback callback) {
    QUrl url(QString::fromLatin1(kAudioLyricUrl));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("sid"), QString::number(auid));
    url.setQuery(q);
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(url, true, true));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, callback = std::move(callback)]() mutable {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (!self) return;
                if (err != QNetworkReply::NoError) {
                    if (callback) callback(std::nullopt, errStr);
                    return;
                }
                const auto data = parseAudioLyricResponse(body);
                if (!data || data->trimmed().isEmpty()) {
                    if (callback) callback(std::nullopt, {});
                    return;
                }
                if (looksLikeUrl(*data)) {
                    const QString lrcUrl = normalizeSubtitleUrl(*data);
                    if (lrcUrl.isEmpty()) {
                        if (callback) callback(std::nullopt, {});
                        return;
                    }
                    self->fetchPlainLrcUrl(lrcUrl, std::move(callback));
                    return;
                }
                LyricBundle bundle = buildBundle(*data);
                if (callback) {
                    if (bundle.empty()) callback(std::nullopt, {});
                    else callback(std::move(bundle), {});
                }
            });
}

void BiliClient::fetchPlainLrcUrl(const QString& url, LyricsCallback callback) {
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(QUrl(url), false, false));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, callback = std::move(callback)]() {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (!self) return;
                if (err != QNetworkReply::NoError) {
                    if (callback) callback(std::nullopt, errStr);
                    return;
                }
                const QString text = QString::fromUtf8(body);
                LyricBundle bundle = buildBundle(text);
                if (callback) {
                    if (bundle.empty()) callback(std::nullopt, {});
                    else callback(std::move(bundle), {});
                }
            });
}

void BiliClient::fetchVideoSubtitleLyric(const QString& bvid,
                                         int64_t cid,
                                         LyricsCallback callback) {
    struct SubPrep {
        int remaining = 2;
        QString imgUrl;
        QString subUrl;
        LyricsCallback callback;
    };
    auto prep = std::make_shared<SubPrep>();
    prep->callback = std::move(callback);

    QPointer<BiliClient> self(this);
    auto proceed = [self, prep, bvid, cid]() {
        if (!self) return;
        if (--prep->remaining > 0) return;

        const QString mixin = BiliWbi::deriveMixinKey(prep->imgUrl, prep->subUrl);
        QUrl url;
        if (!mixin.isEmpty()) {
            const std::map<QString, QString> params = {
                {QStringLiteral("bvid"), bvid},
                {QStringLiteral("cid"), QString::number(cid)},
            };
            const QString signedQuery =
                BiliWbi::signParams(params, mixin, QDateTime::currentSecsSinceEpoch());
            url = QUrl(QString::fromLatin1(kPlayerV2Url) + QLatin1Char('?') + signedQuery);
        } else {
            url = QUrl(QString::fromLatin1(kPlayerV2Url));
            QUrlQuery q;
            q.addQueryItem(QStringLiteral("bvid"), bvid);
            q.addQueryItem(QStringLiteral("cid"), QString::number(cid));
            url.setQuery(q);
        }

        auto cb = std::move(prep->callback);
        auto* reply = self->nam_->get(self->makeRequest(url, true, true));
        connect(reply, &QNetworkReply::finished, self,
                [self, reply, cb = std::move(cb)]() mutable {
                    const auto err = reply->error();
                    const QString errStr = reply->errorString();
                    const QByteArray body = reply->readAll();
                    reply->deleteLater();
                    if (!self) return;
                    if (err != QNetworkReply::NoError) {
                        if (cb) cb(std::nullopt, errStr);
                        return;
                    }
                    const auto tracks = parseSubtitleTracks(body);
                    const auto chosen = pickSubtitleTrack(tracks);
                    if (!chosen) {
                        if (cb) cb(std::nullopt, {});
                        return;
                    }
                    const QString subUrl = normalizeSubtitleUrl(chosen->url);
                    if (subUrl.isEmpty()) {
                        if (cb) cb(std::nullopt, {});
                        return;
                    }
                    auto* subReply = self->nam_->get(self->makeRequest(QUrl(subUrl), false, false));
                    connect(subReply, &QNetworkReply::finished, self,
                            [self, subReply, cb = std::move(cb)]() {
                                const auto subErr = subReply->error();
                                const QString subErrStr = subReply->errorString();
                                const QByteArray subBody = subReply->readAll();
                                subReply->deleteLater();
                                if (!self) return;
                                if (subErr != QNetworkReply::NoError) {
                                    if (cb) cb(std::nullopt, subErrStr);
                                    return;
                                }
                                const auto cues = parseSubtitleCues(subBody);
                                const auto lyricCues = filterLyricCues(cues);
                                if (lyricCues.empty()) {
                                    if (cb) cb(std::nullopt, {});
                                    return;
                                }
                                const QString lrc = cuesToLrc(lyricCues);
                                LyricBundle bundle = buildBundle(lrc);
                                if (cb) {
                                    if (bundle.empty()) cb(std::nullopt, {});
                                    else cb(std::move(bundle), {});
                                }
                            });
                });
    };

    ensureWbiKeys(false, [prep, proceed](const QString& imgUrl, const QString& subUrl) {
        prep->imgUrl = imgUrl;
        prep->subUrl = subUrl;
        proceed();
    });
    ensureBuvid3([proceed](const QString&) {
        proceed();
    });
}

// ---------------------------------------------------------------------------
// Async QR Login & Account Profile
// ---------------------------------------------------------------------------
void BiliClient::startQrLogin(QrStartCallback callback) {
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(QUrl(QString::fromLatin1(kQrGenerateUrl)), false, true));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, callback = std::move(callback)]() {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (!self) return;
                QrSession fail;
                fail.source = MusicSource::Bilibili;
                fail.state = QrLoginState::Failed;
                if (err != QNetworkReply::NoError) {
                    fail.message = errStr;
                    if (callback) callback(fail);
                    return;
                }
                if (auto session = parseQrGenerateResponse(body)) {
                    if (callback) callback(*session);
                } else {
                    fail.message = QStringLiteral("解析 B 站登录二维码失败");
                    if (callback) callback(fail);
                }
            });
}

void BiliClient::pollQrLogin(const QString& qrcodeKey, QrPollCallback callback) {
    if (qrcodeKey.trimmed().isEmpty()) {
        BiliQrPollResult fail;
        fail.state = QrLoginState::Failed;
        fail.message = QStringLiteral("qrcode_key 为空");
        if (callback) callback(fail);
        return;
    }
    QUrl url(QString::fromLatin1(kQrPollUrl));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("qrcode_key"), qrcodeKey.trimmed());
    url.setQuery(q);
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(url, false, true));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, callback = std::move(callback)]() {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                const auto setCookies = collectRawSetCookies(reply);
                reply->deleteLater();
                if (!self) return;
                if (err != QNetworkReply::NoError) {
                    BiliQrPollResult fail;
                    fail.state = QrLoginState::Failed;
                    fail.message = errStr;
                    if (callback) callback(fail);
                    return;
                }
                if (callback) callback(parseQrPollResponse(body, setCookies));
            });
}

void BiliClient::fetchAccountProfile(ProfileCallback callback) {
    if (cookie_.isEmpty()) {
        AccountProfile p;
        p.source = MusicSource::Bilibili;
        p.loggedIn = false;
        if (callback) callback(p, {});
        return;
    }
    QPointer<BiliClient> self(this);
    auto* reply = nam_->get(makeRequest(QUrl(QString::fromLatin1(kNavUrl)), true, true));
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, callback = std::move(callback)]() {
                const auto err = reply->error();
                const QString errStr = reply->errorString();
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (!self) return;
                if (err != QNetworkReply::NoError) {
                    AccountProfile p;
                    p.source = MusicSource::Bilibili;
                    if (callback) callback(p, errStr);
                    return;
                }
                QString img, sub;
                int code = 0;
                const auto profile = parseNavResponse(body, &img, &sub, &code);
                if (!img.isEmpty() && !sub.isEmpty()) {
                    self->wbiImgUrl_ = img;
                    self->wbiSubUrl_ = sub;
                    self->wbiFetchedAtMs_ = nowMsUtc();
                }
                QString errMsg;
                if (code != 0 && code != kNavCodeNotLogin) {
                    errMsg = QStringLiteral("B 站 nav 接口返回 code=%1").arg(code);
                }
                if (callback) callback(profile, errMsg);
            });
}

} // namespace arris
