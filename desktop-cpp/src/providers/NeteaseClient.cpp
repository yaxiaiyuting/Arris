#include "providers/NeteaseClient.hpp"

#include "core/LyricsEngine.hpp"
#include "core/QualityLadder.hpp"
#include "providers/CryptoUtils.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRandomGenerator>
#include <QSet>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <array>
#include <memory>

namespace arris {

namespace {

constexpr char kBaseUrl[] = "https://music.163.com";
constexpr char kInterfaceUrl[] = "https://interface.music.163.com";
constexpr char kInterface3Url[] = "https://interface3.music.163.com";
constexpr char kInterfacePcUrl[] = "https://interfacepc.music.163.com";

constexpr char kWebUa[] =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
constexpr char kAndroidEapiUa[] =
    "NeteaseMusic/9.1.70.240905182205(9001070);Dalvik/2.1.0 (Linux; U; Android 14; Pixel 8 Build/AP2A.240805.005)";
constexpr char kPcDesktopUa[] =
    "Mozilla/5.0 (Windows NT 10.0; WOW64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Safari/537.36 Chrome/91.0.4472.164 NeteaseMusicDesktop/3.1.29.205117";
constexpr char kFormContentType[] = "application/x-www-form-urlencoded;charset=utf-8";

// Modern Android EAPI client identity (critical for >320K lossless/Hi-Res/jymaster & anti-risk)
constexpr char kClientOs[] = "android";
constexpr char kClientAppVer[] = "9.1.70";
constexpr char kClientOsVer[] = "14";
constexpr char kClientVersionCode[] = "9001070";
constexpr char kClientResolution[] = "1920x1080";
constexpr char kClientChannel[] = "netease";

// PC QR login identity (kept intact for PC QR flow)
constexpr char kPcQrOs[] = "pc";
constexpr char kPcQrOsVer[] = "Microsoft-Windows-10-Professional-build-19045-64bit";
constexpr char kPcQrAppVer[] = "3.1.17.204416";
constexpr char kPcQrVersionCode[] = "140";
constexpr char kPcQrResolution[] = "1920x1080";
constexpr char kPcQrChannel[] = "netease";

constexpr std::array<const char*, 3> kCnIspIpPool = {
    "116.25.146.177",
    "211.161.244.70",
    "118.88.88.88",
};

struct TtmlMirror {
    const char* name;
    const char* urlTemplate;
    bool authoritative;
};

constexpr TtmlMirror kTtmlMirrors[] = {
    {"amlldb", "https://amlldb.bikonoo.com/ncm-lyrics/%1.ttml", true},
    {"github-raw", "https://raw.githubusercontent.com/amll-dev/amll-ttml-db/main/ncm-lyrics/%1.ttml", true},
    {"amlldb-alt", "https://amlldb.bikonoo.com/lyrics/ncm-lyrics/%1.ttml", true},
    {"jsdelivr", "https://cdn.jsdelivr.net/gh/amll-dev/amll-ttml-db@main/ncm-lyrics/%1.ttml", false},
};

QString normalizeHttps(const QString& url) {
    const QString trimmed = url.trimmed();
    if (trimmed.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)) {
        return QStringLiteral("https://") + trimmed.mid(7);
    }
    return trimmed;
}

QList<std::pair<QString, QString>> parseCookiePairs(const QString& raw) {
    QList<std::pair<QString, QString>> out;
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return out;

    const auto parts = trimmed.split(QLatin1Char(';'));
    for (const QString& part : parts) {
        const auto lines = part.split(QLatin1Char('\n'));
        for (const QString& line : lines) {
            const QString piece = line.trimmed();
            if (piece.isEmpty()) continue;
            const qsizetype eq = piece.indexOf(QLatin1Char('='));
            if (eq <= 0) continue;
            const QString key = piece.left(eq).trimmed();
            const QString val = piece.mid(eq + 1).trimmed();
            if (key.isEmpty()) continue;
            out.push_back({key, val});
        }
    }
    return out;
}

QString extractCookieValue(const QString& raw, const QString& key) {
    const auto pairs = parseCookiePairs(raw);
    for (const auto& [k, v] : pairs) {
        if (k == key) return v;
    }
    return {};
}

QString formatCookiePairs(const QList<std::pair<QString, QString>>& pairs) {
    QStringList parts;
    parts.reserve(pairs.size());
    for (const auto& [k, v] : pairs) {
        parts.push_back(k + QLatin1Char('=') + v);
    }
    return parts.join(QStringLiteral("; "));
}

QList<QByteArray> extractSetCookieLines(const QNetworkReply* reply) {
    QList<QByteArray> lines;
    if (!reply) return lines;
    const auto pairs = reply->rawHeaderPairs();
    for (const auto& [name, val] : pairs) {
        if (name.compare("set-cookie", Qt::CaseInsensitive) == 0) {
            const auto splitLines = val.split('\n');
            for (const QByteArray& line : splitLines) {
                const QByteArray t = line.trimmed();
                if (!t.isEmpty()) lines.push_back(t);
            }
        }
    }
    return lines;
}

QJsonObject parseJsonOrEapiDecrypt(const QByteArray& body) {
    if (body.isEmpty()) return {};
    QJsonParseError err{};
    QJsonDocument doc = QJsonDocument::fromJson(body, &err);
    if (err.error == QJsonParseError::NoError && doc.isObject()) {
        return doc.object();
    }
    const QByteArray dec = CryptoUtils::eapiDecrypt(body);
    if (!dec.isEmpty()) {
        doc = QJsonDocument::fromJson(dec, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            return doc.object();
        }
    }
    return {};
}

bool looksLikeTtml(const QByteArray& body) {
    const QByteArray trimmed = body.trimmed();
    return trimmed.startsWith("<tt");
}

QJsonObject buildModernEapiHeader(const QString& deviceId,
                                  const QString& rawCookie,
                                  bool allowNmtid,
                                  const QString& extraNmtid) {
    const int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
    const int suffix = static_cast<int>(QRandomGenerator::global()->bounded(10000));
    const QString requestId = QStringLiteral("%1_%2").arg(nowMs).arg(suffix, 4, 10, QLatin1Char('0'));
    const QString buildVer = QString::number(nowMs / 1000);

    QJsonObject hdr;
    hdr.insert(QStringLiteral("os"), QString::fromLatin1(kClientOs));
    hdr.insert(QStringLiteral("appver"), QString::fromLatin1(kClientAppVer));
    hdr.insert(QStringLiteral("osver"), QString::fromLatin1(kClientOsVer));
    hdr.insert(QStringLiteral("versioncode"), QString::fromLatin1(kClientVersionCode));
    hdr.insert(QStringLiteral("deviceId"), deviceId);
    hdr.insert(QStringLiteral("buildver"), buildVer);
    hdr.insert(QStringLiteral("resolution"), QString::fromLatin1(kClientResolution));
    hdr.insert(QStringLiteral("channel"), QString::fromLatin1(kClientChannel));
    hdr.insert(QStringLiteral("requestId"), requestId);
    hdr.insert(QStringLiteral("__csrf"), NeteaseClient::extractCsrfToken(rawCookie));

    const QString musicU = extractCookieValue(rawCookie, QStringLiteral("MUSIC_U"));
    if (!musicU.isEmpty()) {
        hdr.insert(QStringLiteral("MUSIC_U"), musicU);
    }
    if (allowNmtid) {
        QString nmtid = extractCookieValue(rawCookie, QStringLiteral("NMTID"));
        if (nmtid.isEmpty()) nmtid = extraNmtid;
        if (!nmtid.isEmpty()) {
            hdr.insert(QStringLiteral("NMTID"), nmtid);
        }
    }
    return hdr;
}

QString buildPcQrHeaderAndCookie(const QString& deviceId,
                                 const QString& nmtid,
                                 QJsonObject& headerOut) {
    const int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
    const int suffix = static_cast<int>(QRandomGenerator::global()->bounded(10000));
    const QString requestId = QStringLiteral("%1_%2").arg(nowMs).arg(suffix, 4, 10, QLatin1Char('0'));
    const QString buildVer = QString::number(nowMs / 1000);

    const QList<std::pair<QString, QString>> fields = {
        {QStringLiteral("osver"), QString::fromLatin1(kPcQrOsVer)},
        {QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("os"), QString::fromLatin1(kPcQrOs)},
        {QStringLiteral("appver"), QString::fromLatin1(kPcQrAppVer)},
        {QStringLiteral("versioncode"), QString::fromLatin1(kPcQrVersionCode)},
        {QStringLiteral("mobilename"), QString{}},
        {QStringLiteral("buildver"), buildVer},
        {QStringLiteral("resolution"), QString::fromLatin1(kPcQrResolution)},
        {QStringLiteral("__csrf"), QString{}},
        {QStringLiteral("channel"), QString::fromLatin1(kPcQrChannel)},
        {QStringLiteral("requestId"), requestId},
    };

    QJsonObject hdr;
    QStringList cookieParts;
    for (const auto& [k, v] : fields) {
        hdr.insert(k, v);
        cookieParts.push_back(
            QString::fromLatin1(CryptoUtils::urlEncodeComponent(k.toUtf8())) +
            QLatin1Char('=') +
            QString::fromLatin1(CryptoUtils::urlEncodeComponent(v.toUtf8())));
    }
    if (!nmtid.isEmpty()) {
        cookieParts.push_back(
            QStringLiteral("NMTID=") +
            QString::fromLatin1(CryptoUtils::urlEncodeComponent(nmtid.toUtf8())));
    }
    headerOut = hdr;
    return cookieParts.join(QStringLiteral("; "));
}

QString encodeTypeForLevel(const QString& level) {
    const std::string stdLevel = level.toLower().toStdString();
    if (stdLevel == "dolby") {
        return QStringLiteral("mp4");
    }
    if (QualityLadder::isFlacTier(stdLevel)) {
        return QStringLiteral("flac");
    }
    return QStringLiteral("aac");
}

bool needsImmerseType(const QString& level) {
    return level == QLatin1String("sky") ||
           level == QLatin1String("jyeffect") ||
           level == QLatin1String("dolby");
}

bool isBetterNonTrial(const SongUrlResult& candidate, const std::optional<SongUrlResult>& current) {
    if (!current) return true;
    const int candIdx = QualityLadder::indexForQuality(candidate.actualLevel);
    const int curIdx = QualityLadder::indexForQuality(current->actualLevel);
    if (candIdx != curIdx) return candIdx > curIdx;
    return candidate.br > current->br;
}

QHash<int64_t, SongPrivilege> parsePrivilegeMap(const QJsonArray& privArr) {
    QHash<int64_t, SongPrivilege> privMap;
    for (const auto& pv : privArr) {
        const auto po = pv.toObject();
        const int64_t pid = po.value(QStringLiteral("id")).toInteger(0);
        if (pid <= 0) continue;
        SongPrivilege sp;
        if (po.contains(QStringLiteral("st"))) sp.st = po.value(QStringLiteral("st")).toInt();
        if (po.contains(QStringLiteral("pl"))) sp.pl = po.value(QStringLiteral("pl")).toInt();
        if (po.contains(QStringLiteral("fee"))) sp.fee = po.value(QStringLiteral("fee")).toInt();
        const QString maxBr = po.value(QStringLiteral("maxBrLevel")).toString();
        if (!maxBr.isEmpty()) sp.maxBrLevel = maxBr.toStdString();
        privMap.insert(pid, std::move(sp));
    }
    return privMap;
}

} // namespace

NeteaseClient::NeteaseClient(QObject* parent)
    : QObject(parent),
      nam_(new QNetworkAccessManager(this)),
      externalNam_(new QNetworkAccessManager(this)),
      directCnConnection_(true),
      realIpIndex_(static_cast<size_t>(
          QRandomGenerator::global()->bounded(static_cast<quint32>(kCnIspIpPool.size())))),
      deviceId_(QString::fromLatin1(CryptoUtils::randomHex(16))) {
    // Leave realIp_ empty by default when connecting directly (NoProxy), so real residential IPs
    // are not flagged by NetEase risk-control on dailySongs/VIP/URL endpoints.
    // Verified CN ISP fallback IPs in kCnIspIpPool are injected automatically on -110/-100 retries.
    nam_->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
}

void NeteaseClient::setDirectCnConnection(bool direct) {
    directCnConnection_ = direct;
    nam_->setProxy(direct
                       ? QNetworkProxy(QNetworkProxy::NoProxy)
                       : QNetworkProxy(QNetworkProxy::DefaultProxy));
}

bool NeteaseClient::directCnConnection() const {
    return directCnConnection_;
}

void NeteaseClient::setRealIp(const QString& ip) {
    realIp_ = ip.trimmed();
}

QString NeteaseClient::realIp() const {
    return realIp_;
}

QNetworkAccessManager* NeteaseClient::namForUrl(const QUrl& url) const {
    return isMusic163Host(url) ? nam_ : externalNam_;
}

QString NeteaseClient::nextRotatedRealIp() {
    realIpIndex_ = (realIpIndex_ + 1) % kCnIspIpPool.size();
    QString candidate = QString::fromLatin1(kCnIspIpPool[realIpIndex_]);
    if (candidate == realIp_ && kCnIspIpPool.size() > 1) {
        realIpIndex_ = (realIpIndex_ + 1) % kCnIspIpPool.size();
        candidate = QString::fromLatin1(kCnIspIpPool[realIpIndex_]);
    }
    return candidate;
}

void NeteaseClient::setCookie(const QString& cookieStr) {
    cookie_ = cookieStr.trimmed();
    const auto pairs = parseCookiePairs(cookie_);
    for (const auto& [k, v] : pairs) {
        if (k.compare(QLatin1String("NMTID"), Qt::CaseInsensitive) == 0 && !v.isEmpty()) {
            nmtid_ = v;
        }
    }
}

QString NeteaseClient::cookie() const {
    return cookie_;
}

void NeteaseClient::setDeviceId(const QString& hex32) {
    if (!hex32.trimmed().isEmpty()) {
        deviceId_ = hex32.trimmed().toLower();
    }
}

QString NeteaseClient::deviceId() const {
    return deviceId_;
}

void NeteaseClient::clearSession() {
    cookie_.clear();
    nmtid_.clear();
}

bool NeteaseClient::isLoggedIn() const {
    const auto pairs = parseCookiePairs(cookie_);
    for (const auto& [k, v] : pairs) {
        if (k == QLatin1String("MUSIC_U") && !v.isEmpty()) return true;
    }
    return false;
}

QString NeteaseClient::csrfToken() const {
    return extractCsrfToken(cookie_);
}

// ---------------------------------------------------------------------------
// Static helpers
// ---------------------------------------------------------------------------

bool NeteaseClient::isMusic163Host(const QUrl& url) {
    const QString host = url.host().trimmed().toLower();
    return host == QLatin1String("music.163.com") ||
           host.endsWith(QLatin1String(".music.163.com"));
}

QString NeteaseClient::extractCsrfToken(const QString& rawCookie) {
    const auto pairs = parseCookiePairs(rawCookie);
    for (const auto& [k, v] : pairs) {
        if (k == QLatin1String("__csrf")) return v;
    }
    return {};
}

QString NeteaseClient::extractNmtid(const QList<QByteArray>& setCookies) {
    QString found;
    for (const QByteArray& line : setCookies) {
        const QByteArray pair = line.split(';').first().trimmed();
        const qsizetype eq = pair.indexOf('=');
        if (eq <= 0) continue;
        const QByteArray key = pair.left(eq).trimmed();
        const QByteArray val = pair.mid(eq + 1).trimmed();
        if (key.compare("NMTID", Qt::CaseInsensitive) == 0 && !val.isEmpty()) {
            found = QString::fromUtf8(val);
        }
    }
    return found;
}

QString NeteaseClient::extractSessionCookieFromSetCookies(const QList<QByteArray>& setCookies) {
    QList<std::pair<QString, QString>> jar;
    QHash<QString, qsizetype> indexByKey;
    for (const QByteArray& line : setCookies) {
        const QByteArray pair = line.split(';').first().trimmed();
        const qsizetype eq = pair.indexOf('=');
        if (eq <= 0) continue;
        const QString key = QString::fromUtf8(pair.left(eq).trimmed());
        const QString val = QString::fromUtf8(pair.mid(eq + 1).trimmed());
        if (key.isEmpty() || val.isEmpty()) continue;
        if (indexByKey.contains(key)) {
            jar[indexByKey.value(key)].second = val;
        } else {
            indexByKey.insert(key, jar.size());
            jar.push_back({key, val});
        }
    }
    if (!indexByKey.contains(QStringLiteral("MUSIC_U")) ||
        jar[indexByKey.value(QStringLiteral("MUSIC_U"))].second.isEmpty()) {
        return {};
    }
    return formatCookiePairs(jar);
}

QString NeteaseClient::buildCookieHeader(const QString& rawCookie,
                                         const QString& deviceId,
                                         bool allowNmtid,
                                         const QString& extraNmtid) {
    const auto input = parseCookiePairs(rawCookie);
    QList<std::pair<QString, QString>> out;
    QSet<QString> seenLower;
    bool hasNmtid = false;

    for (const auto& [k, v] : input) {
        const QString lower = k.toLower();
        if (lower == QLatin1String("nmtid")) {
            if (!allowNmtid) continue;
            hasNmtid = !v.isEmpty();
            seenLower.insert(lower);
            out.push_back({k, v});
            continue;
        }
        seenLower.insert(lower);
        if (lower == QLatin1String("os")) {
            out.push_back({k, QString::fromLatin1(kClientOs)});
        } else if (lower == QLatin1String("appver")) {
            out.push_back({k, QString::fromLatin1(kClientAppVer)});
        } else if (lower == QLatin1String("osver")) {
            out.push_back({k, QString::fromLatin1(kClientOsVer)});
        } else if (lower == QLatin1String("deviceid")) {
            out.push_back({k, v.isEmpty() ? deviceId : v});
        } else {
            out.push_back({k, v});
        }
    }

    if (!seenLower.contains(QStringLiteral("os"))) {
        out.push_back({QStringLiteral("os"), QString::fromLatin1(kClientOs)});
    }
    if (!seenLower.contains(QStringLiteral("appver"))) {
        out.push_back({QStringLiteral("appver"), QString::fromLatin1(kClientAppVer)});
    }
    if (!seenLower.contains(QStringLiteral("osver"))) {
        out.push_back({QStringLiteral("osver"), QString::fromLatin1(kClientOsVer)});
    }
    if (!seenLower.contains(QStringLiteral("deviceid")) && !deviceId.isEmpty()) {
        out.push_back({QStringLiteral("deviceId"), deviceId});
    }
    if (allowNmtid && !hasNmtid && !extraNmtid.isEmpty()) {
        out.push_back({QStringLiteral("NMTID"), extraNmtid});
    }
    return formatCookiePairs(out);
}

std::optional<SongItem> NeteaseClient::parseSongJson(const QJsonObject& obj) {
    const int64_t id = obj.value(QStringLiteral("id")).toInteger(0);
    if (id <= 0) return std::nullopt;

    SongItem s;
    s.id = id;
    s.name = obj.value(QStringLiteral("name")).toString().toStdString();
    s.source = "netease";

    QJsonArray arArr = obj.value(QStringLiteral("ar")).toArray();
    if (arArr.isEmpty()) {
        arArr = obj.value(QStringLiteral("artists")).toArray();
    }
    for (const auto& v : arArr) {
        const auto ao = v.toObject();
        const QString name = ao.value(QStringLiteral("name")).toString();
        if (name.isEmpty()) continue;
        ArtistItem a;
        const int64_t aid = ao.value(QStringLiteral("id")).toInteger(0);
        if (aid > 0) a.id = aid;
        a.name = name.toStdString();
        s.artists.push_back(std::move(a));
    }

    QJsonObject alObj;
    if (obj.value(QStringLiteral("al")).isObject()) {
        alObj = obj.value(QStringLiteral("al")).toObject();
    } else if (obj.value(QStringLiteral("album")).isObject()) {
        alObj = obj.value(QStringLiteral("album")).toObject();
    }
    if (!alObj.isEmpty()) {
        AlbumItem al;
        const int64_t alId = alObj.value(QStringLiteral("id")).toInteger(0);
        if (alId > 0) al.id = alId;
        const QString alName = alObj.value(QStringLiteral("name")).toString();
        if (!alName.isEmpty()) al.name = alName.toStdString();
        const QString pic = alObj.value(QStringLiteral("picUrl")).toString();
        if (!pic.isEmpty()) {
            al.picUrl = normalizeHttps(pic).toStdString();
        }
        s.album = std::move(al);
    }

    int64_t dt = obj.value(QStringLiteral("dt")).toInteger(0);
    if (dt <= 0) dt = obj.value(QStringLiteral("duration")).toInteger(0);
    if (dt > 0) s.durationMs = dt;

    if (obj.contains(QStringLiteral("fee")) && !obj.value(QStringLiteral("fee")).isNull()) {
        s.fee = obj.value(QStringLiteral("fee")).toInt();
    }

    if (obj.value(QStringLiteral("privilege")).isObject()) {
        const auto po = obj.value(QStringLiteral("privilege")).toObject();
        SongPrivilege p;
        if (po.contains(QStringLiteral("st")) && !po.value(QStringLiteral("st")).isNull())
            p.st = po.value(QStringLiteral("st")).toInt();
        if (po.contains(QStringLiteral("pl")) && !po.value(QStringLiteral("pl")).isNull())
            p.pl = po.value(QStringLiteral("pl")).toInt();
        if (po.contains(QStringLiteral("fee")) && !po.value(QStringLiteral("fee")).isNull())
            p.fee = po.value(QStringLiteral("fee")).toInt();
        const QString maxBr = po.value(QStringLiteral("maxBrLevel")).toString();
        if (!maxBr.isEmpty()) p.maxBrLevel = maxBr.toStdString();
        if (!s.fee && p.fee) s.fee = p.fee;
        s.privilege = std::move(p);
    }

    s.hasNoCopyrightRcmd = obj.value(QStringLiteral("noCopyrightRcmd")).isObject();
    if (obj.contains(QStringLiteral("originCoverType")) &&
        !obj.value(QStringLiteral("originCoverType")).isNull()) {
        s.originCoverType = obj.value(QStringLiteral("originCoverType")).toInt();
    }
    if (obj.value(QStringLiteral("originSongSimpleData")).isObject()) {
        const auto o = obj.value(QStringLiteral("originSongSimpleData")).toObject();
        OriginSongRef ref;
        const int64_t sid = o.value(QStringLiteral("songId")).toInteger(0);
        if (sid > 0) ref.songId = sid;
        const QString sname = o.value(QStringLiteral("name")).toString();
        if (!sname.isEmpty()) ref.name = sname.toStdString();
        const auto oArtists = o.value(QStringLiteral("artists")).toArray();
        for (const auto& av : oArtists) {
            const auto ao = av.toObject();
            const QString an = ao.value(QStringLiteral("name")).toString();
            if (an.isEmpty()) continue;
            ArtistItem ai;
            const int64_t aid = ao.value(QStringLiteral("id")).toInteger(0);
            if (aid > 0) ai.id = aid;
            ai.name = an.toStdString();
            ref.artists.push_back(std::move(ai));
        }
        s.originSong = std::move(ref);
    }

    return s;
}

std::optional<Playlist> NeteaseClient::parsePlaylistJson(const QJsonObject& obj,
                                                         const QString& ownerId) {
    const int64_t id = obj.value(QStringLiteral("id")).toInteger(0);
    if (id <= 0) return std::nullopt;

    Playlist pl;
    pl.key.source = MusicSource::Netease;
    pl.key.id = std::to_string(id);
    pl.name = obj.value(QStringLiteral("name")).toString().toStdString();

    QString cover = obj.value(QStringLiteral("coverImgUrl")).toString();
    if (cover.isEmpty()) cover = obj.value(QStringLiteral("picUrl")).toString();
    if (!cover.isEmpty()) pl.coverUrl = normalizeHttps(cover).toStdString();

    const QString desc = obj.value(QStringLiteral("description")).toString();
    if (!desc.isEmpty()) pl.description = desc.toStdString();

    pl.trackCount = obj.value(QStringLiteral("trackCount")).toInt(0);
    const int64_t creatorId = obj.value(QStringLiteral("creator")).toObject()
                                  .value(QStringLiteral("userId")).toInteger(
                                      obj.value(QStringLiteral("userId")).toInteger(0));
    if (!ownerId.isEmpty()) {
        pl.key.ownerId = ownerId.toStdString();
        pl.isOwned = (creatorId > 0 && QString::number(creatorId) == ownerId);
    } else if (creatorId > 0) {
        pl.key.ownerId = std::to_string(creatorId);
    } else {
        pl.key.ownerId = "anonymous";
    }
    pl.isFavorite = obj.value(QStringLiteral("specialType")).toInt(0) == 5;
    const int64_t updMs = obj.value(QStringLiteral("updateTime")).toInteger(0);
    pl.updatedAt = updMs > 100000000000LL ? updMs / 1000 : updMs;
    return pl;
}

std::optional<AlbumDetail> NeteaseClient::parseAlbumJson(const QJsonObject& obj) {
    const int64_t id = obj.value(QStringLiteral("id")).toInteger(0);
    if (id <= 0) return std::nullopt;

    AlbumDetail al;
    al.source = MusicSource::Netease;
    al.id = id;
    al.name = obj.value(QStringLiteral("name")).toString().toStdString();
    const QString pic = obj.value(QStringLiteral("picUrl")).toString();
    if (!pic.isEmpty()) al.picUrl = normalizeHttps(pic).toStdString();

    if (obj.value(QStringLiteral("artist")).isObject()) {
        const auto ao = obj.value(QStringLiteral("artist")).toObject();
        ArtistItem a;
        const int64_t aid = ao.value(QStringLiteral("id")).toInteger(0);
        if (aid > 0) a.id = aid;
        a.name = ao.value(QStringLiteral("name")).toString().toStdString();
        if (!a.name.empty()) al.artist = std::move(a);
    }
    const int64_t pubMs = obj.value(QStringLiteral("publishTime")).toInteger(0);
    if (pubMs > 0) al.publishTimeMs = pubMs;
    const QString company = obj.value(QStringLiteral("company")).toString();
    if (!company.isEmpty()) al.company = company.toStdString();
    const QString desc = obj.value(QStringLiteral("description")).toString();
    if (!desc.isEmpty()) al.description = desc.toStdString();
    if (obj.contains(QStringLiteral("size"))) al.size = obj.value(QStringLiteral("size")).toInt();
    return al;
}

std::optional<ArtistDetail> NeteaseClient::parseArtistJson(const QJsonObject& obj) {
    const int64_t id = obj.value(QStringLiteral("id")).toInteger(0);
    if (id <= 0) return std::nullopt;

    ArtistDetail ar;
    ar.source = MusicSource::Netease;
    ar.id = id;
    ar.name = obj.value(QStringLiteral("name")).toString().toStdString();
    const QString avatar = obj.value(QStringLiteral("avatar")).toString();
    const QString pic = avatar.isEmpty() ? obj.value(QStringLiteral("picUrl")).toString() : avatar;
    if (!pic.isEmpty()) ar.picUrl = normalizeHttps(pic).toStdString();
    const QString cover = obj.value(QStringLiteral("cover")).toString();
    if (!cover.isEmpty()) ar.cover = normalizeHttps(cover).toStdString();
    const QString brief = obj.value(QStringLiteral("briefDesc")).toString();
    if (!brief.isEmpty()) ar.briefDesc = brief.toStdString();
    if (obj.contains(QStringLiteral("albumSize"))) ar.albumSize = obj.value(QStringLiteral("albumSize")).toInt();
    if (obj.contains(QStringLiteral("musicSize"))) ar.musicSize = obj.value(QStringLiteral("musicSize")).toInt();
    return ar;
}

ResolveFailureKind NeteaseClient::classifyUrlFailure(int itemCode,
                                                     int httpCode,
                                                     bool sessionValid,
                                                     const SongItem& song) {
    if (httpCode == 401 || httpCode == 403 || itemCode == -462 || itemCode == -460) {
        return sessionValid ? ResolveFailureKind::AuthExpired : ResolveFailureKind::NeedLogin;
    }
    if (itemCode == 301) {
        return sessionValid ? ResolveFailureKind::AuthExpired : ResolveFailureKind::NeedLogin;
    }
    if (itemCode == -110 || itemCode == -100) {
        return ResolveFailureKind::RegionLocked;
    }
    if (song.hasNoCopyrightRcmd || (song.privilege && song.privilege->st && *song.privilege->st == -200)) {
        return ResolveFailureKind::CopyrightGone;
    }
    const int fee = song.fee.value_or(song.privilege && song.privilege->fee ? *song.privilege->fee : 0);
    if (fee == 4) {
        return ResolveFailureKind::NeedPurchase;
    }
    if (fee == 1) {
        return sessionValid ? ResolveFailureKind::NeedVip : ResolveFailureKind::NeedLogin;
    }
    if (itemCode == 404 || itemCode == -1) {
        return ResolveFailureKind::CopyrightGone;
    }
    if (httpCode == 0 || httpCode >= 500) {
        return ResolveFailureKind::Network;
    }
    return ResolveFailureKind::Unknown;
}

SongUrlResult NeteaseClient::parseSongUrlEntry(const QJsonObject& entry,
                                               const SongItem& song,
                                               const QString& requestedLevel,
                                               bool sessionValid) {
    SongUrlResult res;
    res.requestedLevel = requestedLevel.toStdString();

    const int itemCode = entry.value(QStringLiteral("code")).toInt(0);
    const QString url = entry.value(QStringLiteral("url")).toString().trimmed();
    if (url.isEmpty() || (itemCode != 0 && itemCode != 200)) {
        res.ok = false;
        res.failure = classifyUrlFailure(itemCode, 200, sessionValid, song);
        res.errorMessage = resolveFailureLabel(res.failure).toStdString();
        return res;
    }

    res.ok = true;
    res.url = normalizeHttps(url).toStdString();
    res.br = entry.value(QStringLiteral("br")).toInteger(0);
    res.type = entry.value(QStringLiteral("type")).toString().toLower().toStdString();

    const QString granted = entry.value(QStringLiteral("level")).toString().toLower();
    const std::string grantedStd = granted.toStdString();
    const bool authoritativeSpecialTier =
        (granted == QLatin1String("jyeffect") ||
         granted == QLatin1String("jymaster") ||
         granted == QLatin1String("sky") ||
         granted == QLatin1String("dolby")) &&
        !(QualityLadder::isFlacTier(grantedStd) && res.type == "mp3");

    const auto measured = QualityLadder::measureLevel(res.br, res.type);
    if (authoritativeSpecialTier) {
        res.actualLevel = std::string(QualityLadder::normalizeCapabilityLevel(grantedStd));
        res.levelFromFile = true;
    } else if (measured) {
        res.actualLevel = std::string(*measured);
        res.levelFromFile = true;
    } else if (!granted.isEmpty()) {
        res.actualLevel = std::string(QualityLadder::normalizeCapabilityLevel(grantedStd));
    } else {
        res.actualLevel = res.requestedLevel;
    }

    if (song.privilege && song.privilege->maxBrLevel) {
        res.songMaxLevel = *song.privilege->maxBrLevel;
    }
    if (res.actualLevel != res.requestedLevel) {
        res.fallbackFromLevel = res.requestedLevel;
    }

    const int expi = entry.value(QStringLiteral("expi")).toInt(0);
    if (expi > 0) {
        res.expiresAtMs = QDateTime::currentMSecsSinceEpoch() + static_cast<int64_t>(expi) * 1000LL;
    }

    if (entry.value(QStringLiteral("freeTrialInfo")).isObject()) {
        const auto ft = entry.value(QStringLiteral("freeTrialInfo")).toObject();
        res.isTrial = true;
        res.trialStartMs = ft.value(QStringLiteral("start")).toInteger(0) * 1000LL;
        res.trialEndMs = ft.value(QStringLiteral("end")).toInteger(0) * 1000LL;
        const int fee = entry.value(QStringLiteral("fee")).toInt(song.fee.value_or(0));
        if (fee == 4) {
            res.trialReason = "album";
        } else if (!sessionValid) {
            res.trialReason = "login";
        } else {
            res.trialReason = "vip";
        }
    }

    res.cacheKey = "netease:" + std::to_string(song.id) + ":" + res.actualLevel;
    return res;
}

// ---------------------------------------------------------------------------
// Transport helpers
// ---------------------------------------------------------------------------

void NeteaseClient::postForm(
    const QUrl& url,
    const QByteArray& body,
    const QByteArray& userAgent,
    CookiePolicy policy,
    const QString& customCookieHeader,
    std::function<void(int, const QByteArray&, const QList<QByteArray>&, const QString&)> done,
    int timeoutMs,
    const QString& realIpOverride) {
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray(kFormContentType));
    req.setRawHeader("Referer", "https://music.163.com/");
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : 15000);

    if (isMusic163Host(url)) {
        const QString ip = realIpOverride.isEmpty() ? realIp_ : realIpOverride;
        if (!ip.isEmpty()) {
            const QByteArray ipBytes = ip.toUtf8();
            req.setRawHeader("X-Real-IP", ipBytes);
            req.setRawHeader("X-Forwarded-For", ipBytes);
        }
        QString cookieHdr;
        if (!customCookieHeader.isEmpty()) {
            cookieHdr = customCookieHeader;
        } else {
            cookieHdr = buildCookieHeader(cookie_, deviceId_,
                                          policy == CookiePolicy::AllowNmtid, nmtid_);
        }
        if (!cookieHdr.isEmpty()) {
            req.setRawHeader("Cookie", cookieHdr.toUtf8());
        }
    }

    QPointer<NeteaseClient> self(this);
    QNetworkReply* reply = namForUrl(url)->post(req, body);
    connect(reply, &QNetworkReply::finished, this, [self, reply, done = std::move(done)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = reply->readAll();
        const QList<QByteArray> setCookies = extractSetCookieLines(reply);
        const QString errStr = (reply->error() == QNetworkReply::NoError)
                                   ? QString{}
                                   : reply->errorString();
        reply->deleteLater();
        if (!self) return;
        done(httpStatus, payload, setCookies, errStr);
    });
}

void NeteaseClient::getRequest(
    const QUrl& url,
    const QByteArray& userAgent,
    bool sendCookies,
    CookiePolicy policy,
    std::function<void(int, const QByteArray&, const QString&)> done,
    int timeoutMs,
    const QString& realIpOverride) {
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : (sendCookies ? 15000 : 10000));

    if (isMusic163Host(url)) {
        const QString ip = realIpOverride.isEmpty() ? realIp_ : realIpOverride;
        if (!ip.isEmpty()) {
            const QByteArray ipBytes = ip.toUtf8();
            req.setRawHeader("X-Real-IP", ipBytes);
            req.setRawHeader("X-Forwarded-For", ipBytes);
        }
        if (sendCookies) {
            req.setRawHeader("Referer", "https://music.163.com/");
            const QString cookieHdr = buildCookieHeader(cookie_, deviceId_,
                                                        policy == CookiePolicy::AllowNmtid, nmtid_);
            if (!cookieHdr.isEmpty()) {
                req.setRawHeader("Cookie", cookieHdr.toUtf8());
            }
        }
    }

    QPointer<NeteaseClient> self(this);
    QNetworkReply* reply = namForUrl(url)->get(req);
    connect(reply, &QNetworkReply::finished, this, [self, reply, done = std::move(done)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = reply->readAll();
        const QString errStr = (reply->error() == QNetworkReply::NoError)
                                   ? QString{}
                                   : reply->errorString();
        reply->deleteLater();
        if (!self) return;
        done(httpStatus, payload, errStr);
    });
}

void NeteaseClient::postEapi(
    const QString& baseUrl,
    const QString& eapiPath,
    const QJsonObject& payload,
    CookiePolicy policy,
    std::function<void(int, const QJsonObject&, const QList<QByteArray>&, const QString&)> done,
    int timeoutMs,
    const QString& realIpOverride) {
    QString customCookie;
    QByteArray ua(kAndroidEapiUa);
    QJsonObject finalPayload = payload;
    if (policy == CookiePolicy::PcQrIdentity) {
        QJsonObject hdr;
        customCookie = buildPcQrHeaderAndCookie(deviceId_, nmtid_, hdr);
        finalPayload.insert(QStringLiteral("e_r"), false);
        finalPayload.insert(QStringLiteral("header"),
                            QString::fromUtf8(QJsonDocument(hdr).toJson(QJsonDocument::Compact)));
        ua = QByteArray(kPcDesktopUa);
    } else {
        const QJsonObject hdrJson = buildModernEapiHeader(
            deviceId_, cookie_, policy == CookiePolicy::AllowNmtid, nmtid_);
        finalPayload.insert(QStringLiteral("e_r"), false);
        finalPayload.insert(QStringLiteral("header"),
                            QString::fromUtf8(QJsonDocument(hdrJson).toJson(QJsonDocument::Compact)));
    }

    const QByteArray compactJson = QJsonDocument(finalPayload).toJson(QJsonDocument::Compact);
    const QByteArray encryptedHex = CryptoUtils::eapiEncrypt(eapiPath.toUtf8(), compactJson);
    const QByteArray formBody = "params=" + encryptedHex;

    const QUrl url(baseUrl + eapiPath);
    postForm(url, formBody, ua, policy, customCookie,
             [done = std::move(done)](int httpStatus,
                                      const QByteArray& body,
                                      const QList<QByteArray>& setCookies,
                                      const QString& errStr) {
                 const QJsonObject json = parseJsonOrEapiDecrypt(body);
                 done(httpStatus, json, setCookies, errStr);
             },
             timeoutMs,
             realIpOverride);
}

// ---------------------------------------------------------------------------
// Public async APIs
// ---------------------------------------------------------------------------

void NeteaseClient::search(const QString& query,
                           SearchType type,
                           int page,
                           int limit,
                           SearchCallback callback) {
    SearchResult empty;
    SourceSearchStatus st;
    st.source = MusicSource::Netease;
    if (query.trimmed().isEmpty()) {
        st.ok = true;
        empty.statuses.push_back(st);
        if (callback) callback(empty);
        return;
    }

    const int n = std::clamp(limit, 1, 60);
    const int p = std::max(page, 1);
    const int offset = (p - 1) * n;

    const QByteArray body = CryptoUtils::urlEncodeForm({
        {"s", query.toUtf8()},
        {"type", QByteArray::number(static_cast<int>(type))},
        {"limit", QByteArray::number(n)},
        {"offset", QByteArray::number(offset)},
    });

    postForm(QUrl(QString::fromLatin1(kBaseUrl) + QStringLiteral("/api/cloudsearch/pc")),
             body,
             QByteArray(kWebUa),
             CookiePolicy::Default,
             {},
             [type, offset, n, callback = std::move(callback)](int httpStatus,
                                                                const QByteArray& payload,
                                                                const QList<QByteArray>&,
                                                                const QString& errStr) {
                 SearchResult result;
                 SourceSearchStatus status;
                 status.source = MusicSource::Netease;
                 if (httpStatus < 200 || httpStatus >= 300 || payload.isEmpty()) {
                     status.errorMessage = errStr.isEmpty()
                                               ? QStringLiteral("HTTP %1").arg(httpStatus)
                                               : errStr;
                     result.statuses.push_back(status);
                     if (callback) callback(result);
                     return;
                 }

                 const QJsonObject root = QJsonDocument::fromJson(payload).object();
                 if (root.value(QStringLiteral("code")).toInt(-1) != 200) {
                     status.errorMessage = QStringLiteral("code %1").arg(
                         root.value(QStringLiteral("code")).toInt(-1));
                     result.statuses.push_back(status);
                     if (callback) callback(result);
                     return;
                 }

                 const QJsonObject res = root.value(QStringLiteral("result")).toObject();
                 if (type == SearchType::Albums) {
                     const auto arr = res.value(QStringLiteral("albums")).toArray();
                     for (const auto& v : arr) {
                         if (auto a = parseAlbumJson(v.toObject())) result.albums.push_back(std::move(*a));
                     }
                     status.totalCount = res.value(QStringLiteral("albumCount")).toInt(
                         static_cast<int>(result.albums.size()));
                     status.hasMore = (offset + n) < status.totalCount;
                 } else if (type == SearchType::Artists) {
                     const auto arr = res.value(QStringLiteral("artists")).toArray();
                     for (const auto& v : arr) {
                         if (auto a = parseArtistJson(v.toObject())) result.artists.push_back(std::move(*a));
                     }
                     status.totalCount = res.value(QStringLiteral("artistCount")).toInt(
                         static_cast<int>(result.artists.size()));
                     status.hasMore = (offset + n) < status.totalCount;
                 } else {
                     const auto arr = res.value(QStringLiteral("songs")).toArray();
                     for (const auto& v : arr) {
                         if (auto s = parseSongJson(v.toObject())) result.songs.push_back(std::move(*s));
                     }
                     status.totalCount = res.value(QStringLiteral("songCount")).toInt(
                         static_cast<int>(result.songs.size()));
                     status.hasMore = (offset + n) < status.totalCount;
                 }
                 status.ok = true;
                 result.statuses.push_back(status);
                 if (callback) callback(result);
             },
             5000);
}

void NeteaseClient::fetchSearchSuggest(const QString& query, SuggestCallback callback) {
    if (suggestWebReply_) {
        suggestWebReply_->abort();
        suggestWebReply_->deleteLater();
        suggestWebReply_.clear();
    }
    if (suggestKwReply_) {
        suggestKwReply_->abort();
        suggestKwReply_->deleteLater();
        suggestKwReply_.clear();
    }
    const uint64_t gen = ++suggestGen_;

    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        SearchSuggestResult empty;
        empty.query = trimmed;
        if (callback) callback(empty, {});
        return;
    }

    struct SuggestState {
        int remaining = 2;
        bool webOk = false;
        bool kwOk = false;
        QString lastErr;
        QString query;
        QStringList kwDirect;
        QStringList kwDerived;
        std::vector<SongItem> songs;
        std::vector<ArtistDetail> artists;
        std::vector<AlbumDetail> albums;
        SuggestCallback callback;

        void finishIfDone() {
            if (--remaining > 0) return;
            SearchSuggestResult res;
            res.query = query;
            res.songs = std::move(songs);
            res.artists = std::move(artists);
            res.albums = std::move(albums);

            QSet<QString> seenLower;
            auto addKw = [&](const QString& kw) {
                const QString t = kw.trimmed();
                if (t.isEmpty()) return;
                const QString low = t.toLower();
                if (seenLower.contains(low)) return;
                seenLower.insert(low);
                res.keywords.push_back(t);
            };
            for (const QString& k : kwDirect) addKw(k);
            for (const QString& k : kwDerived) addKw(k);
            if (res.keywords.size() > 10) {
                res.keywords = res.keywords.mid(0, 10);
            }

            const QString err = (webOk || kwOk) ? QString{} : lastErr;
            if (callback) callback(res, err);
        }
    };

    auto state = std::make_shared<SuggestState>();
    state->query = trimmed;
    state->callback = std::move(callback);

    auto makeSuggestReq = [this](const QUrl& url) {
        QNetworkRequest req(url);
        req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(kWebUa));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray(kFormContentType));
        req.setRawHeader("Referer", "https://music.163.com/");
        req.setTransferTimeout(3000);
        if (!realIp_.isEmpty()) {
            const QByteArray ipBytes = realIp_.toUtf8();
            req.setRawHeader("X-Real-IP", ipBytes);
            req.setRawHeader("X-Forwarded-For", ipBytes);
        }
        const QString cookieHdr = buildCookieHeader(cookie_, deviceId_, false, nmtid_);
        if (!cookieHdr.isEmpty()) {
            req.setRawHeader("Cookie", cookieHdr.toUtf8());
        }
        return req;
    };

    QPointer<NeteaseClient> self(this);

    // 1. /api/search/suggest/web
    const QByteArray webBody = CryptoUtils::urlEncodeForm({
        {"s", trimmed.toUtf8()},
        {"limit", "8"},
    });
    QNetworkReply* webReply = nam_->post(
        makeSuggestReq(QUrl(QString::fromLatin1(kBaseUrl) + QStringLiteral("/api/search/suggest/web"))),
        webBody);
    suggestWebReply_ = webReply;
    connect(webReply, &QNetworkReply::finished, this, [self, webReply, gen, state]() {
        const int httpStatus = webReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = webReply->readAll();
        const QString errStr = (webReply->error() == QNetworkReply::NoError) ? QString{} : webReply->errorString();
        webReply->deleteLater();
        if (!self || self->suggestGen_ != gen) return;
        if (self->suggestWebReply_ == webReply) self->suggestWebReply_.clear();

        if (httpStatus >= 200 && httpStatus < 300 && !payload.isEmpty()) {
            const QJsonObject root = QJsonDocument::fromJson(payload).object();
            if (root.value(QStringLiteral("code")).toInt(-1) == 200) {
                state->webOk = true;
                const QJsonObject result = root.value(QStringLiteral("result")).toObject();
                const auto songsArr = result.value(QStringLiteral("songs")).toArray();
                for (const auto& v : songsArr) {
                    if (auto s = parseSongJson(v.toObject())) {
                        state->kwDerived.push_back(s->nameQ());
                        state->songs.push_back(std::move(*s));
                    }
                }
                const auto artistsArr = result.value(QStringLiteral("artists")).toArray();
                for (const auto& v : artistsArr) {
                    if (auto a = parseArtistJson(v.toObject())) {
                        state->kwDerived.push_back(QString::fromStdString(a->name));
                        state->artists.push_back(std::move(*a));
                    }
                }
                const auto albumsArr = result.value(QStringLiteral("albums")).toArray();
                for (const auto& v : albumsArr) {
                    if (auto a = parseAlbumJson(v.toObject())) {
                        state->kwDerived.push_back(QString::fromStdString(a->name));
                        state->albums.push_back(std::move(*a));
                    }
                }
            } else if (state->lastErr.isEmpty()) {
                state->lastErr = QStringLiteral("code %1").arg(root.value(QStringLiteral("code")).toInt(-1));
            }
        } else if (state->lastErr.isEmpty()) {
            state->lastErr = errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr;
        }
        state->finishIfDone();
    });

    // 2. /api/search/suggest/keyword
    const QByteArray kwBody = CryptoUtils::urlEncodeForm({
        {"s", trimmed.toUtf8()},
    });
    QNetworkReply* kwReply = nam_->post(
        makeSuggestReq(QUrl(QString::fromLatin1(kBaseUrl) + QStringLiteral("/api/search/suggest/keyword"))),
        kwBody);
    suggestKwReply_ = kwReply;
    connect(kwReply, &QNetworkReply::finished, this, [self, kwReply, gen, state]() {
        const int httpStatus = kwReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = kwReply->readAll();
        const QString errStr = (kwReply->error() == QNetworkReply::NoError) ? QString{} : kwReply->errorString();
        kwReply->deleteLater();
        if (!self || self->suggestGen_ != gen) return;
        if (self->suggestKwReply_ == kwReply) self->suggestKwReply_.clear();

        if (httpStatus >= 200 && httpStatus < 300 && !payload.isEmpty()) {
            const QJsonObject root = QJsonDocument::fromJson(payload).object();
            if (root.value(QStringLiteral("code")).toInt(-1) == 200) {
                state->kwOk = true;
                const auto arr = root.value(QStringLiteral("result")).toObject()
                                     .value(QStringLiteral("allMatch")).toArray();
                for (const auto& v : arr) {
                    const QString kw = v.toObject().value(QStringLiteral("keyword")).toString().trimmed();
                    if (!kw.isEmpty()) state->kwDirect.push_back(kw);
                }
            } else if (state->lastErr.isEmpty()) {
                state->lastErr = QStringLiteral("code %1").arg(root.value(QStringLiteral("code")).toInt(-1));
            }
        } else if (state->lastErr.isEmpty()) {
            state->lastErr = errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr;
        }
        state->finishIfDone();
    });
}

void NeteaseClient::recognizeAudio(const QString& audioFP,
                                   double durationSec,
                                   RecognizeCallback callback) {
    const QString fp = audioFP.trimmed();
    if (fp.isEmpty()) {
        if (callback) callback({}, QStringLiteral("音频指纹为空"));
        return;
    }

    const int durInt = std::max(1, static_cast<int>(std::lround(durationSec)));
    const QByteArray sessionId = CryptoUtils::randomHex(8);
    const QByteArray body = CryptoUtils::urlEncodeForm({
        {"algorithmCode", "shazam_v2"},
        {"times", "1"},
        {"sessionId", sessionId},
        {"duration", QByteArray::number(durInt)},
        {"from", "recognize-song"},
        {"decrypt", "1"},
        {"rawdata", fp.toUtf8()},
    });

    postForm(QUrl(QString::fromLatin1(kInterfaceUrl) + QStringLiteral("/api/music/audio/match")),
             body,
             QByteArray(kWebUa),
             CookiePolicy::Default,
             {},
             [callback = std::move(callback)](int httpStatus,
                                              const QByteArray& payload,
                                              const QList<QByteArray>&,
                                              const QString& errStr) {
                 const QJsonObject json = parseJsonOrEapiDecrypt(payload);
                 if (httpStatus < 200 || httpStatus >= 300 || json.isEmpty()) {
                     if (callback) callback({}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                     return;
                 }
                 const int code = json.value(QStringLiteral("code")).toInt(-1);
                 if (code != 200) {
                     if (callback) callback({}, QStringLiteral("听歌识曲失败 (code %1)").arg(code));
                     return;
                 }

                 std::vector<RecognizeMatch> matches;
                 const auto arr = json.value(QStringLiteral("data")).toObject()
                                      .value(QStringLiteral("result")).toArray();
                 matches.reserve(static_cast<size_t>(arr.size()));
                 for (const auto& v : arr) {
                     const auto item = v.toObject();
                     auto song = parseSongJson(item.value(QStringLiteral("song")).toObject());
                     if (!song) continue;
                     RecognizeMatch m;
                     m.song = std::move(*song);
                     m.startTimeMs = item.value(QStringLiteral("startTime")).toInteger(0);
                     m.score = item.value(QStringLiteral("score")).toDouble(0.0);
                     matches.push_back(std::move(m));
                 }
                 if (callback) callback(matches, {});
             },
             10000);
}

void NeteaseClient::fetchSongDetails(const std::vector<int64_t>& ids, SongsCallback callback) {
    if (ids.empty()) {
        if (callback) callback({}, {});
        return;
    }

    QJsonArray cArr;
    for (int64_t id : ids) {
        if (id <= 0) continue;
        QJsonObject item;
        item.insert(QStringLiteral("id"), static_cast<qint64>(id));
        cArr.push_back(item);
    }
    if (cArr.isEmpty()) {
        if (callback) callback({}, {});
        return;
    }

    QJsonObject payload;
    payload.insert(QStringLiteral("c"), QString::fromUtf8(QJsonDocument(cArr).toJson(QJsonDocument::Compact)));
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/v3/song/detail"),
             payload,
             CookiePolicy::Default,
             [callback = std::move(callback)](int httpStatus,
                                              const QJsonObject& json,
                                              const QList<QByteArray>&,
                                              const QString& errStr) {
                 if (httpStatus < 200 || httpStatus >= 300 || json.isEmpty()) {
                     if (callback) callback({}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                     return;
                 }
                 const auto privMap = parsePrivilegeMap(json.value(QStringLiteral("privileges")).toArray());
                 std::vector<SongItem> songs;
                 const auto arr = json.value(QStringLiteral("songs")).toArray();
                 songs.reserve(static_cast<size_t>(arr.size()));
                 for (const auto& v : arr) {
                     if (auto s = parseSongJson(v.toObject())) {
                         if (privMap.contains(s->id)) {
                             s->privilege = privMap.value(s->id);
                             if (!s->fee && s->privilege->fee) s->fee = s->privilege->fee;
                         }
                         songs.push_back(std::move(*s));
                     }
                 }
                 if (callback) callback(songs, {});
             });
}

void NeteaseClient::resolvePlayUrl(const SongItem& song,
                                   const QString& requestedLevel,
                                   bool sessionValid,
                                   UrlCallback callback) {
    if (song.id <= 0) {
        SongUrlResult fail;
        fail.failure = ResolveFailureKind::Unresolvable;
        fail.errorMessage = resolveFailureLabel(fail.failure).toStdString();
        if (callback) callback(fail);
        return;
    }

    const auto ladder = QualityLadder::neteaseFallbackLadder(requestedLevel.toStdString());
    resolvePlayUrlStep(song, requestedLevel, sessionValid, ladder, 0,
                       std::nullopt, std::nullopt, std::move(callback));
}

void NeteaseClient::resolvePlayUrlStep(const SongItem& song,
                                       const QString& requestedLevel,
                                       bool sessionValid,
                                       const std::vector<std::string_view>& ladder,
                                       size_t index,
                                       std::optional<SongUrlResult> bestFallback,
                                       std::optional<SongUrlResult> trialFallback,
                                       UrlCallback callback) {
    if (index >= ladder.size()) {
        if (bestFallback) {
            if (callback) callback(*bestFallback);
            return;
        }
        if (trialFallback) {
            if (callback) callback(*trialFallback);
            return;
        }
        SongUrlResult fail;
        fail.requestedLevel = requestedLevel.toStdString();
        fail.failure = classifyUrlFailure(404, 200, sessionValid, song);
        fail.errorMessage = resolveFailureLabel(fail.failure).toStdString();
        if (callback) callback(fail);
        return;
    }

    const QString tryLevel = QString::fromUtf8(ladder[index].data(),
                                               static_cast<qsizetype>(ladder[index].size()));
    QJsonObject payload;
    payload.insert(QStringLiteral("ids"), QStringLiteral("[%1]").arg(song.id));
    payload.insert(QStringLiteral("level"), tryLevel);
    payload.insert(QStringLiteral("encodeType"), encodeTypeForLevel(tryLevel));
    if (needsImmerseType(tryLevel)) {
        payload.insert(QStringLiteral("immerseType"), QStringLiteral("c51"));
    }

    QPointer<NeteaseClient> self(this);
    postEapi(QString::fromLatin1(kInterface3Url),
             QStringLiteral("/eapi/song/enhance/player/url/v1"),
             payload,
             CookiePolicy::Default,
             [self, song, requestedLevel, tryLevel, payload, sessionValid, ladder, index,
              bestFallback = std::move(bestFallback),
              trialFallback = std::move(trialFallback),
              callback = std::move(callback)](int httpStatus,
                                              const QJsonObject& json,
                                              const QList<QByteArray>&,
                                              const QString& errStr) mutable {
                 if (!self) return;
                 if (httpStatus == 401 || httpStatus == 403) {
                     SongUrlResult fail;
                     fail.requestedLevel = requestedLevel.toStdString();
                     fail.failure = classifyUrlFailure(0, httpStatus, sessionValid, song);
                     fail.errorMessage = resolveFailureLabel(fail.failure).toStdString();
                     if (callback) callback(fail);
                     return;
                 }
                 if (httpStatus < 200 || httpStatus >= 300 || json.isEmpty()) {
                     if (bestFallback) {
                         if (callback) callback(*bestFallback);
                         return;
                     }
                     if (trialFallback) {
                         if (callback) callback(*trialFallback);
                         return;
                     }
                     SongUrlResult fail;
                     fail.requestedLevel = requestedLevel.toStdString();
                     fail.failure = ResolveFailureKind::Network;
                     fail.errorMessage = errStr.isEmpty()
                                             ? resolveFailureLabel(fail.failure).toStdString()
                                             : errStr.toStdString();
                     if (callback) callback(fail);
                     return;
                 }

                 const int topCode = json.value(QStringLiteral("code")).toInt(-1);
                 if (topCode == -462 || topCode == -460 || topCode == 301) {
                     SongUrlResult fail;
                     fail.requestedLevel = requestedLevel.toStdString();
                     fail.failure = classifyUrlFailure(topCode, httpStatus, sessionValid, song);
                     fail.errorMessage = resolveFailureLabel(fail.failure).toStdString();
                     if (callback) callback(fail);
                     return;
                 }
                 if (topCode == -110 || topCode == -100) {
                     self->retryPlayUrlRegionLocked(song, requestedLevel, tryLevel, payload,
                                                    sessionValid, ladder, index,
                                                    std::move(bestFallback), std::move(trialFallback),
                                                    std::move(callback));
                     return;
                 }

                 const auto arr = json.value(QStringLiteral("data")).toArray();
                 if (!arr.isEmpty()) {
                     const QJsonObject entryObj = arr.first().toObject();
                     const int itemCode = entryObj.value(QStringLiteral("code")).toInt(0);
                     if (itemCode == -110 || itemCode == -100) {
                         self->retryPlayUrlRegionLocked(song, requestedLevel, tryLevel, payload,
                                                        sessionValid, ladder, index,
                                                        std::move(bestFallback), std::move(trialFallback),
                                                        std::move(callback));
                         return;
                     }

                     SongUrlResult entryRes = parseSongUrlEntry(entryObj, song, requestedLevel, sessionValid);
                     if (entryRes.ok) {
                         if (!entryRes.isTrial) {
                             if (isBetterNonTrial(entryRes, bestFallback)) {
                                 bestFallback = entryRes;
                             }
                             const int actualIdx = QualityLadder::indexForQuality(entryRes.actualLevel);
                             const int tryIdx = QualityLadder::indexForQuality(tryLevel.toStdString());
                             const bool downgraded = (actualIdx >= 0 && tryIdx >= 0 && actualIdx < tryIdx);
                             const bool nextHigherThanActual =
                                 (index + 1 < ladder.size()) &&
                                 (QualityLadder::indexForQuality(ladder[index + 1]) > actualIdx);
                             if (downgraded && nextHigherThanActual) {
                                 self->resolvePlayUrlStep(song, requestedLevel, sessionValid, ladder,
                                                          index + 1, std::move(bestFallback),
                                                          std::move(trialFallback), std::move(callback));
                                 return;
                             }
                             if (callback) callback(bestFallback ? *bestFallback : entryRes);
                             return;
                         }
                         if (!trialFallback) {
                             trialFallback = std::move(entryRes);
                         }
                     } else if (entryRes.failure == ResolveFailureKind::CopyrightGone) {
                         if (bestFallback) {
                             if (callback) callback(*bestFallback);
                             return;
                         }
                         if (callback) callback(entryRes);
                         return;
                     }
                 }

                 self->resolvePlayUrlStep(song, requestedLevel, sessionValid, ladder, index + 1,
                                          std::move(bestFallback), std::move(trialFallback),
                                          std::move(callback));
             });
}

void NeteaseClient::retryPlayUrlRegionLocked(const SongItem& song,
                                             const QString& requestedLevel,
                                             const QString& tryLevel,
                                             const QJsonObject& basePayload,
                                             bool sessionValid,
                                             const std::vector<std::string_view>& ladder,
                                             size_t index,
                                             std::optional<SongUrlResult> bestFallback,
                                             std::optional<SongUrlResult> trialFallback,
                                             UrlCallback callback) {
    const QString rotatedIp = nextRotatedRealIp();
    QPointer<NeteaseClient> self(this);

    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/song/enhance/player/url/v1"),
             basePayload,
             CookiePolicy::Default,
             [self, song, requestedLevel, tryLevel, sessionValid, ladder, index, rotatedIp,
              bestFallback = std::move(bestFallback),
              trialFallback = std::move(trialFallback),
              callback = std::move(callback)](int httpStatus,
                                              const QJsonObject& json,
                                              const QList<QByteArray>&,
                                              const QString&) mutable {
                 if (!self) return;
                 const int topCode = json.value(QStringLiteral("code")).toInt(-1);
                 const auto arr = json.value(QStringLiteral("data")).toArray();
                 if (httpStatus >= 200 && httpStatus < 300 &&
                     topCode != -110 && topCode != -100 && !arr.isEmpty()) {
                     const QJsonObject entryObj = arr.first().toObject();
                     const int itemCode = entryObj.value(QStringLiteral("code")).toInt(0);
                     if (itemCode != -110 && itemCode != -100) {
                         SongUrlResult entryRes = parseSongUrlEntry(entryObj, song, requestedLevel, sessionValid);
                         if (entryRes.ok) {
                             if (!entryRes.isTrial) {
                                 if (isBetterNonTrial(entryRes, bestFallback)) {
                                     bestFallback = entryRes;
                                 }
                                 const int actualIdx = QualityLadder::indexForQuality(entryRes.actualLevel);
                                 const int tryIdx = QualityLadder::indexForQuality(tryLevel.toStdString());
                                 const bool downgraded = (actualIdx >= 0 && tryIdx >= 0 && actualIdx < tryIdx);
                                 const bool nextHigherThanActual =
                                     (index + 1 < ladder.size()) &&
                                     (QualityLadder::indexForQuality(ladder[index + 1]) > actualIdx);
                                 if (downgraded && nextHigherThanActual) {
                                     self->resolvePlayUrlStep(song, requestedLevel, sessionValid, ladder,
                                                              index + 1, std::move(bestFallback),
                                                              std::move(trialFallback), std::move(callback));
                                     return;
                                 }
                                 if (callback) callback(bestFallback ? *bestFallback : entryRes);
                                 return;
                             }
                             if (!trialFallback) trialFallback = std::move(entryRes);
                         }
                     }
                 }

                 // Still region-locked or empty -> try legacy /eapi/song/enhance/player/url with br=999000
                 QJsonObject legacyPayload;
                 legacyPayload.insert(QStringLiteral("ids"), QStringLiteral("[%1]").arg(song.id));
                 legacyPayload.insert(QStringLiteral("br"), 999000);
                 self->postEapi(QString::fromLatin1(kInterfaceUrl),
                                QStringLiteral("/eapi/song/enhance/player/url"),
                                legacyPayload,
                                CookiePolicy::Default,
                                [song, requestedLevel, sessionValid,
                                 bestFallback = std::move(bestFallback),
                                 trialFallback = std::move(trialFallback),
                                 callback = std::move(callback)](int legHttp,
                                                                 const QJsonObject& legJson,
                                                                 const QList<QByteArray>&,
                                                                 const QString&) mutable {
                                    const auto legArr = legJson.value(QStringLiteral("data")).toArray();
                                    if (legHttp >= 200 && legHttp < 300 && !legArr.isEmpty()) {
                                        SongUrlResult legRes = parseSongUrlEntry(
                                            legArr.first().toObject(), song, requestedLevel, sessionValid);
                                        if (legRes.ok) {
                                            if (!legRes.isTrial) {
                                                if (isBetterNonTrial(legRes, bestFallback)) {
                                                    bestFallback = legRes;
                                                }
                                                if (callback) callback(*bestFallback);
                                                return;
                                            }
                                            if (!trialFallback) trialFallback = std::move(legRes);
                                        }
                                    }
                                    if (bestFallback) {
                                        if (callback) callback(*bestFallback);
                                        return;
                                    }
                                    if (trialFallback) {
                                        if (callback) callback(*trialFallback);
                                        return;
                                    }
                                    SongUrlResult fail;
                                    fail.requestedLevel = requestedLevel.toStdString();
                                    fail.failure = ResolveFailureKind::RegionLocked;
                                    fail.errorMessage = resolveFailureLabel(fail.failure).toStdString();
                                    if (callback) callback(fail);
                                },
                                15000,
                                rotatedIp);
             },
             15000,
             rotatedIp);
}

void NeteaseClient::fetchAmllTtml(int64_t songId,
                                  int mirrorIndex,
                                  std::function<void(const QString&)> done) {
    constexpr int kMirrorCount = static_cast<int>(sizeof(kTtmlMirrors) / sizeof(kTtmlMirrors[0]));
    if (mirrorIndex >= kMirrorCount || songId <= 0) {
        done({});
        return;
    }

    const auto& mirror = kTtmlMirrors[mirrorIndex];
    const QUrl url(QString::fromLatin1(mirror.urlTemplate).arg(songId));
    QPointer<NeteaseClient> self(this);
    getRequest(url, QByteArray(kWebUa), /*sendCookies=*/false, CookiePolicy::Default,
               [self, songId, mirrorIndex, auth = mirror.authoritative,
                done = std::move(done)](int httpStatus, const QByteArray& body, const QString&) mutable {
                   if (!self) return;
                   if (httpStatus == 200 && looksLikeTtml(body)) {
                       done(QString::fromUtf8(body));
                       return;
                   }
                   if ((httpStatus == 404 || (httpStatus >= 200 && httpStatus < 300)) && auth) {
                       done({});
                       return;
                   }
                   self->fetchAmllTtml(songId, mirrorIndex + 1, std::move(done));
               });
}

void NeteaseClient::fetchLyrics(int64_t songId,
                                bool fetchTtml,
                                bool ttmlFirst,
                                LyricCallback callback) {
    fetchLyricsRaw(songId, fetchTtml, ttmlFirst,
                   [callback = std::move(callback)](const RawLyricsResult& res) {
                       if (callback) callback(res.bundle, res.rawTtml, res.authoritative, res.error);
                   });
}

void NeteaseClient::fetchLyricsRaw(int64_t songId,
                                   bool fetchTtml,
                                   bool ttmlFirst,
                                   RawLyricCallback callback) {
    if (songId <= 0) {
        RawLyricsResult fail;
        fail.error = QStringLiteral("invalid songId");
        if (callback) callback(fail);
        return;
    }

    struct LyricJoinState {
        bool ncmDone = false;
        bool ttmlDone = false;
        RawLyricsResult res;
        bool ttmlFirst = true;
        RawLyricCallback callback;

        void maybeFinish() {
            if (!ncmDone || !ttmlDone) return;
            res.bundle = buildBundle(res.rawLrc, res.rawTlyric, res.rawRomalrc,
                                     res.rawYrc, res.rawTtml, ttmlFirst);
            if (callback) callback(res);
        }
    };

    auto state = std::make_shared<LyricJoinState>();
    state->ttmlFirst = ttmlFirst;
    state->ttmlDone = !fetchTtml;
    state->callback = std::move(callback);

    const QByteArray body = CryptoUtils::urlEncodeForm({
        {"id", QByteArray::number(songId)},
        {"cp", "false"},
        {"tv", "-1"},
        {"lv", "-1"},
        {"rv", "0"},
        {"kv", "0"},
        {"yv", "-1"},
        {"ytv", "0"},
        {"yrv", "0"},
    });

    postForm(QUrl(QString::fromLatin1(kBaseUrl) + QStringLiteral("/api/song/lyric")),
             body,
             QByteArray(kWebUa),
             CookiePolicy::Default,
             {},
             [state](int httpStatus,
                     const QByteArray& payload,
                     const QList<QByteArray>&,
                     const QString& errStr) {
                 state->ncmDone = true;
                 if (httpStatus >= 200 && httpStatus < 300 && !payload.isEmpty()) {
                     const QJsonObject root = QJsonDocument::fromJson(payload).object();
                     if (root.value(QStringLiteral("code")).toInt(-1) == 200) {
                         state->res.authoritative = true;
                         state->res.rawLrc = root.value(QStringLiteral("lrc")).toObject().value(QStringLiteral("lyric")).toString();
                         state->res.rawTlyric = root.value(QStringLiteral("tlyric")).toObject().value(QStringLiteral("lyric")).toString();
                         state->res.rawRomalrc = root.value(QStringLiteral("romalrc")).toObject().value(QStringLiteral("lyric")).toString();
                         state->res.rawYrc = root.value(QStringLiteral("yrc")).toObject().value(QStringLiteral("lyric")).toString();
                     } else {
                         state->res.error = QStringLiteral("code %1").arg(root.value(QStringLiteral("code")).toInt(-1));
                     }
                 } else {
                     state->res.error = errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr;
                 }
                 state->maybeFinish();
             });

    if (fetchTtml) {
        fetchAmllTtml(songId, 0, [state](const QString& ttml) {
            state->ttmlDone = true;
            state->res.rawTtml = ttml;
            state->maybeFinish();
        });
    }
}

void NeteaseClient::fetchHomeFeed(bool loggedIn, HomeFeedCallback callback) {
    struct FeedState {
        int remaining = 0;
        int failures = 0;
        bool loggedIn = false;
        HomeFeed feed;
        HomeFeedCallback callback;

        void tick(bool ok, const QString& err = {}) {
            if (!ok) {
                ++failures;
                if (!err.isEmpty()) {
                    if (feed.errorMessage.isEmpty()) feed.errorMessage = err;
                    else feed.errorMessage += QStringLiteral("；") + err;
                }
            }
            if (--remaining == 0) {
                if (loggedIn) {
                    feed.degraded = (feed.dailySongs.empty() && feed.recommendedPlaylists.empty()) ||
                                    (feed.recommendedPlaylists.empty() && feed.toplists.empty());
                } else {
                    feed.degraded = (feed.recommendedPlaylists.empty() && feed.toplists.empty()) ||
                                    (failures >= 2);
                }
                if (!feed.degraded) {
                    feed.errorMessage.clear();
                }
                feed.fetchedAtMs = QDateTime::currentMSecsSinceEpoch();
                if (callback) callback(feed);
            }
        }
    };

    auto state = std::make_shared<FeedState>();
    state->loggedIn = loggedIn;
    state->callback = std::move(callback);
    state->remaining = loggedIn ? 5 : 3;

    QPointer<NeteaseClient> self(this);

    auto fetchPublicRecommended = [self, state]() {
        if (!self) return;
        QJsonObject plPayload;
        plPayload.insert(QStringLiteral("limit"), 18);
        plPayload.insert(QStringLiteral("total"), true);
        plPayload.insert(QStringLiteral("n"), 1000);
        self->postEapi(
            QString::fromLatin1(kInterfaceUrl),
            QStringLiteral("/eapi/personalized/playlist"),
            plPayload,
            CookiePolicy::Default,
            [state](int httpStatus, const QJsonObject& json, const QList<QByteArray>&, const QString& errStr) {
                const int code = json.value(QStringLiteral("code")).toInt(-1);
                if (httpStatus >= 200 && httpStatus < 300 && code == 200) {
                    const auto arr = json.value(QStringLiteral("result")).toArray();
                    for (const auto& v : arr) {
                        if (auto p = parsePlaylistJson(v.toObject())) {
                            state->feed.recommendedPlaylists.push_back(std::move(*p));
                        }
                    }
                    state->tick(true);
                } else {
                    const QString msg = errStr.isEmpty()
                                            ? QStringLiteral("推荐歌单失败 (HTTP %1, code %2)").arg(httpStatus).arg(code)
                                            : QStringLiteral("推荐歌单: %1").arg(errStr);
                    state->tick(false, msg);
                }
            });
    };

    // 1. Recommended playlists (logged-in resource first with fallback to /eapi/personalized/playlist)
    if (loggedIn) {
        postEapi(
            QString::fromLatin1(kInterfaceUrl),
            QStringLiteral("/eapi/v1/discovery/recommend/resource"),
            {},
            CookiePolicy::Default,
            [self, state, fetchPublicRecommended](int httpStatus,
                                                  const QJsonObject& json,
                                                  const QList<QByteArray>&,
                                                  const QString&) {
                if (!self) return;
                const int code = json.value(QStringLiteral("code")).toInt(-1);
                if (httpStatus >= 200 && httpStatus < 300 && code == 200) {
                    const auto arr = json.value(QStringLiteral("recommend")).toArray();
                    for (const auto& v : arr) {
                        if (auto p = parsePlaylistJson(v.toObject())) {
                            state->feed.recommendedPlaylists.push_back(std::move(*p));
                        }
                    }
                    if (!state->feed.recommendedPlaylists.empty()) {
                        state->tick(true);
                        return;
                    }
                }
                fetchPublicRecommended();
            });
    } else {
        fetchPublicRecommended();
    }

    // 2. Toplists
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/toplist"),
             {},
             CookiePolicy::Default,
             [state](int httpStatus, const QJsonObject& json, const QList<QByteArray>&, const QString& errStr) {
                 const int code = json.value(QStringLiteral("code")).toInt(-1);
                 if (httpStatus >= 200 && httpStatus < 300 && code == 200) {
                     const auto arr = json.value(QStringLiteral("list")).toArray();
                     for (const auto& v : arr) {
                         if (auto p = parsePlaylistJson(v.toObject())) {
                             state->feed.toplists.push_back(std::move(*p));
                         }
                     }
                     state->tick(true);
                 } else {
                     const QString msg = errStr.isEmpty()
                                             ? QStringLiteral("排行榜失败 (HTTP %1, code %2)").arg(httpStatus).arg(code)
                                             : QStringLiteral("排行榜: %1").arg(errStr);
                     state->tick(false, msg);
                 }
             });

    // 3. New songs (EAPI /eapi/v1/discovery/new/songs)
    QJsonObject newSongPayload;
    newSongPayload.insert(QStringLiteral("areaId"), 0);
    newSongPayload.insert(QStringLiteral("total"), true);
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/v1/discovery/new/songs"),
             newSongPayload,
             CookiePolicy::Default,
             [state](int httpStatus, const QJsonObject& json, const QList<QByteArray>&, const QString& errStr) {
                 const int code = json.value(QStringLiteral("code")).toInt(-1);
                 if (httpStatus >= 200 && httpStatus < 300 && code == 200) {
                     const auto arr = json.value(QStringLiteral("data")).toArray();
                     int count = 0;
                     for (const auto& v : arr) {
                         if (count >= 20) break;
                         if (auto s = parseSongJson(v.toObject())) {
                             state->feed.newSongs.push_back(std::move(*s));
                             ++count;
                         }
                     }
                     state->tick(true);
                 } else {
                     const QString msg = errStr.isEmpty()
                                             ? QStringLiteral("新歌速递失败 (HTTP %1, code %2)").arg(httpStatus).arg(code)
                                             : QStringLiteral("新歌速递: %1").arg(errStr);
                     state->tick(false, msg);
                 }
             });

    if (loggedIn) {
        // 4. Daily recommend songs
        postEapi(QString::fromLatin1(kInterfaceUrl),
                 QStringLiteral("/eapi/v2/discovery/recommend/songs"),
                 {},
                 CookiePolicy::Default,
                 [state](int httpStatus, const QJsonObject& json, const QList<QByteArray>&, const QString& errStr) {
                     const int code = json.value(QStringLiteral("code")).toInt(-1);
                     if (httpStatus >= 200 && httpStatus < 300 && code == 200) {
                         const QJsonObject data = json.value(QStringLiteral("data")).toObject();
                         QJsonArray arr = data.value(QStringLiteral("dailySongs")).toArray();
                         if (arr.isEmpty()) arr = json.value(QStringLiteral("recommend")).toArray();
                         for (const auto& v : arr) {
                             if (auto s = parseSongJson(v.toObject())) {
                                 state->feed.dailySongs.push_back(std::move(*s));
                             }
                         }
                         state->tick(true);
                     } else {
                         const QString msg = errStr.isEmpty()
                                                 ? QStringLiteral("每日推荐失败 (HTTP %1, code %2)").arg(httpStatus).arg(code)
                                                 : QStringLiteral("每日推荐: %1").arg(errStr);
                         state->tick(false, msg);
                     }
                 });

        // 5. Personal FM
        fetchPersonalFm([state](const std::vector<SongItem>& songs, const QString& err) {
            state->feed.fmSongs = songs;
            state->tick(err.isEmpty(), err.isEmpty() ? QString{} : QStringLiteral("私人 FM: %1").arg(err));
        });
    }
}

void NeteaseClient::fetchPersonalFm(SongsCallback callback) {
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/v1/radio/get"),
             {},
             CookiePolicy::Default,
             [callback = std::move(callback)](int httpStatus,
                                              const QJsonObject& json,
                                              const QList<QByteArray>&,
                                              const QString& errStr) {
                 if (httpStatus < 200 || httpStatus >= 300 || json.value(QStringLiteral("code")).toInt(-1) != 200) {
                     if (callback) callback({}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                     return;
                 }
                 std::vector<SongItem> songs;
                 const auto arr = json.value(QStringLiteral("data")).toArray();
                 for (const auto& v : arr) {
                     if (auto s = parseSongJson(v.toObject())) songs.push_back(std::move(*s));
                 }
                 if (callback) callback(songs, {});
             });
}

void NeteaseClient::fetchSimilarSongs(int64_t songId, SongsCallback callback) {
    if (songId <= 0) {
        if (callback) callback({}, QStringLiteral("invalid songId"));
        return;
    }
    QJsonObject payload;
    payload.insert(QStringLiteral("songid"), static_cast<qint64>(songId));
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/v1/discovery/similarSong"),
             payload,
             CookiePolicy::Default,
             [callback = std::move(callback)](int httpStatus,
                                              const QJsonObject& json,
                                              const QList<QByteArray>&,
                                              const QString& errStr) {
                 if (httpStatus < 200 || httpStatus >= 300 || json.value(QStringLiteral("code")).toInt(-1) != 200) {
                     if (callback) callback({}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                     return;
                 }
                 std::vector<SongItem> songs;
                 const auto arr = json.value(QStringLiteral("songs")).toArray();
                 for (const auto& v : arr) {
                     if (auto s = parseSongJson(v.toObject())) songs.push_back(std::move(*s));
                 }
                 if (callback) callback(songs, {});
             });
}

void NeteaseClient::fetchPlaylistDetail(int64_t playlistId, PlaylistDetailCallback callback) {
    if (playlistId <= 0) {
        if (callback) callback(std::nullopt, {}, QStringLiteral("invalid playlistId"));
        return;
    }
    QJsonObject payload;
    payload.insert(QStringLiteral("id"), static_cast<qint64>(playlistId));
    payload.insert(QStringLiteral("n"), 1000);
    payload.insert(QStringLiteral("s"), 8);

    QPointer<NeteaseClient> self(this);
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/v6/playlist/detail"),
             payload,
             CookiePolicy::Default,
             [self, callback = std::move(callback)](int httpStatus,
                                                    const QJsonObject& json,
                                                    const QList<QByteArray>&,
                                                    const QString& errStr) mutable {
                 if (!self) return;
                 if (httpStatus < 200 || httpStatus >= 300 || json.value(QStringLiteral("code")).toInt(-1) != 200) {
                     if (callback) callback(std::nullopt, {}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                     return;
                 }
                 const QJsonObject plObj = json.value(QStringLiteral("playlist")).toObject();
                 const auto pl = parsePlaylistJson(plObj);
                 const auto privMap = parsePrivilegeMap(json.value(QStringLiteral("privileges")).toArray());

                 std::vector<SongItem> inlineSongs;
                 QHash<int64_t, SongItem> songMap;
                 const auto tracksArr = plObj.value(QStringLiteral("tracks")).toArray();
                 inlineSongs.reserve(static_cast<size_t>(tracksArr.size()));
                 for (const auto& v : tracksArr) {
                     if (auto s = parseSongJson(v.toObject())) {
                         if (privMap.contains(s->id)) {
                             s->privilege = privMap.value(s->id);
                             if (!s->fee && s->privilege->fee) s->fee = s->privilege->fee;
                         }
                         songMap.insert(s->id, *s);
                         inlineSongs.push_back(std::move(*s));
                     }
                 }

                 std::vector<int64_t> allIds;
                 const auto idArr = plObj.value(QStringLiteral("trackIds")).toArray();
                 allIds.reserve(static_cast<size_t>(idArr.size()));
                 for (const auto& v : idArr) {
                     const int64_t tid = v.toObject().value(QStringLiteral("id")).toInteger(0);
                     if (tid > 0) allIds.push_back(tid);
                 }

                 if (allIds.empty()) {
                     if (callback) callback(pl, inlineSongs, {});
                     return;
                 }

                 // Collect only the missing IDs (reusing inlineSongs) and fetch in 500-ID chunks
                 std::vector<int64_t> missingIds;
                 QSet<int64_t> missingSeen;
                 for (int64_t tid : allIds) {
                     if (!songMap.contains(tid) && !missingSeen.contains(tid)) {
                         missingSeen.insert(tid);
                         missingIds.push_back(tid);
                     }
                 }

                 if (missingIds.empty()) {
                     std::vector<SongItem> ordered;
                     ordered.reserve(allIds.size());
                     for (int64_t tid : allIds) {
                         const auto it = songMap.constFind(tid);
                         if (it != songMap.constEnd()) ordered.push_back(it.value());
                     }
                     if (callback) callback(pl, ordered, {});
                     return;
                 }

                 constexpr size_t kChunkSize = 500;
                 std::vector<std::vector<int64_t>> chunks;
                 for (size_t off = 0; off < missingIds.size(); off += kChunkSize) {
                     const size_t end = std::min(off + kChunkSize, missingIds.size());
                     chunks.emplace_back(missingIds.begin() + static_cast<ptrdiff_t>(off),
                                         missingIds.begin() + static_cast<ptrdiff_t>(end));
                 }

                 self->fetchPlaylistTracksConcurrent(pl, allIds, std::move(songMap),
                                                     std::move(chunks), std::move(callback));
             });
}

void NeteaseClient::fetchPlaylistTracksConcurrent(const std::optional<Playlist>& playlist,
                                                  const std::vector<int64_t>& allIds,
                                                  QHash<int64_t, SongItem> songMap,
                                                  std::vector<std::vector<int64_t>> chunks,
                                                  PlaylistDetailCallback callback) {
    constexpr size_t kConcurrency = 3;

    struct BatchState {
        std::optional<Playlist> playlist;
        std::vector<int64_t> allIds;
        QHash<int64_t, SongItem> songMap;
        std::vector<std::vector<int64_t>> chunks;
        size_t nextChunk = 0;
        size_t inFlight = 0;
        QString firstError;
        PlaylistDetailCallback callback;
        std::function<void()> pump;
    };

    auto state = std::make_shared<BatchState>();
    state->playlist = playlist;
    state->allIds = allIds;
    state->songMap = std::move(songMap);
    state->chunks = std::move(chunks);
    state->callback = std::move(callback);

    QPointer<NeteaseClient> self(this);
    state->pump = [self, state]() {
        if (!self) return;
        while (state->inFlight < kConcurrency && state->nextChunk < state->chunks.size()) {
            const size_t idx = state->nextChunk++;
            ++state->inFlight;
            self->fetchSongDetails(
                state->chunks[idx],
                [self, state](const std::vector<SongItem>& batch, const QString& err) {
                    if (!self) return;
                    if (!err.isEmpty() && state->firstError.isEmpty()) {
                        state->firstError = err;
                    }
                    for (const auto& s : batch) {
                        state->songMap.insert(s.id, s);
                    }
                    --state->inFlight;
                    if (state->nextChunk < state->chunks.size()) {
                        state->pump();
                    } else if (state->inFlight == 0) {
                        std::vector<SongItem> ordered;
                        ordered.reserve(state->allIds.size());
                        for (int64_t tid : state->allIds) {
                            const auto it = state->songMap.constFind(tid);
                            if (it != state->songMap.constEnd()) {
                                ordered.push_back(it.value());
                            }
                        }
                        auto cb = std::move(state->callback);
                        const QString finalErr = ordered.empty() ? state->firstError : QString{};
                        state->pump = nullptr;
                        if (cb) cb(state->playlist, ordered, finalErr);
                    }
                });
        }
    };

    state->pump();
}

void NeteaseClient::fetchAlbumDetail(int64_t albumId, AlbumDetailCallback callback) {
    if (albumId <= 0) {
        if (callback) callback(std::nullopt, QStringLiteral("invalid albumId"));
        return;
    }
    getRequest(QUrl(QString::fromLatin1(kBaseUrl) + QStringLiteral("/api/v1/album/%1").arg(albumId)),
               QByteArray(kWebUa), true, CookiePolicy::Default,
               [callback = std::move(callback)](int httpStatus, const QByteArray& body, const QString& errStr) {
                   if (httpStatus < 200 || httpStatus >= 300 || body.isEmpty()) {
                       if (callback) callback(std::nullopt, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                       return;
                   }
                   const QJsonObject root = QJsonDocument::fromJson(body).object();
                   if (root.value(QStringLiteral("code")).toInt(-1) != 200) {
                       if (callback) callback(std::nullopt, QStringLiteral("code %1").arg(root.value(QStringLiteral("code")).toInt(-1)));
                       return;
                   }
                   auto album = parseAlbumJson(root.value(QStringLiteral("album")).toObject());
                   if (!album) {
                       if (callback) callback(std::nullopt, QStringLiteral("empty album"));
                       return;
                   }
                   const auto arr = root.value(QStringLiteral("songs")).toArray();
                   for (const auto& v : arr) {
                       if (auto s = parseSongJson(v.toObject())) album->songs.push_back(std::move(*s));
                   }
                   if (callback) callback(album, {});
               });
}

void NeteaseClient::fetchArtistDetail(int64_t artistId, ArtistDetailCallback callback) {
    if (artistId <= 0) {
        if (callback) callback(std::nullopt, QStringLiteral("invalid artistId"));
        return;
    }

    struct ArtistJoinState {
        int remaining = 3;
        std::optional<ArtistDetail> detail;
        std::vector<SongItem> hotSongs;
        std::vector<AlbumDetail> albums;
        QString error;
        ArtistDetailCallback callback;

        void tick() {
            if (--remaining != 0) return;
            if (!detail) {
                if (callback) callback(std::nullopt, error.isEmpty() ? QStringLiteral("artist not found") : error);
                return;
            }
            detail->hotSongs = std::move(hotSongs);
            detail->albums = std::move(albums);
            if (callback) callback(detail, {});
        }
    };

    auto state = std::make_shared<ArtistJoinState>();
    state->callback = std::move(callback);

    QJsonObject detailPayload;
    detailPayload.insert(QStringLiteral("id"), static_cast<qint64>(artistId));
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/v1/artist/detail"),
             detailPayload,
             CookiePolicy::Default,
             [state](int httpStatus, const QJsonObject& json, const QList<QByteArray>&, const QString& errStr) {
                 if (httpStatus >= 200 && httpStatus < 300 && json.value(QStringLiteral("code")).toInt(-1) == 200) {
                     state->detail = parseArtistJson(json.value(QStringLiteral("data")).toObject().value(QStringLiteral("artist")).toObject());
                 } else if (state->error.isEmpty()) {
                     state->error = errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr;
                 }
                 state->tick();
             });

    QJsonObject songsPayload;
    songsPayload.insert(QStringLiteral("id"), static_cast<qint64>(artistId));
    songsPayload.insert(QStringLiteral("order"), QStringLiteral("hot"));
    songsPayload.insert(QStringLiteral("offset"), 0);
    songsPayload.insert(QStringLiteral("limit"), 50);
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/v1/artist/songs"),
             songsPayload,
             CookiePolicy::Default,
             [state](int httpStatus, const QJsonObject& json, const QList<QByteArray>&, const QString&) {
                 if (httpStatus >= 200 && httpStatus < 300 && json.value(QStringLiteral("code")).toInt(-1) == 200) {
                     const auto arr = json.value(QStringLiteral("songs")).toArray();
                     for (const auto& v : arr) {
                         if (auto s = parseSongJson(v.toObject())) state->hotSongs.push_back(std::move(*s));
                     }
                 }
                 state->tick();
             });

    QJsonObject albumsPayload;
    albumsPayload.insert(QStringLiteral("id"), static_cast<qint64>(artistId));
    albumsPayload.insert(QStringLiteral("offset"), 0);
    albumsPayload.insert(QStringLiteral("limit"), 50);
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/artist/albums"),
             albumsPayload,
             CookiePolicy::Default,
             [state](int httpStatus, const QJsonObject& json, const QList<QByteArray>&, const QString&) {
                 if (httpStatus >= 200 && httpStatus < 300 && json.value(QStringLiteral("code")).toInt(-1) == 200) {
                     const auto arr = json.value(QStringLiteral("hotAlbums")).toArray();
                     for (const auto& v : arr) {
                         if (auto a = parseAlbumJson(v.toObject())) state->albums.push_back(std::move(*a));
                     }
                 }
                 state->tick();
             });
}

void NeteaseClient::fetchUserPlaylists(int64_t uid, PlaylistsCallback callback) {
    if (uid <= 0) {
        if (callback) callback({}, QStringLiteral("invalid uid"));
        return;
    }
    QJsonObject payload;
    payload.insert(QStringLiteral("uid"), static_cast<qint64>(uid));
    payload.insert(QStringLiteral("limit"), 200);
    payload.insert(QStringLiteral("offset"), 0);

    const QString ownerStr = QString::number(uid);
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/user/playlist"),
             payload,
             CookiePolicy::Default,
             [ownerStr, callback = std::move(callback)](int httpStatus,
                                                        const QJsonObject& json,
                                                        const QList<QByteArray>&,
                                                        const QString& errStr) {
                 if (httpStatus < 200 || httpStatus >= 300 || json.value(QStringLiteral("code")).toInt(-1) != 200) {
                     if (callback) callback({}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                     return;
                 }
                 std::vector<Playlist> out;
                 const auto arr = json.value(QStringLiteral("playlist")).toArray();
                 for (const auto& v : arr) {
                     if (auto p = parsePlaylistJson(v.toObject(), ownerStr)) out.push_back(std::move(*p));
                 }
                 if (callback) callback(out, {});
             });
}

void NeteaseClient::fetchAccountProfile(AccountCallback callback) {
    QPointer<NeteaseClient> self(this);
    postEapi(QString::fromLatin1(kInterfaceUrl),
             QStringLiteral("/eapi/w/nuser/account/get"),
             {},
             CookiePolicy::AllowNmtid,
             [self, callback = std::move(callback)](int httpStatus,
                                                    const QJsonObject& json,
                                                    const QList<QByteArray>&,
                                                    const QString&) mutable {
                 if (!self) return;
                 AccountProfile profile;
                 profile.source = MusicSource::Netease;
                 if (httpStatus == 401 || httpStatus == 403 || json.value(QStringLiteral("code")).toInt(-1) == 301) {
                     profile.sessionExpired = self->isLoggedIn();
                     if (callback) callback(profile);
                     return;
                 }
                 const QJsonObject account = json.value(QStringLiteral("account")).toObject();
                 const QJsonObject prof = json.value(QStringLiteral("profile")).toObject();
                 const int64_t uid = prof.value(QStringLiteral("userId")).toInteger(
                     account.value(QStringLiteral("id")).toInteger(0));
                 if (uid <= 0 || prof.isEmpty()) {
                     if (callback) callback(profile);
                     return;
                 }
                 profile.loggedIn = true;
                 profile.userId = QString::number(uid);
                 profile.nickname = prof.value(QStringLiteral("nickname")).toString();
                 profile.avatarUrl = normalizeHttps(prof.value(QStringLiteral("avatarUrl")).toString());

                 // Best-effort VIP info enrichment (redplus SVIP / associator VIP / musicPackage)
                 self->getRequest(
                     QUrl(QString::fromLatin1(kBaseUrl) + QStringLiteral("/api/music-vip-membership/client/vip/info")),
                     QByteArray(kWebUa),
                     true,
                     CookiePolicy::Default,
                     [profile, callback = std::move(callback)](int vipHttp, const QByteArray& vipBody, const QString&) mutable {
                         if (vipHttp >= 200 && vipHttp < 300 && !vipBody.isEmpty()) {
                             const QJsonObject vdata = QJsonDocument::fromJson(vipBody).object()
                                                           .value(QStringLiteral("data")).toObject();
                             const int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
                             const int64_t redplusExp = vdata.value(QStringLiteral("redplus")).toObject()
                                                            .value(QStringLiteral("expireTime")).toInteger(0);
                             const int64_t assocExp = vdata.value(QStringLiteral("associator")).toObject()
                                                          .value(QStringLiteral("expireTime")).toInteger(0);
                             const int64_t pkgExp = vdata.value(QStringLiteral("musicPackage")).toObject()
                                                        .value(QStringLiteral("expireTime")).toInteger(0);
                             if (redplusExp > nowMs) {
                                 profile.isVip = true;
                                 profile.vipExpireMs = redplusExp;
                                 profile.vipLabel = QStringLiteral("黑胶 SVIP");
                             } else if (assocExp > nowMs) {
                                 profile.isVip = true;
                                 profile.vipExpireMs = assocExp;
                                 profile.vipLabel = QStringLiteral("黑胶 VIP");
                             } else if (pkgExp > nowMs) {
                                 profile.isVip = true;
                                 profile.vipExpireMs = pkgExp;
                                 profile.vipLabel = QStringLiteral("音乐包");
                             }
                         }
                         if (callback) callback(profile);
                     });
             });
}

void NeteaseClient::startQrLogin(QrSessionCallback callback) {
    QJsonObject payload;
    payload.insert(QStringLiteral("type"), 3); // PC client QR type (must be integer 3)

    QPointer<NeteaseClient> self(this);
    postEapi(QString::fromLatin1(kInterfacePcUrl),
             QStringLiteral("/eapi/login/qrcode/unikey"),
             payload,
             CookiePolicy::PcQrIdentity,
             [self, callback = std::move(callback)](int httpStatus,
                                                    const QJsonObject& json,
                                                    const QList<QByteArray>& setCookies,
                                                    const QString& errStr) {
                 if (!self) return;
                 const QString gotNmtid = extractNmtid(setCookies);
                 if (!gotNmtid.isEmpty()) {
                     self->nmtid_ = gotNmtid;
                 }
                 QrSession session;
                 session.source = MusicSource::Netease;
                 const QString unikey = json.value(QStringLiteral("unikey")).toString();
                 if (httpStatus < 200 || httpStatus >= 300 || unikey.isEmpty()) {
                     session.state = QrLoginState::Failed;
                     session.message = errStr.isEmpty()
                                           ? QStringLiteral("获取二维码失败 (code %1)").arg(json.value(QStringLiteral("code")).toInt(httpStatus))
                                           : errStr;
                     if (callback) callback(session);
                     return;
                 }
                 session.key = unikey;
                 session.qrUrl = QStringLiteral("https://music.163.com/login?codekey=") + unikey;
                 session.state = QrLoginState::Waiting;
                 session.message = QStringLiteral("请使用网易云音乐 App 扫码登录");
                 if (callback) callback(session);
             });
}

void NeteaseClient::pollQrLogin(const QString& unikey, QrPollCallback callback) {
    if (unikey.trimmed().isEmpty()) {
        QrSession s;
        s.source = MusicSource::Netease;
        s.state = QrLoginState::Failed;
        s.message = QStringLiteral("unikey 为空");
        if (callback) callback(s, {});
        return;
    }
    QJsonObject payload;
    payload.insert(QStringLiteral("key"), unikey.trimmed());
    payload.insert(QStringLiteral("type"), 3);

    QPointer<NeteaseClient> self(this);
    postEapi(QString::fromLatin1(kInterfacePcUrl),
             QStringLiteral("/eapi/login/qrcode/client/login"),
             payload,
             CookiePolicy::PcQrIdentity,
             [self, unikey, callback = std::move(callback)](int httpStatus,
                                                            const QJsonObject& json,
                                                            const QList<QByteArray>& setCookies,
                                                            const QString& errStr) {
                 if (!self) return;
                 const QString gotNmtid = extractNmtid(setCookies);
                 if (!gotNmtid.isEmpty()) {
                     self->nmtid_ = gotNmtid;
                 }
                 QrSession session;
                 session.source = MusicSource::Netease;
                 session.key = unikey;
                 session.qrUrl = QStringLiteral("https://music.163.com/login?codekey=") + unikey;
                 if (httpStatus < 200 || httpStatus >= 300 || json.isEmpty()) {
                     session.state = QrLoginState::Failed;
                     session.message = errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr;
                     if (callback) callback(session, {});
                     return;
                 }

                 const int code = json.value(QStringLiteral("code")).toInt(-1);
                 session.message = json.value(QStringLiteral("message")).toString();
                 switch (code) {
                     case 800:
                         session.state = QrLoginState::Expired;
                         if (session.message.isEmpty()) session.message = QStringLiteral("二维码已过期");
                         if (callback) callback(session, {});
                         return;
                     case 801:
                         session.state = QrLoginState::Waiting;
                         if (session.message.isEmpty()) session.message = QStringLiteral("等待扫码");
                         if (callback) callback(session, {});
                         return;
                     case 802:
                         session.state = QrLoginState::Scanned;
                         if (session.message.isEmpty()) session.message = QStringLiteral("已扫码，请在手机上确认");
                         if (callback) callback(session, {});
                         return;
                     case 803: {
                         const QString sessCookie = extractSessionCookieFromSetCookies(setCookies);
                         if (sessCookie.isEmpty()) {
                             session.state = QrLoginState::Failed;
                             session.message = QStringLiteral("登录响应缺少有效 MUSIC_U");
                             if (callback) callback(session, {});
                             return;
                         }
                         self->setCookie(sessCookie);
                         session.state = QrLoginState::Success;
                         if (session.message.isEmpty()) session.message = QStringLiteral("登录成功");
                         if (callback) callback(session, sessCookie);
                         return;
                     }
                     default:
                         session.state = QrLoginState::Failed;
                         if (session.message.isEmpty()) session.message = QStringLiteral("登录失败 (code %1)").arg(code);
                         if (callback) callback(session, {});
                         return;
                 }
             });
}

} // namespace arris
