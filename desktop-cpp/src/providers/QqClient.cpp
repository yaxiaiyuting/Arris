#include "providers/QqClient.hpp"

#include "core/LyricsEngine.hpp"
#include "core/QqDes.hpp"
#include "core/QualityLadder.hpp"
#include "providers/CryptoUtils.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

#include <algorithm>
#include <array>
#include <memory>

namespace arris {

namespace {

constexpr char kMusicuUrl[] = "https://u.y.qq.com/cgi-bin/musicu.fcg";
constexpr char kLegacyHost[] = "https://c.y.qq.com";
constexpr char kUaApp[] = "QQMusic 14090008(android 10)";
constexpr char kUaWeb[] =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
constexpr char kFallbackCdn[] = "https://ws.stream.qqmusic.qq.com/";
constexpr char kCoverTemplate[] = "https://y.qq.com/music/photo_new/T002R500x500M000%1.jpg";

constexpr char kPtAppId[] = "716027609";
constexpr char kPtDaid[] = "383";
constexpr char kPt3rdAid[] = "100497308";
constexpr char kPtU1[] = "https://graph.qq.com/oauth2.0/login_jump";

constexpr char kMqttHost[] = "wss://mu.y.qq.com:443";
constexpr char kMqttDefaultPath[] = "/ws/handshake";
constexpr int kMaxMqttRedirects = 3;
constexpr int kMqttKeepAliveSec = 45;
constexpr int kMqttPingIntervalMs = 30000;

constexpr int kResultNeedLoginOrVip = 104003;
constexpr int64_t kFavoriteDirId = 201;
constexpr int kPlaylistPageSize = 500;
constexpr int kPlaylistMaxTracks = 20000;

QString normalizeHttps(const QString& url) {
    const QString t = url.trimmed();
    if (t.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)) {
        return QStringLiteral("https://") + t.mid(7);
    }
    return t;
}

int64_t parseQqUinDigits(const QString& raw) {
    QString s = raw.trimmed();
    if (s.size() > 1 && (s[0] == QLatin1Char('o') || s[0] == QLatin1Char('O')) && s[1].isDigit()) {
        s = s.mid(1);
    }
    if (s.isEmpty()) return 0;
    for (QChar ch : s) {
        if (!ch.isDigit()) return 0;
    }
    bool ok = false;
    const int64_t v = s.toLongLong(&ok);
    return (ok && v > 0) ? v : 0;
}

QList<std::pair<QString, QString>> parseOrderedCookiePairs(const QString& raw) {
    QList<std::pair<QString, QString>> out;
    QHash<QString, qsizetype> index;
    const auto parts = raw.split(QLatin1Char(';'));
    for (const QString& seg : parts) {
        const QString s = seg.trimmed();
        if (s.isEmpty()) continue;
        const qsizetype eq = s.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString k = s.left(eq).trimmed();
        const QString v = s.mid(eq + 1).trimmed();
        if (k.isEmpty()) continue;
        if (index.contains(k)) {
            out[index.value(k)].second = v;
        } else {
            index.insert(k, out.size());
            out.push_back({k, v});
        }
    }
    return out;
}

QString composeVkeyUrl(const QString& purl, const QString& sip) {
    if (purl.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) ||
        purl.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
        return normalizeHttps(purl);
    }
    QString host = sip.trimmed().isEmpty()
                       ? QString::fromLatin1(kFallbackCdn)
                       : normalizeHttps(sip.trimmed());
    if (!host.endsWith(QLatin1Char('/'))) host.append(QLatin1Char('/'));
    const QString rel = purl.startsWith(QLatin1Char('/')) ? purl.mid(1) : purl;
    return host + rel;
}

int64_t parseOverdateSeconds(const QString& text) {
    const QString t = text.trimmed();
    if (t.isEmpty()) return 0;
    bool ok = false;
    const int64_t num = t.toLongLong(&ok);
    if (ok && num > 0) {
        return (num > 100000000000LL) ? (num / 1000) : num;
    }
    const QDate date = QDate::fromString(t, QStringLiteral("yyyy-MM-dd"));
    if (date.isValid()) {
        return QDateTime(date, QTime(0, 0), QTimeZone::utc()).toSecsSinceEpoch();
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Minimal MQTT 5.0 Codec for QQ App QR login over WSS
// ---------------------------------------------------------------------------
void appendU16Be(QByteArray& out, uint16_t v) {
    out.append(static_cast<char>((v >> 8) & 0xFF));
    out.append(static_cast<char>(v & 0xFF));
}

void appendVarInt(QByteArray& out, uint32_t v) {
    do {
        uint8_t b = static_cast<uint8_t>(v & 0x7F);
        v >>= 7;
        if (v > 0) b |= 0x80;
        out.append(static_cast<char>(b));
    } while (v > 0);
}

bool readVarIntBounded(const QByteArray& data, qsizetype& pos, qsizetype limit, uint32_t& valueOut) {
    uint32_t mult = 1;
    uint32_t val = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= limit) return false;
        const uint8_t b = static_cast<uint8_t>(data[pos++]);
        val += static_cast<uint32_t>(b & 0x7F) * mult;
        if ((b & 0x80) == 0) {
            valueOut = val;
            return true;
        }
        mult *= 128;
    }
    return false;
}

void appendMqttUtf8(QByteArray& out, const QByteArray& utf8) {
    appendU16Be(out, static_cast<uint16_t>(utf8.size()));
    out.append(utf8);
}

bool readMqttUtf8Bounded(const QByteArray& data, qsizetype& pos, qsizetype limit, QByteArray& out) {
    if (pos + 2 > limit) return false;
    const uint16_t len = (static_cast<uint16_t>(static_cast<uint8_t>(data[pos])) << 8) |
                         static_cast<uint16_t>(static_cast<uint8_t>(data[pos + 1]));
    pos += 2;
    if (pos + len > limit) return false;
    out = data.mid(pos, len);
    pos += len;
    return true;
}

void appendUserProp(QByteArray& props, const QByteArray& k, const QByteArray& v) {
    props.append(static_cast<char>(0x26));
    appendMqttUtf8(props, k);
    appendMqttUtf8(props, v);
}

QByteArray buildMqttConnect(const QString& clientId, const QString& qrCodeId) {
    QByteArray props;
    props.append(static_cast<char>(0x15)); // AUTH_METHOD
    appendMqttUtf8(props, "pass");
    appendUserProp(props, "tmeAppID", "qqmusic");
    appendUserProp(props, "business", "management");
    appendUserProp(props, "hashTag", qrCodeId.toUtf8());
    appendUserProp(props, "clientTag", "management.user");
    appendUserProp(props, "userID", qrCodeId.toUtf8());

    QByteArray body;
    appendMqttUtf8(body, "MQTT");
    body.append(static_cast<char>(0x05)); // protocol level 5
    body.append(static_cast<char>(0x02)); // clean start
    appendU16Be(body, static_cast<uint16_t>(kMqttKeepAliveSec));
    appendVarInt(body, static_cast<uint32_t>(props.size()));
    body.append(props);
    appendMqttUtf8(body, clientId.toUtf8());

    QByteArray pkt;
    pkt.append(static_cast<char>(0x10)); // CONNECT
    appendVarInt(pkt, static_cast<uint32_t>(body.size()));
    pkt.append(body);
    return pkt;
}

QByteArray buildMqttSubscribe(uint16_t packetId, const QString& topic) {
    QByteArray props;
    appendUserProp(props, "authorization", "tmelogin");
    appendUserProp(props, "pubsub", "unicast");

    QByteArray body;
    appendU16Be(body, packetId);
    appendVarInt(body, static_cast<uint32_t>(props.size()));
    body.append(props);
    appendMqttUtf8(body, topic.toUtf8());
    body.append(static_cast<char>(0x00)); // QoS 0

    QByteArray pkt;
    pkt.append(static_cast<char>(0x82)); // SUBSCRIBE
    appendVarInt(pkt, static_cast<uint32_t>(body.size()));
    pkt.append(body);
    return pkt;
}

QByteArray buildMqttPuback(uint16_t packetId) {
    QByteArray pkt;
    pkt.append(static_cast<char>(0x40)); // PUBACK
    pkt.append(static_cast<char>(0x02)); // remaining length = 2 (no reason/props -> success)
    appendU16Be(pkt, packetId);
    return pkt;
}

QByteArray buildMqttPingReq() {
    QByteArray pkt;
    pkt.append(static_cast<char>(0xC0)); // PINGREQ
    pkt.append(static_cast<char>(0x00));
    return pkt;
}

bool decodeMqttProps(const QByteArray& data,
                     qsizetype& pos,
                     qsizetype limit,
                     QString& serverRef,
                     QHash<QString, QString>& userProps) {
    uint32_t propsLen = 0;
    if (!readVarIntBounded(data, pos, limit, propsLen)) return false;
    const qsizetype end = pos + static_cast<qsizetype>(propsLen);
    if (end > limit) return false;

    while (pos < end) {
        const uint8_t id = static_cast<uint8_t>(data[pos++]);
        switch (id) {
            case 0x01: case 0x17: case 0x19: case 0x24:
            case 0x25: case 0x28: case 0x29: case 0x2A:
                if (pos + 1 > end) return false;
                pos += 1;
                break;
            case 0x13: case 0x21: case 0x22: case 0x23:
                if (pos + 2 > end) return false;
                pos += 2;
                break;
            case 0x02: case 0x11: case 0x18: case 0x27:
                if (pos + 4 > end) return false;
                pos += 4;
                break;
            case 0x0B: {
                uint32_t tmp = 0;
                if (!readVarIntBounded(data, pos, end, tmp)) return false;
                break;
            }
            case 0x03: case 0x08: case 0x12: case 0x15:
            case 0x1A: case 0x1C: case 0x1F: {
                QByteArray s;
                if (!readMqttUtf8Bounded(data, pos, end, s)) return false;
                if (id == 0x1C) serverRef = QString::fromUtf8(s);
                break;
            }
            case 0x09: case 0x16: {
                QByteArray b;
                if (!readMqttUtf8Bounded(data, pos, end, b)) return false;
                break;
            }
            case 0x26: {
                QByteArray k, v;
                if (!readMqttUtf8Bounded(data, pos, end, k) ||
                    !readMqttUtf8Bounded(data, pos, end, v)) {
                    return false;
                }
                userProps.insert(QString::fromUtf8(k), QString::fromUtf8(v));
                break;
            }
            default:
                return false;
        }
    }
    return true;
}

QString buildRedirectPath(const QString& currentPath, const QString& serverRef) {
    QString base = QString::fromLatin1(kMqttDefaultPath);
    if (!currentPath.isEmpty() && currentPath.startsWith(base)) {
        // Keep base /ws/handshake to avoid stacking old host segments
    } else if (!currentPath.isEmpty()) {
        base = currentPath;
    }
    while (base.endsWith(QLatin1Char('/'))) base.chop(1);
    QString ref = serverRef.trimmed();
    while (ref.startsWith(QLatin1Char('/'))) ref = ref.mid(1);
    return base + QLatin1Char('/') + ref;
}

QString decodeLyricField(const QString& value, bool crypt) {
    if (value.isEmpty()) return {};
    if (auto dec = qqdes::decryptQrcHex(value)) {
        return *dec;
    }
    if (!crypt) return value;
    // Allow plaintext fallback when server returns unencrypted LRC/QRC/XML despite crypt=1
    if (value.contains(QLatin1Char('[')) || value.contains(QLatin1Char('<')) ||
        value.contains(QLatin1Char('\n'))) {
        return value;
    }
    return {};
}

std::vector<LrcLine> parseQrcOrLrcLines(const QString& text) {
    if (text.isEmpty()) return {};
    auto qrc = QrcParser::parse(text);
    if (!qrc.empty()) return qrc;
    return LrcParser::parse(text);
}

QString extractQrsigFromSetCookies(const QNetworkReply* reply) {
    if (!reply) return {};
    const auto pairs = reply->rawHeaderPairs();
    for (const auto& [name, val] : pairs) {
        if (name.compare("set-cookie", Qt::CaseInsensitive) != 0) continue;
        const auto lines = val.split('\n');
        for (const QByteArray& line : lines) {
            const QByteArray kv = line.split(';').first().trimmed();
            const qsizetype eq = kv.indexOf('=');
            if (eq <= 0) continue;
            const QByteArray k = kv.left(eq).trimmed();
            const QByteArray v = kv.mid(eq + 1).trimmed();
            if (k == "qrsig" && !v.isEmpty()) {
                return QString::fromUtf8(v);
            }
        }
    }
    return {};
}

} // namespace

QqClient::QqClient(QObject* parent)
    : QObject(parent),
      nam_(new QNetworkAccessManager(this)),
      directCnConnection_(true),
      deviceId_(QString::fromLatin1(CryptoUtils::randomHex(8))) {
    nam_->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
}

QqClient::~QqClient() {
    cancelAppQrMqtt();
}

void QqClient::setDirectCnConnection(bool direct) {
    directCnConnection_ = direct;
    nam_->setProxy(direct
                       ? QNetworkProxy(QNetworkProxy::NoProxy)
                       : QNetworkProxy(QNetworkProxy::DefaultProxy));
}

bool QqClient::directCnConnection() const {
    return directCnConnection_;
}

void QqClient::setCookie(const QString& cookieStr) {
    cookie_ = cookieStr.trimmed();
    const auto parsed = parseCookieHeader(cookie_);
    if (parsed.fields.contains(QStringLiteral("euin")) &&
        !parsed.fields.value(QStringLiteral("euin")).isEmpty()) {
        encryptUin_ = parsed.fields.value(QStringLiteral("euin"));
    }
}

QString QqClient::cookie() const {
    return cookie_;
}

void QqClient::clearSession() {
    cookie_.clear();
    encryptUin_.clear();
    cancelAppQrMqtt();
}

void QqClient::setDeviceId(const QString& hex16) {
    if (!hex16.trimmed().isEmpty()) {
        deviceId_ = hex16.trimmed().toLower();
    }
}

QString QqClient::deviceId() const {
    return deviceId_;
}

bool QqClient::isLoggedIn() const {
    return parseCookieHeader(cookie_).isLoggedIn();
}

int64_t QqClient::uin() const {
    return parseCookieHeader(cookie_).uin;
}

QString QqClient::musicKey() const {
    return parseCookieHeader(cookie_).musicKey;
}

QString QqClient::encryptUin() const {
    return encryptUin_;
}

// ---------------------------------------------------------------------------
// Static helpers
// ---------------------------------------------------------------------------

QqClient::ParsedCookie QqClient::parseCookieHeader(const QString& cookieStr) {
    ParsedCookie out;
    const auto pairs = parseOrderedCookiePairs(cookieStr);
    for (const auto& [k, v] : pairs) {
        out.fields.insert(k, v);
    }

    QString rawUin = out.fields.value(QStringLiteral("uin"));
    if (rawUin.isEmpty()) rawUin = out.fields.value(QStringLiteral("wxuin"));
    if (!rawUin.isEmpty()) out.uin = parseQqUinDigits(rawUin);

    out.musicKey = out.fields.value(QStringLiteral("qqmusic_key"));
    if (out.musicKey.isEmpty()) {
        out.musicKey = out.fields.value(QStringLiteral("qm_keyst"));
    }
    return out;
}

QString QqClient::mergeCookies(const QString& oldCookie, const QString& newCookie) {
    QList<std::pair<QString, QString>> merged = parseOrderedCookiePairs(oldCookie);
    QHash<QString, qsizetype> index;
    for (qsizetype i = 0; i < merged.size(); ++i) {
        index.insert(merged[i].first, i);
    }
    const auto incoming = parseOrderedCookiePairs(newCookie);
    for (const auto& [k, v] : incoming) {
        if (index.contains(k)) {
            merged[index.value(k)].second = v;
        } else {
            index.insert(k, merged.size());
            merged.push_back({k, v});
        }
    }
    QStringList parts;
    parts.reserve(merged.size());
    for (const auto& [k, v] : merged) {
        parts.push_back(k + QLatin1Char('=') + v);
    }
    return parts.join(QStringLiteral("; "));
}

QString QqClient::filterRequestCookie(const QString& cookieStr) {
    static const QStringList kKeepKeys = {
        QStringLiteral("uin"),
        QStringLiteral("wxuin"),
        QStringLiteral("qqmusic_key"),
        QStringLiteral("qm_keyst"),
        QStringLiteral("psrf_qqunionid"),
        QStringLiteral("psrf_qqopenid"),
        QStringLiteral("psrf_access_token_expiresAt"),
        QStringLiteral("wxrefresh_token"),
        QStringLiteral("refresh_token"),
        QStringLiteral("psrf_musickey_createtime"),
        QStringLiteral("euin"),
        QStringLiteral("psrf_qqrefresh_token"),
        QStringLiteral("qqmusic_uin"),
    };
    const auto parsed = parseCookieHeader(cookieStr);
    QStringList out;
    for (const QString& k : kKeepKeys) {
        const QString v = parsed.fields.value(k);
        if (!v.isEmpty()) {
            out.push_back(k + QLatin1Char('=') + v);
        }
    }
    return out.join(QStringLiteral("; "));
}

int64_t QqClient::ptqrHash33(const QString& qrsig) {
    uint32_t h = 0;
    for (QChar ch : qrsig) {
        h = ((h << 5) + h + static_cast<uint32_t>(ch.unicode())) & 0xFFFFFFFFU;
    }
    return static_cast<int64_t>(h & 0x7FFFFFFFU);
}

std::optional<QqClient::PtuiCb> QqClient::parsePtuiCb(const QString& body) {
    const qsizetype start = body.indexOf(QLatin1String("ptuiCB("));
    if (start < 0) return std::nullopt;

    QStringList fields;
    QString current;
    bool inQuote = false;
    qsizetype i = start + 7;
    while (i < body.size()) {
        const QChar ch = body[i];
        if (ch == QLatin1Char('\'')) {
            inQuote = !inQuote;
            if (!inQuote) {
                fields.push_back(current);
                current.clear();
            }
            ++i;
        } else if (!inQuote && (ch == QLatin1Char(',') || ch == QLatin1Char(')'))) {
            ++i;
            if (fields.size() >= 6) break;
        } else {
            current.append(ch);
            ++i;
        }
    }
    if (fields.size() < 5) return std::nullopt;

    bool ok = false;
    const int code = fields[0].trimmed().toInt(&ok);
    if (!ok) return std::nullopt;

    PtuiCb cb;
    cb.code = code;
    cb.url = fields[2].trimmed();
    cb.message = fields[4];
    switch (code) {
        case 0:  cb.state = QrLoginState::Success; break;
        case 67: cb.state = QrLoginState::Scanned; break;
        case 66: cb.state = QrLoginState::Waiting; break;
        case 65: cb.state = QrLoginState::Expired; break;
        default: cb.state = QrLoginState::Failed; break;
    }
    return cb;
}

QString QqClient::filePrefix(FileType t) {
    switch (t) {
        case FileType::M500: return QStringLiteral("M500");
        case FileType::M800: return QStringLiteral("M800");
        case FileType::C400: return QStringLiteral("C400");
        case FileType::F000: return QStringLiteral("F000");
        case FileType::RS01: return QStringLiteral("RS01");
        case FileType::AI00: return QStringLiteral("AI00");
        case FileType::Q000: return QStringLiteral("Q000");
        case FileType::Q001: return QStringLiteral("Q001");
    }
    return QStringLiteral("M500");
}

QString QqClient::fileExt(FileType t) {
    switch (t) {
        case FileType::M500:
        case FileType::M800:
            return QStringLiteral("mp3");
        case FileType::C400:
            return QStringLiteral("m4a");
        case FileType::F000:
        case FileType::RS01:
        case FileType::AI00:
        case FileType::Q000:
        case FileType::Q001:
            return QStringLiteral("flac");
    }
    return QStringLiteral("mp3");
}

std::string_view QqClient::ncrustLevelOf(FileType t) noexcept {
    switch (t) {
        case FileType::C400: return "standard"; // 96k M4A
        case FileType::M500: return "standard"; // 128k MP3
        case FileType::M800: return "exhigh";   // 320k MP3
        case FileType::F000: return "lossless"; // FLAC
        case FileType::RS01: return "hires";    // Hi-Res FLAC
        case FileType::AI00: return "jymaster"; // Master FLAC
        case FileType::Q000: return "jyeffect"; // Spatial FLAC
        case FileType::Q001: return "dolby";    // Dolby / top tier
    }
    return "standard";
}

int64_t QqClient::knownBitrateOf(FileType t) noexcept {
    switch (t) {
        case FileType::M500: return 128000;
        case FileType::M800: return 320000;
        case FileType::C400: return 96000;
        default:             return 0;
    }
}

std::optional<QqClient::FileType> QqClient::fileTypeOfFileName(const QString& fileName) {
    static constexpr std::array<FileType, 8> kAll = {
        FileType::Q001, FileType::Q000, FileType::AI00, FileType::RS01,
        FileType::F000, FileType::C400, FileType::M800, FileType::M500,
    };
    for (FileType t : kAll) {
        if (fileName.startsWith(filePrefix(t))) return t;
    }
    return std::nullopt;
}

std::vector<QqClient::FileType> QqClient::vkeyAttemptsFor(std::string_view requestedLevel) {
    auto rankOf = [](FileType t) -> int {
        switch (t) {
            case FileType::C400: return 0;
            case FileType::M500: return 1;
            case FileType::M800: return 2;
            case FileType::F000: return 3;
            case FileType::RS01: return 4;
            case FileType::AI00: return 5;
            case FileType::Q000: return 6;
            case FileType::Q001: return 7;
        }
        return 0;
    };

    const std::string_view normalized = QualityLadder::normalizeCapabilityLevel(requestedLevel);
    std::vector<FileType> ladder;
    if (normalized == "dolby") {
        ladder = {FileType::Q001, FileType::Q000, FileType::AI00, FileType::RS01};
    } else if (normalized == "jymaster") {
        ladder = {FileType::AI00, FileType::RS01};
    } else if (normalized == "jyeffect") {
        ladder = {FileType::Q000, FileType::RS01};
    } else if (normalized == "hires") {
        ladder = {FileType::RS01};
    } else if (normalized == "lossless") {
        ladder = {FileType::F000};
    } else if (normalized == "exhigh") {
        return {FileType::M800, FileType::M500, FileType::C400};
    } else if (normalized == "higher") {
        return {FileType::M800, FileType::M500, FileType::C400};
    } else if (normalized == "standard") {
        return {FileType::M500};
    } else {
        ladder = {FileType::F000};
    }

    int floorRank = 100;
    for (FileType t : ladder) floorRank = std::min(floorRank, rankOf(t));

    static constexpr std::array<FileType, 3> kTail = {
        FileType::F000, FileType::M800, FileType::M500,
    };
    for (FileType t : kTail) {
        if (rankOf(t) < floorRank && std::find(ladder.begin(), ladder.end(), t) == ladder.end()) {
            ladder.push_back(t);
        }
    }
    return ladder;
}

QStringList QqClient::buildVkeyFilenames(const QString& mediaMid, std::string_view requestedLevel) {
    QStringList names;
    const auto attempts = vkeyAttemptsFor(requestedLevel);
    names.reserve(static_cast<qsizetype>(attempts.size()));
    for (FileType t : attempts) {
        names.push_back(filePrefix(t) + mediaMid + QLatin1Char('.') + fileExt(t));
    }
    return names;
}

std::optional<SongItem> QqClient::parseSongJson(const QJsonObject& obj) {
    QString mid = obj.value(QStringLiteral("mid")).toString();
    if (mid.isEmpty()) mid = obj.value(QStringLiteral("songmid")).toString();
    if (mid.isEmpty()) return std::nullopt;

    int64_t rawId = obj.value(QStringLiteral("id")).toInteger(0);
    if (rawId <= 0) rawId = obj.value(QStringLiteral("songid")).toInteger(0);
    SongItem s;
    s.id = makeQqId(rawId, mid.toStdString());
    if (rawId > 0 && rawId < QQ_ID_FLAG) s.qqSongId = rawId;
    QString name = obj.value(QStringLiteral("name")).toString();
    if (name.isEmpty()) name = obj.value(QStringLiteral("title")).toString();
    if (name.isEmpty()) name = obj.value(QStringLiteral("songname")).toString();
    s.name = name.toStdString();
    s.source = "qqmusic";
    s.sourceId = mid.toStdString();

    const QJsonObject fileObj = obj.value(QStringLiteral("file")).toObject();
    QString mediaMid = fileObj.value(QStringLiteral("media_mid")).toString();
    if (mediaMid.isEmpty()) mediaMid = obj.value(QStringLiteral("strMediaMid")).toString();
    s.mediaId = mediaMid.isEmpty() ? mid.toStdString() : mediaMid.toStdString();

    // Parse file sizes into privilege.maxBrLevel
    const int64_t sizeHires = fileObj.value(QStringLiteral("size_hires")).toInteger(0);
    const int64_t sizeFlac = fileObj.value(QStringLiteral("size_flac")).toInteger(
        obj.value(QStringLiteral("sizeflac")).toInteger(0));
    const int64_t size320 = fileObj.value(QStringLiteral("size_320mp3")).toInteger(
        obj.value(QStringLiteral("size320")).toInteger(0));
    const int64_t size128 = fileObj.value(QStringLiteral("size_128mp3")).toInteger(
        obj.value(QStringLiteral("size128")).toInteger(0));
    std::string maxBr;
    if (sizeHires > 0) maxBr = "hires";
    else if (sizeFlac > 0) maxBr = "lossless";
    else if (size320 > 0) maxBr = "exhigh";
    else if (size128 > 0) maxBr = "standard";
    if (!maxBr.empty()) {
        SongPrivilege priv;
        priv.maxBrLevel = std::move(maxBr);
        s.privilege = std::move(priv);
    }

    const auto singers = obj.value(QStringLiteral("singer")).toArray();
    for (const auto& sv : singers) {
        const auto so = sv.toObject();
        const QString sname = so.value(QStringLiteral("name")).toString();
        if (sname.isEmpty()) continue;
        ArtistItem a;
        const int64_t sid = so.value(QStringLiteral("id")).toInteger(0);
        if (sid > 0) a.id = sid;
        a.name = sname.toStdString();
        const QString smid = so.value(QStringLiteral("mid")).toString();
        if (!smid.isEmpty()) a.mid = smid.toStdString();
        s.artists.push_back(std::move(a));
    }

    if (obj.value(QStringLiteral("album")).isObject()) {
        const auto ao = obj.value(QStringLiteral("album")).toObject();
        AlbumItem al;
        const int64_t aid = ao.value(QStringLiteral("id")).toInteger(0);
        if (aid > 0) al.id = aid;
        const QString aname = ao.value(QStringLiteral("name")).toString();
        if (!aname.isEmpty()) al.name = aname.toStdString();
        const QString amid = ao.value(QStringLiteral("mid")).toString();
        if (!amid.isEmpty()) al.mid = amid.toStdString(); // NEVER pmid for identity
        QString photoId = ao.value(QStringLiteral("pmid")).toString();
        if (photoId.isEmpty()) photoId = amid;
        if (!photoId.isEmpty()) {
            al.picUrl = QString::fromLatin1(kCoverTemplate).arg(photoId).toStdString();
        }
        s.album = std::move(al);
    } else if (!obj.value(QStringLiteral("albummid")).toString().isEmpty()) {
        AlbumItem al;
        const QString amid = obj.value(QStringLiteral("albummid")).toString();
        al.mid = amid.toStdString();
        const QString aname = obj.value(QStringLiteral("albumname")).toString();
        if (!aname.isEmpty()) al.name = aname.toStdString();
        al.picUrl = QString::fromLatin1(kCoverTemplate).arg(amid).toStdString();
        s.album = std::move(al);
    }

    const int64_t intervalSec = obj.value(QStringLiteral("interval")).toInteger(0);
    if (intervalSec > 0) s.durationMs = intervalSec * 1000LL;

    const QJsonObject payObj = obj.value(QStringLiteral("pay")).toObject();
    if (payObj.value(QStringLiteral("pay_play")).toInt(0) == 1 ||
        payObj.value(QStringLiteral("payplay")).toInt(0) == 1) {
        s.memberOnly = true;
    }

    return s;
}

std::optional<Playlist> QqClient::parsePlaylistJson(const QJsonObject& obj,
                                                    const QString& ownerId,
                                                    bool owned) {
    int64_t tid = obj.value(QStringLiteral("tid")).toInteger(0);
    if (tid <= 0) tid = obj.value(QStringLiteral("dissid")).toInteger(0);
    if (tid <= 0) tid = obj.value(QStringLiteral("disstid")).toInteger(0);
    if (tid <= 0) tid = obj.value(QStringLiteral("id")).toInteger(0);
    int64_t dirId = obj.value(QStringLiteral("dirId")).toInteger(0);
    if (dirId <= 0) dirId = obj.value(QStringLiteral("dirid")).toInteger(0);

    if (tid <= 0 && dirId <= 0) return std::nullopt;

    Playlist pl;
    pl.key.source = MusicSource::QqMusic;
    pl.key.id = (tid > 0) ? std::to_string(tid) : ("dir:" + std::to_string(dirId));
    pl.key.ownerId = ownerId.isEmpty() ? "anonymous" : ownerId.toStdString();

    QString name = obj.value(QStringLiteral("dirName")).toString();
    if (name.isEmpty()) name = obj.value(QStringLiteral("title")).toString();
    if (name.isEmpty()) name = obj.value(QStringLiteral("name")).toString();
    if (name.isEmpty()) name = obj.value(QStringLiteral("dissname")).toString();
    pl.name = name.toStdString();

    QString cover = obj.value(QStringLiteral("bigpicUrl")).toString();
    if (cover.isEmpty()) cover = obj.value(QStringLiteral("picUrl")).toString();
    if (cover.isEmpty()) cover = obj.value(QStringLiteral("picurl")).toString();
    if (cover.isEmpty()) cover = obj.value(QStringLiteral("logo")).toString();
    if (!cover.isEmpty()) pl.coverUrl = normalizeHttps(cover).toStdString();

    int count = obj.value(QStringLiteral("songNum")).toInt(-1);
    if (count < 0) count = obj.value(QStringLiteral("songnum")).toInt(-1);
    if (count < 0) count = obj.value(QStringLiteral("song_cnt")).toInt(0);
    pl.trackCount = std::max(0, count);

    int64_t updated = obj.value(QStringLiteral("updateTime")).toInteger(0);
    if (updated <= 0) updated = obj.value(QStringLiteral("update_time")).toInteger(0);
    if (updated <= 0) updated = obj.value(QStringLiteral("orderTime")).toInteger(0);
    pl.updatedAt = updated;

    pl.isOwned = owned;
    pl.isFavorite = (dirId == kFavoriteDirId);
    pl.dirId = dirId;
    return pl;
}

SongUrlResult QqClient::parseVkeyResponse(const QJsonObject& reqObj,
                                          const SongItem& song,
                                          const QString& requestedLevel,
                                          bool loggedIn) {
    SongUrlResult out;
    out.requestedLevel = requestedLevel.toStdString();

    const QJsonObject data = reqObj.value(QStringLiteral("data")).toObject();
    if (data.isEmpty()) {
        out.failure = ResolveFailureKind::Unknown;
        out.errorMessage = resolveFailureLabel(out.failure).toStdString();
        return out;
    }

    QString sip;
    const auto sipArr = data.value(QStringLiteral("sip")).toArray();
    for (const auto& sv : sipArr) {
        const QString s = sv.toString().trimmed();
        if (!s.isEmpty()) {
            sip = normalizeHttps(s);
            break;
        }
    }

    const auto list = data.value(QStringLiteral("midurlinfo")).toArray();
    QHash<int, QJsonObject> byType;
    for (const auto& ev : list) {
        const auto eo = ev.toObject();
        const auto ft = fileTypeOfFileName(eo.value(QStringLiteral("filename")).toString());
        if (ft) byType.insert(static_cast<int>(*ft), eo);
    }

    const auto attempts = vkeyAttemptsFor(requestedLevel.toStdString());
    bool sawNeedLogin = false;
    bool sawNeedVip = false;
    bool sawNeedPurchase = false;
    bool sawTrialOnly = false;
    QString lastTips;
    std::optional<SongUrlResult> trialFallback;

    for (FileType ft : attempts) {
        const auto it = byType.constFind(static_cast<int>(ft));
        if (it == byType.constEnd()) continue;
        const QJsonObject& entry = it.value();
        const QString purl = entry.value(QStringLiteral("purl")).toString().trimmed();
        const QString ekey = entry.value(QStringLiteral("ekey")).toString().trimmed();
        const int code = entry.value(QStringLiteral("result")).toInt(0);
        const int pneedbuy = entry.value(QStringLiteral("pneedbuy")).toInt(0);
        const int isbuy = entry.value(QStringLiteral("isbuy")).toInt(0);
        const bool hasType = entry.contains(QStringLiteral("type"));
        const int trialType = hasType ? entry.value(QStringLiteral("type")).toInt(0) : 0;
        const QString tips = entry.value(QStringLiteral("tips")).toString();
        if (!tips.isEmpty()) lastTips = tips;

        // Skip encrypted QMCv2 streams (ekey non-empty) that mpv cannot play unencrypted
        if (!purl.isEmpty() && ekey.isEmpty()) {
            const bool isTrialEntry =
                (code != 0 && code != 200) ||
                (pneedbuy == 1 && isbuy == 0) ||
                (hasType && trialType == -1);

            SongUrlResult candidate;
            candidate.ok = true;
            candidate.requestedLevel = requestedLevel.toStdString();
            candidate.url = composeVkeyUrl(purl, sip).toStdString();
            candidate.actualLevel = std::string(ncrustLevelOf(ft));
            candidate.levelFromFile = true;
            candidate.br = knownBitrateOf(ft);
            candidate.type = fileExt(ft).toStdString();
            if (candidate.actualLevel != candidate.requestedLevel) {
                candidate.fallbackFromLevel = candidate.requestedLevel;
            }
            candidate.cacheKey = "qqmusic:" + std::to_string(song.id) + ":" + candidate.actualLevel;

            if (!isTrialEntry) {
                return candidate;
            }
            candidate.isTrial = true;
            if (pneedbuy == 1 && isbuy == 0) {
                candidate.trialReason = "album";
            } else if (!loggedIn) {
                candidate.trialReason = "login";
            } else {
                candidate.trialReason = "vip";
            }
            if (!trialFallback) {
                trialFallback = std::move(candidate);
            }
            sawTrialOnly = true;
            continue;
        }

        if (pneedbuy == 1 && isbuy == 0) {
            sawNeedPurchase = true;
        } else if (hasType && trialType == -1) {
            sawTrialOnly = true;
        } else if (code == kResultNeedLoginOrVip) {
            if (loggedIn) sawNeedVip = true;
            else sawNeedLogin = true;
        }
    }

    if (trialFallback) {
        return *trialFallback;
    }

    // Priority order matching QqRejection.kt — NEVER emits CopyrightGone!
    if (sawNeedLogin) out.failure = ResolveFailureKind::NeedLogin;
    else if (sawNeedVip) out.failure = ResolveFailureKind::NeedVip;
    else if (sawNeedPurchase) out.failure = ResolveFailureKind::NeedPurchase;
    else if (sawTrialOnly) out.failure = ResolveFailureKind::NeedVip;
    else out.failure = ResolveFailureKind::Unknown;

    out.errorMessage = lastTips.isEmpty()
                           ? resolveFailureLabel(out.failure).toStdString()
                           : lastTips.toStdString();
    return out;
}

// ---------------------------------------------------------------------------
// Comm builders & transport
// ---------------------------------------------------------------------------

QString QqClient::guid() const {
    const QByteArray digest = CryptoUtils::sha256Bytes(deviceId_.toUtf8() + ":guid");
    uint64_t val = 0;
    const int n = std::min<int>(8, static_cast<int>(digest.size()));
    for (int i = 0; i < n; ++i) {
        val = (val << 8) | static_cast<uint8_t>(digest[i]);
    }
    const uint64_t tenDigit = 1000000000ULL + (val % 9000000000ULL);
    return QString::number(tenDigit);
}

QString QqClient::qimei36() const {
    return QString::fromLatin1(CryptoUtils::sha256Hex(deviceId_.toUtf8() + ":qimei36").left(36));
}

QJsonObject QqClient::buildAppComm(std::optional<int> tmeLoginType) const {
    QJsonObject comm;
    comm.insert(QStringLiteral("ct"), 11);
    comm.insert(QStringLiteral("cv"), 14090008);
    comm.insert(QStringLiteral("v"), 14090008);
    comm.insert(QStringLiteral("chid"), QStringLiteral("10003505"));
    comm.insert(QStringLiteral("tmeAppID"), QStringLiteral("qqmusic"));
    comm.insert(QStringLiteral("QIMEI36"), qimei36());
    comm.insert(QStringLiteral("OpenUDID"), deviceId_);
    comm.insert(QStringLiteral("udid"), deviceId_);
    comm.insert(QStringLiteral("aid"), deviceId_);
    comm.insert(QStringLiteral("os_ver"), QStringLiteral("10"));
    comm.insert(QStringLiteral("phonetype"), QStringLiteral("MI 10"));
    comm.insert(QStringLiteral("uin"), QStringLiteral("0"));
    comm.insert(QStringLiteral("format"), QStringLiteral("json"));

    const auto parsed = parseCookieHeader(cookie_);
    if (tmeLoginType.has_value()) {
        comm.insert(QStringLiteral("tmeLoginType"), *tmeLoginType);
    } else if (parsed.isLoggedIn()) {
        const QString uinStr = QString::number(parsed.uin);
        const bool isWechat = parsed.musicKey.startsWith(QLatin1String("W_X_")) ||
                              (!parsed.fields.value(QStringLiteral("wxuin")).isEmpty() &&
                               parsed.fields.value(QStringLiteral("uin")).isEmpty());
        comm.insert(QStringLiteral("uin"), uinStr);
        comm.insert(QStringLiteral("qq"), uinStr);
        comm.insert(QStringLiteral("authst"), parsed.musicKey);
        comm.insert(QStringLiteral("tmeLoginType"), isWechat ? 1 : 2);
    }
    return comm;
}

QJsonObject QqClient::buildWebComm() const {
    const auto parsed = parseCookieHeader(cookie_);
    QJsonObject comm;
    comm.insert(QStringLiteral("ct"), 24);
    comm.insert(QStringLiteral("cv"), 4747474);
    comm.insert(QStringLiteral("v"), 4747474);
    comm.insert(QStringLiteral("platform"), QStringLiteral("yqq.json"));
    comm.insert(QStringLiteral("chid"), QStringLiteral("0"));
    comm.insert(QStringLiteral("uin"), parsed.uin > 0 ? QString::number(parsed.uin) : QStringLiteral("0"));
    comm.insert(QStringLiteral("format"), QStringLiteral("json"));
    comm.insert(QStringLiteral("inCharset"), QStringLiteral("utf-8"));
    comm.insert(QStringLiteral("outCharset"), QStringLiteral("utf-8"));
    comm.insert(QStringLiteral("notice"), 0);
    comm.insert(QStringLiteral("need_new_code"), 1);
    comm.insert(QStringLiteral("g_tk"), 5381);
    comm.insert(QStringLiteral("g_tk_new_20200303"), 5381);
    return comm;
}

void QqClient::postMusicu(
    const QJsonObject& requestObj,
    bool appIdentity,
    bool sendCookie,
    std::optional<int> tmeLoginType,
    std::function<void(int, const QJsonObject&, const QString&)> done,
    int timeoutMs) {
    QJsonObject body;
    body.insert(QStringLiteral("comm"), appIdentity ? buildAppComm(tmeLoginType) : buildWebComm());
    body.insert(QStringLiteral("req"), requestObj);

    const QString moduleName = requestObj.value(QStringLiteral("module")).toString();
    QNetworkRequest req(QUrl(QString::fromLatin1(kMusicuUrl)));
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(appIdentity ? kUaApp : kUaWeb));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json; charset=utf-8"));
    req.setRawHeader("Referer", "https://y.qq.com/");
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : 15000);

    if (sendCookie) {
        const QString filtered = filterRequestCookie(cookie_);
        if (!filtered.isEmpty()) req.setRawHeader("Cookie", filtered.toUtf8());
    }

    QPointer<QqClient> self(this);
    QNetworkReply* reply = nam_->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [self, reply, moduleName, done = std::move(done)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = reply->readAll();
        const QString errStr = (reply->error() == QNetworkReply::NoError) ? QString{} : reply->errorString();
        reply->deleteLater();
        if (!self) return;
        if (httpStatus < 200 || httpStatus >= 300 || payload.isEmpty()) {
            done(httpStatus, {}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(payload).object();
        QJsonObject reqObj = root.value(QStringLiteral("req")).toObject();
        if (reqObj.isEmpty() && !moduleName.isEmpty()) {
            reqObj = root.value(moduleName).toObject();
        }
        done(httpStatus, reqObj, errStr);
    });
}

void QqClient::postMusicuEnvelope(
    const QJsonObject& envelope,
    const QString& moduleName,
    bool appIdentity,
    std::function<void(int, const QJsonObject&, const QString&)> done,
    int timeoutMs) {
    QJsonObject body = envelope;
    if (appIdentity) {
        body.insert(QStringLiteral("comm"), buildAppComm());
    }

    QNetworkRequest req(QUrl(QString::fromLatin1(kMusicuUrl)));
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(appIdentity ? kUaApp : kUaWeb));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json; charset=utf-8"));
    req.setRawHeader("Referer", "https://y.qq.com/");
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : 8000);

    const QString filtered = filterRequestCookie(cookie_);
    if (!filtered.isEmpty()) req.setRawHeader("Cookie", filtered.toUtf8());

    QPointer<QqClient> self(this);
    QNetworkReply* reply = nam_->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [self, reply, moduleName, done = std::move(done)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = reply->readAll();
        const QString errStr = (reply->error() == QNetworkReply::NoError) ? QString{} : reply->errorString();
        reply->deleteLater();
        if (!self) return;
        if (httpStatus < 200 || httpStatus >= 300 || payload.isEmpty()) {
            done(httpStatus, {}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(payload).object();
        QJsonObject reqObj = root.value(QStringLiteral("req")).toObject();
        if (reqObj.isEmpty() && !moduleName.isEmpty()) {
            reqObj = root.value(moduleName).toObject();
        }
        done(httpStatus, reqObj, errStr);
    });
}

void QqClient::legacyGet(const QUrl& url,
                         std::function<void(int, const QJsonObject&, const QString&)> done,
                         int timeoutMs) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(kUaWeb));
    req.setRawHeader("Referer", "https://y.qq.com/");
    req.setTransferTimeout(timeoutMs > 0 ? timeoutMs : 8000);
    const QString filtered = filterRequestCookie(cookie_);
    if (!filtered.isEmpty()) req.setRawHeader("Cookie", filtered.toUtf8());

    QPointer<QqClient> self(this);
    QNetworkReply* reply = nam_->get(req);
    connect(reply, &QNetworkReply::finished, this, [self, reply, done = std::move(done)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = reply->readAll();
        const QString errStr = (reply->error() == QNetworkReply::NoError) ? QString{} : reply->errorString();
        reply->deleteLater();
        if (!self) return;
        if (httpStatus < 200 || httpStatus >= 300 || payload.isEmpty()) {
            done(httpStatus, {}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
            return;
        }
        done(httpStatus, QJsonDocument::fromJson(payload).object(), {});
    });
}

// ---------------------------------------------------------------------------
// Public async APIs
// ---------------------------------------------------------------------------

void QqClient::search(const QString& query,
                      SearchType type,
                      int page,
                      int limit,
                      SearchCallback callback) {
    SearchResult empty;
    SourceSearchStatus st;
    st.source = MusicSource::QqMusic;
    if (query.trimmed().isEmpty()) {
        st.ok = true;
        empty.statuses.push_back(st);
        if (callback) callback(empty);
        return;
    }

    const int n = std::clamp(limit, 1, 60);
    const int p = std::max(page, 1);

    // Primary for Songs: fast musicu.fcg DoSearchForQQMusicMobile (5000ms timeout)
    if (type == SearchType::Songs) {
        const uint64_t a = static_cast<uint64_t>(QRandomGenerator::global()->bounded(1, 21)) * 18014398509481984ULL;
        const uint64_t b = static_cast<uint64_t>(QRandomGenerator::global()->bounded(0, 4194305)) * 4294967296ULL;
        const uint64_t c = static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch() % 86400000LL);
        const QString searchId = QString::number(a + b + c + (++searchCounter_));

        QJsonObject param;
        param.insert(QStringLiteral("searchid"), searchId);
        param.insert(QStringLiteral("query"), query);
        param.insert(QStringLiteral("search_type"), 0);
        param.insert(QStringLiteral("num_per_page"), n);
        param.insert(QStringLiteral("page_num"), p);
        param.insert(QStringLiteral("highlight"), true);
        param.insert(QStringLiteral("grp"), true);
        param.insert(QStringLiteral("selectors"), QJsonObject{});
        param.insert(QStringLiteral("vec_selectors"), QJsonArray{});

        const QString mod = QStringLiteral("music.search.SearchCgiService");
        QJsonObject reqInner;
        reqInner.insert(QStringLiteral("module"), mod);
        reqInner.insert(QStringLiteral("method"), QStringLiteral("DoSearchForQQMusicMobile"));
        reqInner.insert(QStringLiteral("param"), param);

        QJsonObject envelope;
        envelope.insert(mod, reqInner);

        QPointer<QqClient> self(this);
        postMusicuEnvelope(
            envelope, mod, /*appIdentity=*/true,
            [self, query, p, n, callback = std::move(callback)](int httpStatus,
                                                                const QJsonObject& reqObj,
                                                                const QString&) mutable {
                if (!self) return;
                if (httpStatus >= 200 && httpStatus < 300 && !reqObj.isEmpty() &&
                    reqObj.value(QStringLiteral("code")).toInt(0) == 0) {
                    SearchResult result;
                    SourceSearchStatus status;
                    status.source = MusicSource::QqMusic;

                    const QJsonObject dataObj = reqObj.value(QStringLiteral("data")).toObject();
                    const QJsonObject meta = dataObj.value(QStringLiteral("meta")).toObject();
                    const QJsonObject body = dataObj.value(QStringLiteral("body")).toObject();
                    QJsonArray arr = body.value(QStringLiteral("item_song")).toObject()
                                         .value(QStringLiteral("items")).toArray();
                    if (arr.isEmpty()) {
                        arr = body.value(QStringLiteral("song")).toObject()
                                  .value(QStringLiteral("list")).toArray();
                    }
                    for (const auto& v : arr) {
                        if (auto s = parseSongJson(v.toObject())) result.songs.push_back(std::move(*s));
                    }

                    if (!result.songs.empty()) {
                        int total = meta.value(QStringLiteral("sum")).toInt(0);
                        if (total <= 0) total = meta.value(QStringLiteral("estimate_sum")).toInt(0);
                        if (total <= 0) total = body.value(QStringLiteral("item_song")).toObject()
                                                    .value(QStringLiteral("totalnum")).toInt(0);
                        if (total <= 0) total = static_cast<int>(result.songs.size());
                        status.totalCount = total;

                        if (meta.contains(QStringLiteral("nextpage"))) {
                            status.hasMore = meta.value(QStringLiteral("nextpage")).toInt(-1) > 0;
                        } else if (total > static_cast<int>(result.songs.size())) {
                            status.hasMore = (p * n) < total;
                        } else {
                            status.hasMore = arr.size() >= n;
                        }

                        status.ok = true;
                        result.statuses.push_back(status);
                        if (callback) callback(result);
                        return;
                    }
                }

                // Fallback to legacy endpoint if musicu failed or returned empty
                self->searchLegacy(query, SearchType::Songs, p, n, std::move(callback));
            },
            5000);
        return;
    }

    searchLegacy(query, type, p, n, std::move(callback));
}

void QqClient::searchLegacy(const QString& query,
                            SearchType type,
                            int page,
                            int limit,
                            SearchCallback callback) {
    const int n = std::clamp(limit, 1, 60);
    const int p = std::max(page, 1);
    const QByteArray encW = CryptoUtils::urlEncodeComponent(query.toUtf8());
    QString urlStr = QString::fromLatin1(kLegacyHost) +
                     QStringLiteral("/soso/fcgi-bin/client_search_cp?p=%1&n=%2&w=%3&format=json&cr=1&new_json=1")
                         .arg(p).arg(n).arg(QString::fromLatin1(encW));
    if (type == SearchType::Lyrics) urlStr += QStringLiteral("&t=7");
    else if (type == SearchType::Albums) urlStr += QStringLiteral("&t=8");
    else if (type == SearchType::Artists) urlStr += QStringLiteral("&t=9");

    QPointer<QqClient> self(this);
    legacyGet(QUrl(urlStr),
              [self, type, p, n, callback = std::move(callback)](int httpStatus,
                                                                 const QJsonObject& json,
                                                                 const QString& errStr) {
                  if (!self) return;
                  SearchResult result;
                  SourceSearchStatus status;
                  status.source = MusicSource::QqMusic;

                  const QJsonObject data = json.value(QStringLiteral("data")).toObject();
                  if (httpStatus >= 200 && httpStatus < 300 && !data.isEmpty()) {
                      if (type == SearchType::Albums) {
                          const QJsonObject sub = data.value(QStringLiteral("album")).toObject();
                          const auto arr = sub.value(QStringLiteral("list")).toArray();
                          for (const auto& v : arr) {
                              const auto o = v.toObject();
                              const QString mid = o.value(QStringLiteral("albumMID")).toString();
                              if (mid.isEmpty()) continue;
                              AlbumDetail al;
                              al.source = MusicSource::QqMusic;
                              al.id = makeQqId(o.value(QStringLiteral("albumID")).toInteger(0), mid.toStdString());
                              al.mid = mid.toStdString();
                              al.name = o.value(QStringLiteral("albumName")).toString().toStdString();
                              al.picUrl = QString::fromLatin1(kCoverTemplate).arg(mid).toStdString();
                              const QString sname = o.value(QStringLiteral("singerName")).toString();
                              if (!sname.isEmpty()) al.artist = ArtistItem{std::nullopt, sname.toStdString(), std::nullopt};
                              const int cnt = o.value(QStringLiteral("song_count")).toInt(0);
                              if (cnt > 0) al.size = cnt;
                              result.albums.push_back(std::move(al));
                          }
                          status.totalCount = sub.value(QStringLiteral("totalnum")).toInt(
                              static_cast<int>(result.albums.size()));
                          status.hasMore = (p * n) < status.totalCount;
                          status.ok = true;
                          result.statuses.push_back(status);
                          if (callback) callback(result);
                          return;
                      }
                      if (type == SearchType::Artists) {
                          const QJsonObject sub = data.value(QStringLiteral("singer")).toObject();
                          const auto arr = sub.value(QStringLiteral("list")).toArray();
                          for (const auto& v : arr) {
                              const auto o = v.toObject();
                              const QString mid = o.value(QStringLiteral("singerMID")).toString();
                              if (mid.isEmpty()) continue;
                              ArtistDetail ar;
                              ar.source = MusicSource::QqMusic;
                              ar.id = makeQqId(o.value(QStringLiteral("singerID")).toInteger(0), mid.toStdString());
                              ar.mid = mid.toStdString();
                              ar.name = o.value(QStringLiteral("singerName")).toString().toStdString();
                              ar.picUrl = QStringLiteral("https://y.qq.com/music/photo_new/T001R500x500M000%1.jpg")
                                              .arg(mid).toStdString();
                              ar.albumSize = o.value(QStringLiteral("albumNum")).toInt(0);
                              ar.musicSize = o.value(QStringLiteral("songNum")).toInt(0);
                              result.artists.push_back(std::move(ar));
                          }
                          status.totalCount = sub.value(QStringLiteral("totalnum")).toInt(
                              static_cast<int>(result.artists.size()));
                          status.hasMore = (p * n) < status.totalCount;
                          status.ok = true;
                          result.statuses.push_back(status);
                          if (callback) callback(result);
                          return;
                      }

                      const QString subKey = (type == SearchType::Lyrics)
                                                 ? QStringLiteral("lyric")
                                                 : QStringLiteral("song");
                      const QJsonObject sub = data.value(subKey).toObject();
                      const auto arr = sub.value(QStringLiteral("list")).toArray();
                      for (const auto& v : arr) {
                          if (auto s = parseSongJson(v.toObject())) result.songs.push_back(std::move(*s));
                      }
                      status.totalCount = sub.value(QStringLiteral("totalnum")).toInt(
                          static_cast<int>(result.songs.size()));
                      status.hasMore = (p * n) < status.totalCount;
                      status.ok = true;
                      result.statuses.push_back(status);
                      if (callback) callback(result);
                      return;
                  }

                  status.errorMessage = errStr;
                  result.statuses.push_back(status);
                  if (callback) callback(result);
              },
              5000);
}

void QqClient::fetchSearchSuggest(const QString& query, SuggestCallback callback) {
    if (suggestReply_) {
        suggestReply_->abort();
        suggestReply_->deleteLater();
        suggestReply_.clear();
    }
    const uint64_t gen = ++suggestGen_;

    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        SearchSuggestResult empty;
        empty.query = trimmed;
        if (callback) callback(empty, {});
        return;
    }

    const QByteArray encKey = CryptoUtils::urlEncodeComponent(trimmed.toUtf8());
    const QUrl url(QString::fromLatin1(kLegacyHost) +
                   QStringLiteral("/splcloud/fcgi-bin/smartbox_new.fcg?key=%1&format=json&inCharset=utf-8&outCharset=utf-8&platform=yqq")
                       .arg(QString::fromLatin1(encKey)));

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(kUaWeb));
    req.setRawHeader("Referer", "https://y.qq.com/");
    req.setTransferTimeout(3000);
    const QString filtered = filterRequestCookie(cookie_);
    if (!filtered.isEmpty()) req.setRawHeader("Cookie", filtered.toUtf8());

    QPointer<QqClient> self(this);
    QNetworkReply* reply = nam_->get(req);
    suggestReply_ = reply;
    connect(reply, &QNetworkReply::finished, this, [self, reply, gen, trimmed, callback = std::move(callback)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = reply->readAll();
        const QString errStr = (reply->error() == QNetworkReply::NoError) ? QString{} : reply->errorString();
        reply->deleteLater();
        if (!self || self->suggestGen_ != gen) return;
        if (self->suggestReply_ == reply) self->suggestReply_.clear();

        SearchSuggestResult res;
        res.query = trimmed;
        if (httpStatus < 200 || httpStatus >= 300 || payload.isEmpty()) {
            if (callback) callback(res, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(payload).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        QSet<QString> seenKw;
        auto addKw = [&](const QString& kw) {
            const QString t = kw.trimmed();
            if (t.isEmpty()) return;
            const QString low = t.toLower();
            if (seenKw.contains(low)) return;
            seenKw.insert(low);
            res.keywords.push_back(t);
        };

        const auto songItems = data.value(QStringLiteral("song")).toObject()
                                   .value(QStringLiteral("itemlist")).toArray();
        for (const auto& v : songItems) {
            const auto o = v.toObject();
            const QString mid = o.value(QStringLiteral("mid")).toString();
            const QString name = o.value(QStringLiteral("name")).toString();
            if (mid.isEmpty() || name.isEmpty()) continue;
            const int64_t rawId = o.value(QStringLiteral("id")).toString().toLongLong();
            SongItem s;
            s.id = makeQqId(rawId, mid.toStdString());
            if (rawId > 0 && rawId < QQ_ID_FLAG) s.qqSongId = rawId;
            s.name = name.toStdString();
            s.source = "qqmusic";
            s.sourceId = mid.toStdString();
            s.mediaId = mid.toStdString();
            const QString singer = o.value(QStringLiteral("singer")).toString();
            if (!singer.isEmpty()) {
                s.artists.push_back(ArtistItem{std::nullopt, singer.toStdString(), std::nullopt});
            }
            addKw(name);
            res.songs.push_back(std::move(s));
        }

        const auto singerItems = data.value(QStringLiteral("singer")).toObject()
                                     .value(QStringLiteral("itemlist")).toArray();
        for (const auto& v : singerItems) {
            const auto o = v.toObject();
            const QString mid = o.value(QStringLiteral("mid")).toString();
            const QString name = o.value(QStringLiteral("name")).toString();
            if (mid.isEmpty() || name.isEmpty()) continue;
            ArtistDetail ar;
            ar.source = MusicSource::QqMusic;
            ar.mid = mid.toStdString();
            ar.id = makeQqId(o.value(QStringLiteral("id")).toString().toLongLong(), *ar.mid);
            ar.name = name.toStdString();
            const QString pic = o.value(QStringLiteral("pic")).toString();
            if (!pic.isEmpty()) ar.picUrl = normalizeHttps(pic).toStdString();
            addKw(name);
            res.artists.push_back(std::move(ar));
        }

        const auto albumItems = data.value(QStringLiteral("album")).toObject()
                                    .value(QStringLiteral("itemlist")).toArray();
        for (const auto& v : albumItems) {
            const auto o = v.toObject();
            const QString mid = o.value(QStringLiteral("mid")).toString();
            const QString name = o.value(QStringLiteral("name")).toString();
            if (mid.isEmpty() || name.isEmpty()) continue;
            AlbumDetail al;
            al.source = MusicSource::QqMusic;
            al.mid = mid.toStdString();
            al.id = makeQqId(o.value(QStringLiteral("id")).toString().toLongLong(), *al.mid);
            al.name = name.toStdString();
            const QString pic = o.value(QStringLiteral("pic")).toString();
            if (!pic.isEmpty()) al.picUrl = normalizeHttps(pic).toStdString();
            const QString singer = o.value(QStringLiteral("singer")).toString();
            if (!singer.isEmpty()) al.artist = ArtistItem{std::nullopt, singer.toStdString(), std::nullopt};
            addKw(name);
            res.albums.push_back(std::move(al));
        }

        if (callback) callback(res, {});
    });
}

void QqClient::resolvePlayUrl(const SongItem& song, const QString& requestedLevel, UrlCallback callback) {
    if (!song.sourceId || song.sourceId->empty()) {
        SongUrlResult fail;
        fail.requestedLevel = requestedLevel.toStdString();
        fail.failure = ResolveFailureKind::Unresolvable;
        fail.errorMessage = resolveFailureLabel(fail.failure).toStdString();
        if (callback) callback(fail);
        return;
    }

    const QString songMid = QString::fromStdString(*song.sourceId);
    const QString mediaMid = (song.mediaId && !song.mediaId->empty())
                                 ? QString::fromStdString(*song.mediaId)
                                 : songMid;

    const auto attempts = vkeyAttemptsFor(requestedLevel.toStdString());
    QJsonArray filenames;
    QJsonArray songmids;
    QJsonArray songtypes;
    for (FileType ft : attempts) {
        filenames.push_back(filePrefix(ft) + mediaMid + QLatin1Char('.') + fileExt(ft));
        songmids.push_back(songMid);
        songtypes.push_back(0);
    }

    const auto parsed = parseCookieHeader(cookie_);
    const bool loggedIn = parsed.isLoggedIn();
    QJsonObject param;
    param.insert(QStringLiteral("uin"), parsed.uin > 0 ? QString::number(parsed.uin) : QStringLiteral("0"));
    param.insert(QStringLiteral("filename"), filenames);
    param.insert(QStringLiteral("guid"), guid());
    param.insert(QStringLiteral("songmid"), songmids);
    param.insert(QStringLiteral("songtype"), songtypes);
    param.insert(QStringLiteral("ctx"), 1);
    param.insert(QStringLiteral("loginflag"), 1);

    QJsonObject reqObj;
    reqObj.insert(QStringLiteral("module"), QStringLiteral("music.vkey.GetVkey"));
    reqObj.insert(QStringLiteral("method"), QStringLiteral("UrlGetVkey"));
    reqObj.insert(QStringLiteral("param"), param);

    QPointer<QqClient> self(this);
    postMusicu(reqObj, /*appIdentity=*/true, /*sendCookie=*/true, std::nullopt,
               [self, song, requestedLevel, loggedIn, callback = std::move(callback)](
                   int httpStatus, const QJsonObject& respObj, const QString& errStr) {
                   if (!self) return;
                   if (httpStatus == 401 || httpStatus == 403) {
                       SongUrlResult fail;
                       fail.requestedLevel = requestedLevel.toStdString();
                       fail.failure = ResolveFailureKind::AuthExpired;
                       fail.errorMessage = resolveFailureLabel(fail.failure).toStdString();
                       if (callback) callback(fail);
                       return;
                   }
                   if (httpStatus < 200 || httpStatus >= 300 || respObj.isEmpty()) {
                       SongUrlResult fail;
                       fail.requestedLevel = requestedLevel.toStdString();
                       fail.failure = ResolveFailureKind::Network;
                       fail.errorMessage = errStr.isEmpty()
                                               ? resolveFailureLabel(fail.failure).toStdString()
                                               : errStr.toStdString();
                       if (callback) callback(fail);
                       return;
                   }

                   const auto sipArr = respObj.value(QStringLiteral("data")).toObject()
                                           .value(QStringLiteral("sip")).toArray();
                   for (const auto& sv : sipArr) {
                       const QString s = sv.toString().trimmed();
                       if (!s.isEmpty()) {
                           self->lastSip_ = normalizeHttps(s);
                           break;
                       }
                   }

                   SongUrlResult result = parseVkeyResponse(respObj, song, requestedLevel, loggedIn);
                   if (callback) callback(result);
               });
}

void QqClient::fetchLyrics(const SongItem& song, LyricCallback callback) {
    fetchLyricsRaw(song, [callback = std::move(callback)](const RawLyricsResult& res) {
        if (callback) callback(res.bundle, res.authoritative, res.error);
    });
}

void QqClient::fetchLyricsRaw(const SongItem& song, RawLyricCallback callback) {
    if (!song.sourceId || song.sourceId->empty()) {
        RawLyricsResult fail;
        fail.error = QStringLiteral("missing songmid");
        if (callback) callback(fail);
        return;
    }

    const QString songMid = QString::fromStdString(*song.sourceId);
    // Only send real qqSongId — never send FNV-1a hashed synthetic ID!
    const int64_t rawId = (song.qqSongId && *song.qqSongId > 0) ? *song.qqSongId : 0;

    QJsonObject param;
    param.insert(QStringLiteral("crypt"), 1);
    param.insert(QStringLiteral("lrc_t"), 0);
    param.insert(QStringLiteral("qrc"), 1);
    param.insert(QStringLiteral("qrc_t"), 0);
    param.insert(QStringLiteral("roma"), 1);
    param.insert(QStringLiteral("roma_t"), 0);
    param.insert(QStringLiteral("trans"), 1);
    param.insert(QStringLiteral("trans_t"), 0);
    param.insert(QStringLiteral("needSingingAnnotations"), false);
    param.insert(QStringLiteral("type"), 1);
    param.insert(QStringLiteral("songMid"), songMid);
    if (rawId > 0) {
        param.insert(QStringLiteral("songId"), static_cast<qint64>(rawId));
    }

    QJsonObject reqObj;
    reqObj.insert(QStringLiteral("module"), QStringLiteral("music.musichallSong.PlayLyricInfo"));
    reqObj.insert(QStringLiteral("method"), QStringLiteral("GetPlayLyricInfo"));
    reqObj.insert(QStringLiteral("param"), param);

    postMusicu(reqObj, true, true, std::nullopt,
               [callback = std::move(callback)](int httpStatus, const QJsonObject& respObj, const QString& errStr) {
                   RawLyricsResult out;
                   if (httpStatus < 200 || httpStatus >= 300 || respObj.isEmpty()) {
                       out.error = errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr;
                       if (callback) callback(out);
                       return;
                   }
                   if (respObj.value(QStringLiteral("code")).toInt(-1) != 0) {
                       out.error = QStringLiteral("code %1").arg(respObj.value(QStringLiteral("code")).toInt(-1));
                       if (callback) callback(out);
                       return;
                   }

                   const QJsonObject data = respObj.value(QStringLiteral("data")).toObject();
                   const bool crypt = data.value(QStringLiteral("crypt")).toInt(1) == 1;
                   out.rawLyric = decodeLyricField(data.value(QStringLiteral("lyric")).toString(), crypt);
                   out.rawRoma = decodeLyricField(data.value(QStringLiteral("roma")).toString(), crypt);
                   out.rawTrans = decodeLyricField(data.value(QStringLiteral("trans")).toString(), crypt);
                   out.authoritative = true;

                   auto qrc = QrcParser::parse(out.rawLyric);
                   if (!qrc.empty()) {
                       out.isQrc = true;
                       out.bundle.lines = std::move(qrc);
                       out.bundle.kind = LyricSourceKind::Qrc;
                   } else {
                       out.bundle.lines = LrcParser::parse(out.rawLyric);
                       out.bundle.kind = LyricSourceKind::Lrc;
                   }

                   const auto filteredTrans = QqLyricAlignment::filterQqTransLines(LrcParser::parse(out.rawTrans));
                   out.bundle.translations = QqLyricAlignment::alignToMain(out.bundle.lines, filteredTrans, 1500);
                   const auto romaLines = parseQrcOrLrcLines(out.rawRoma);
                   out.bundle.romans = QqLyricAlignment::alignToMain(out.bundle.lines, romaLines, 1500);
                   if (callback) callback(out);
               });
}

void QqClient::fetchUserPlaylists(PlaylistsCallback callback) {
    const auto parsed = parseCookieHeader(cookie_);
    if (!parsed.isLoggedIn()) {
        if (callback) callback({}, QStringLiteral("未登录 QQ 音乐"));
        return;
    }

    const QString ownerStr = QString::number(parsed.uin);
    QJsonObject reqObj;
    reqObj.insert(QStringLiteral("module"), QStringLiteral("music.musicasset.PlaylistBaseRead"));
    reqObj.insert(QStringLiteral("method"), QStringLiteral("GetPlaylistByUin"));
    QJsonObject param;
    param.insert(QStringLiteral("uin"), ownerStr);
    reqObj.insert(QStringLiteral("param"), param);

    QPointer<QqClient> self(this);
    postMusicu(reqObj, true, true, std::nullopt,
               [self, ownerStr, callback = std::move(callback)](int httpStatus,
                                                                const QJsonObject& respObj,
                                                                const QString& errStr) mutable {
                   if (!self) return;
                   if (httpStatus < 200 || httpStatus >= 300 || respObj.value(QStringLiteral("code")).toInt(-1) != 0) {
                       if (callback) callback({}, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                       return;
                   }

                   std::vector<Playlist> playlists;
                   const auto arr = respObj.value(QStringLiteral("data")).toObject()
                                        .value(QStringLiteral("v_playlist")).toArray();
                   for (const auto& v : arr) {
                       if (auto pl = parsePlaylistJson(v.toObject(), ownerStr, /*owned=*/true)) {
                           playlists.push_back(std::move(*pl));
                       }
                   }

                   if (self->encryptUin_.isEmpty()) {
                       if (callback) callback(playlists, {});
                       return;
                   }

                   QJsonObject favReq;
                   favReq.insert(QStringLiteral("module"), QStringLiteral("music.musicasset.PlaylistFavRead"));
                   favReq.insert(QStringLiteral("method"), QStringLiteral("CgiGetPlaylistFavInfo"));
                   QJsonObject favParam;
                   favParam.insert(QStringLiteral("uin"), self->encryptUin_);
                   favParam.insert(QStringLiteral("offset"), 0);
                   favParam.insert(QStringLiteral("size"), 100);
                   favReq.insert(QStringLiteral("param"), favParam);

                   self->postMusicu(favReq, true, true, std::nullopt,
                                    [playlists = std::move(playlists), ownerStr,
                                     callback = std::move(callback)](int favHttp,
                                                                     const QJsonObject& favResp,
                                                                     const QString&) mutable {
                                        if (favHttp >= 200 && favHttp < 300 &&
                                            favResp.value(QStringLiteral("code")).toInt(-1) == 0) {
                                            const auto farr = favResp.value(QStringLiteral("data")).toObject()
                                                                  .value(QStringLiteral("v_list")).toArray();
                                            for (const auto& v : farr) {
                                                if (auto pl = parsePlaylistJson(v.toObject(), ownerStr, /*owned=*/false)) {
                                                    playlists.push_back(std::move(*pl));
                                                }
                                            }
                                        }
                                        if (callback) callback(playlists, {});
                                    });
               });
}

void QqClient::fetchPlaylistDetail(int64_t tid, int64_t dirId, PlaylistDetailCallback callback) {
    fetchPlaylistDetailPage(tid, dirId, 0, std::nullopt, {}, std::move(callback));
}

void QqClient::fetchPlaylistDetailPage(int64_t tid,
                                       int64_t dirId,
                                       int offset,
                                       std::optional<Playlist> meta,
                                       std::vector<SongItem> accumulated,
                                       PlaylistDetailCallback callback) {
    QJsonObject param;
    param.insert(QStringLiteral("disstid"), static_cast<qint64>(tid));
    param.insert(QStringLiteral("dirid"), static_cast<qint64>(dirId));
    param.insert(QStringLiteral("tag"), true);
    param.insert(QStringLiteral("song_begin"), offset);
    param.insert(QStringLiteral("song_num"), kPlaylistPageSize);
    param.insert(QStringLiteral("userinfo"), true);
    param.insert(QStringLiteral("orderlist"), true);
    param.insert(QStringLiteral("onlysonglist"), offset > 0);

    QJsonObject reqObj;
    reqObj.insert(QStringLiteral("module"), QStringLiteral("music.srfDissInfo.DissInfo"));
    reqObj.insert(QStringLiteral("method"), QStringLiteral("CgiGetDiss"));
    reqObj.insert(QStringLiteral("param"), param);

    QPointer<QqClient> self(this);
    postMusicu(reqObj, true, true, std::nullopt,
               [self, tid, dirId, offset,
                meta = std::move(meta),
                accumulated = std::move(accumulated),
                callback = std::move(callback)](int httpStatus,
                                                const QJsonObject& respObj,
                                                const QString& errStr) mutable {
                   if (!self) return;
                   if (httpStatus < 200 || httpStatus >= 300 || respObj.value(QStringLiteral("code")).toInt(-1) != 0) {
                       if (callback) callback(meta, accumulated, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                       return;
                   }

                   const QJsonObject data = respObj.value(QStringLiteral("data")).toObject();
                   const QJsonObject dirinfo = data.value(QStringLiteral("dirinfo")).toObject();
                   const QString euin = dirinfo.value(QStringLiteral("encrypt_uin")).toString();
                   if (!euin.isEmpty()) self->encryptUin_ = euin;

                   if (!meta) {
                       const QString ownerStr = self->uin() > 0 ? QString::number(self->uin()) : QStringLiteral("anonymous");
                       meta = parsePlaylistJson(dirinfo, ownerStr, /*owned=*/false);
                   }

                   const auto arr = data.value(QStringLiteral("songlist")).toArray();
                   for (const auto& v : arr) {
                       if (auto s = parseSongJson(v.toObject())) accumulated.push_back(std::move(*s));
                   }

                   const QJsonValue hmVal = data.value(QStringLiteral("hasmore"));
                   const bool hasMoreFlag = hmVal.isBool() ? hmVal.toBool() : (hmVal.toInt(0) != 0);
                   int totalSongNum = data.value(QStringLiteral("total_song_num")).toInt(0);
                   if (totalSongNum <= 0) {
                       totalSongNum = dirinfo.value(QStringLiteral("songnum")).toInt(
                           meta ? meta->trackCount : 0);
                   }
                   const bool hasMore = hasMoreFlag ||
                                        (totalSongNum > 0 && (offset + static_cast<int>(arr.size())) < totalSongNum);

                   if (hasMore && !arr.isEmpty() && static_cast<int>(accumulated.size()) < kPlaylistMaxTracks) {
                       self->fetchPlaylistDetailPage(tid, dirId, offset + static_cast<int>(arr.size()),
                                                     std::move(meta), std::move(accumulated), std::move(callback));
                       return;
                   }
                   if (callback) callback(meta, accumulated, {});
               });
}

void QqClient::fetchAlbumDetail(const QString& albumMid, AlbumDetailCallback callback) {
    if (albumMid.trimmed().isEmpty()) {
        if (callback) callback(std::nullopt, QStringLiteral("invalid albumMid"));
        return;
    }

    QJsonObject param;
    param.insert(QStringLiteral("albumMid"), albumMid.trimmed());
    param.insert(QStringLiteral("begin"), 0);
    param.insert(QStringLiteral("num"), 200);

    QJsonObject reqObj;
    reqObj.insert(QStringLiteral("module"), QStringLiteral("music.musichallAlbum.AlbumSongList"));
    reqObj.insert(QStringLiteral("method"), QStringLiteral("GetAlbumSongList"));
    reqObj.insert(QStringLiteral("param"), param);

    postMusicu(reqObj, true, true, std::nullopt,
               [albumMid, callback = std::move(callback)](int httpStatus,
                                                          const QJsonObject& respObj,
                                                          const QString& errStr) {
                   if (httpStatus < 200 || httpStatus >= 300 || respObj.value(QStringLiteral("code")).toInt(-1) != 0) {
                       if (callback) callback(std::nullopt, errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr);
                       return;
                   }
                   const QJsonObject data = respObj.value(QStringLiteral("data")).toObject();
                   const auto arr = data.value(QStringLiteral("songList")).toArray();

                   AlbumDetail detail;
                   detail.source = MusicSource::QqMusic;
                   detail.mid = albumMid.toStdString();
                   detail.id = makeQqId(0, detail.mid->c_str());

                   for (const auto& v : arr) {
                       const QJsonObject info = v.toObject().value(QStringLiteral("songInfo")).toObject();
                       if (auto s = parseSongJson(info)) {
                           if (detail.name.empty() && s->album && s->album->name) {
                               detail.name = *s->album->name;
                           }
                           if (!detail.picUrl && s->album && s->album->picUrl) {
                               detail.picUrl = *s->album->picUrl;
                           }
                           if (!detail.artist && !s->artists.empty()) {
                               detail.artist = s->artists.front();
                           }
                           detail.songs.push_back(std::move(*s));
                       }
                   }
                   const int total = data.value(QStringLiteral("totalNum")).toInt(0);
                   detail.size = total > 0 ? total : static_cast<int>(detail.songs.size());
                   if (callback) callback(detail, {});
               });
}

void QqClient::fetchArtistDetail(const QString& singerMid, ArtistDetailCallback callback) {
    if (singerMid.trimmed().isEmpty()) {
        if (callback) callback(std::nullopt, QStringLiteral("invalid singerMid"));
        return;
    }

    struct ArtistJoinState {
        int remaining = 2;
        ArtistDetail detail;
        QString error;
        ArtistDetailCallback callback;

        void tick() {
            if (--remaining != 0) return;
            if (detail.name.empty() && detail.hotSongs.empty() && detail.albums.empty()) {
                if (callback) callback(std::nullopt, error.isEmpty() ? QStringLiteral("artist not found") : error);
                return;
            }
            if (callback) callback(detail, {});
        }
    };

    auto state = std::make_shared<ArtistJoinState>();
    state->detail.source = MusicSource::QqMusic;
    state->detail.mid = singerMid.trimmed().toStdString();
    state->detail.id = makeQqId(0, *state->detail.mid);
    state->detail.picUrl = QStringLiteral("https://y.qq.com/music/photo_new/T001R500x500M000%1.jpg")
                               .arg(singerMid.trimmed()).toStdString();
    state->callback = std::move(callback);

    QJsonObject reqObj;
    reqObj.insert(QStringLiteral("module"), QStringLiteral("music.web_singer_info_svr"));
    reqObj.insert(QStringLiteral("method"), QStringLiteral("get_singer_detail_info"));
    QJsonObject param;
    param.insert(QStringLiteral("singermid"), singerMid.trimmed());
    reqObj.insert(QStringLiteral("param"), param);

    postMusicu(reqObj, true, true, std::nullopt,
               [state](int httpStatus, const QJsonObject& respObj, const QString& errStr) {
                   if (httpStatus >= 200 && httpStatus < 300 && respObj.value(QStringLiteral("code")).toInt(-1) == 0) {
                       const QJsonObject data = respObj.value(QStringLiteral("data")).toObject();
                       const QJsonObject info = data.value(QStringLiteral("singer_info")).toObject();
                       const QString name = info.value(QStringLiteral("name")).toString();
                       if (!name.isEmpty()) state->detail.name = name.toStdString();
                       const auto arr = data.value(QStringLiteral("songlist")).toArray();
                       for (const auto& v : arr) {
                           if (auto s = parseSongJson(v.toObject())) {
                               state->detail.hotSongs.push_back(std::move(*s));
                           }
                       }
                   } else if (state->error.isEmpty()) {
                       state->error = errStr;
                   }
                   state->tick();
               });

    const QUrl albUrl(QString::fromLatin1(kLegacyHost) +
                      QStringLiteral("/v8/fcg-bin/fcg_v8_singer_album.fcg?singermid=%1&num=100&begin=0&order=1&format=json&platform=yqq")
                          .arg(QString::fromLatin1(CryptoUtils::urlEncodeComponent(singerMid.trimmed().toUtf8()))));
    legacyGet(albUrl, [state](int httpStatus, const QJsonObject& json, const QString& errStr) {
        if (httpStatus >= 200 && httpStatus < 300) {
            const auto arr = json.value(QStringLiteral("data")).toObject().value(QStringLiteral("list")).toArray();
            for (const auto& v : arr) {
                const auto o = v.toObject();
                const QString mid = o.value(QStringLiteral("albumMID")).toString();
                if (mid.isEmpty()) continue;
                AlbumDetail al;
                al.source = MusicSource::QqMusic;
                al.mid = mid.toStdString();
                al.id = makeQqId(o.value(QStringLiteral("albumID")).toString().toLongLong(), *al.mid);
                al.name = o.value(QStringLiteral("albumName")).toString().toStdString();
                al.picUrl = QString::fromLatin1(kCoverTemplate).arg(mid).toStdString();
                const int cnt = o.value(QStringLiteral("latest_song")).toObject().value(QStringLiteral("song_count")).toInt(0);
                if (cnt > 0) al.size = cnt;
                const QString comp = o.value(QStringLiteral("company")).toString();
                if (!comp.isEmpty()) al.company = comp.toStdString();
                state->detail.albums.push_back(std::move(al));
            }
        } else if (state->error.isEmpty()) {
            state->error = errStr;
        }
        state->tick();
    });
}

void QqClient::fetchAccountProfile(AccountCallback callback) {
    struct ProfileJoinState {
        int remaining = 2;
        AccountProfile profile;
        bool userInfoAuthFailed = false;
        AccountCallback callback;

        void tick() {
            if (--remaining != 0) return;
            if (userInfoAuthFailed) {
                profile.loggedIn = false;
                profile.sessionExpired = true;
            }
            if (callback) callback(profile);
        }
    };

    auto state = std::make_shared<ProfileJoinState>();
    state->profile.source = MusicSource::QqMusic;
    const auto parsed = parseCookieHeader(cookie_);
    if (parsed.uin > 0) state->profile.userId = QString::number(parsed.uin);
    state->callback = std::move(callback);

    QPointer<QqClient> self(this);

    QJsonObject userReq;
    userReq.insert(QStringLiteral("module"), QStringLiteral("music.UserInfo.userInfoServer"));
    userReq.insert(QStringLiteral("method"), QStringLiteral("GetLoginUserInfo"));
    userReq.insert(QStringLiteral("param"), QJsonObject{});

    postMusicu(userReq, true, true, std::nullopt,
               [self, state, hasCreds = parsed.isLoggedIn()](int httpStatus,
                                                             const QJsonObject& respObj,
                                                             const QString&) {
                   if (httpStatus == 401 || httpStatus == 403 ||
                       respObj.value(QStringLiteral("code")).toInt(-1) == 1000 ||
                       respObj.value(QStringLiteral("code")).toInt(-1) == 80030) {
                       state->userInfoAuthFailed = hasCreds;
                   } else if (httpStatus >= 200 && httpStatus < 300 &&
                              respObj.value(QStringLiteral("code")).toInt(-1) == 0) {
                       const QJsonObject data = respObj.value(QStringLiteral("data")).toObject();
                       const QJsonObject info = data.value(QStringLiteral("info")).toObject();
                       state->profile.loggedIn = true;
                       state->profile.nickname = info.value(QStringLiteral("nick")).toString();
                       state->profile.avatarUrl = normalizeHttps(info.value(QStringLiteral("logo")).toString());
                       if (self) {
                           QString euin = info.value(QStringLiteral("encrypt_uin")).toString();
                           if (euin.isEmpty()) euin = info.value(QStringLiteral("euin")).toString();
                           if (euin.isEmpty()) euin = data.value(QStringLiteral("encrypt_uin")).toString();
                           if (euin.isEmpty()) euin = data.value(QStringLiteral("euin")).toString();
                           if (!euin.isEmpty()) self->encryptUin_ = euin;
                       }
                   }
                   state->tick();
               });

    QJsonObject vipReq;
    vipReq.insert(QStringLiteral("module"), QStringLiteral("VipLogin.VipLoginInter"));
    vipReq.insert(QStringLiteral("method"), QStringLiteral("vip_login_base"));
    vipReq.insert(QStringLiteral("param"), QJsonObject{});

    postMusicu(vipReq, true, true, std::nullopt,
               [self, state](int httpStatus, const QJsonObject& respObj, const QString&) {
                   if (httpStatus >= 200 && httpStatus < 300 &&
                       respObj.value(QStringLiteral("code")).toInt(-1) == 0) {
                       const QJsonObject data = respObj.value(QStringLiteral("data")).toObject();
                       const QJsonObject identity = data.value(QStringLiteral("identity")).toObject();
                       const int vip = identity.value(QStringLiteral("vip")).toInt(0);
                       const int svip = identity.value(QStringLiteral("svip")).toInt(0);
                       if (svip > 0) {
                           state->profile.isVip = true;
                           state->profile.vipLabel = QStringLiteral("超级会员 SVIP");
                       } else if (vip > 0) {
                           state->profile.isVip = true;
                           state->profile.vipLabel = QStringLiteral("绿钻 VIP");
                       }
                       const int64_t expSec = parseOverdateSeconds(identity.value(QStringLiteral("overdate")).toString());
                       if (expSec > 0) state->profile.vipExpireMs = expSec * 1000LL;
                       if (self && self->encryptUin_.isEmpty()) {
                           QString euin = identity.value(QStringLiteral("encrypt_uin")).toString();
                           if (euin.isEmpty()) euin = data.value(QStringLiteral("encrypt_uin")).toString();
                           if (!euin.isEmpty()) self->encryptUin_ = euin;
                       }
                   }
                   state->tick();
               });
}

// ---------------------------------------------------------------------------
// Web QR Login (ptqrshow / ptqrlogin)
// ---------------------------------------------------------------------------

void QqClient::startWebQrLogin(QrSessionCallback callback) {
    const double t = QRandomGenerator::global()->generateDouble();
    const QString u1Enc = QString::fromLatin1(CryptoUtils::urlEncodeComponent(kPtU1));
    const QUrl url(QStringLiteral("https://ssl.ptlogin2.qq.com/ptqrshow?appid=%1&e=2&l=M&s=6&d=72&v=4&t=%2&daid=%3&pt_3rd_aid=%4&u1=%5")
                       .arg(QString::fromLatin1(kPtAppId))
                       .arg(QString::number(t, 'g', 16))
                       .arg(QString::fromLatin1(kPtDaid))
                       .arg(QString::fromLatin1(kPt3rdAid))
                       .arg(u1Enc));

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(kUaWeb));
    req.setRawHeader("Referer", "https://xui.ptlogin2.qq.com/");
    req.setTransferTimeout(10000);

    QPointer<QqClient> self(this);
    QNetworkReply* reply = nam_->get(req);
    connect(reply, &QNetworkReply::finished, this, [self, reply, callback = std::move(callback)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray png = reply->readAll();
        const QString qrsig = extractQrsigFromSetCookies(reply);
        const QString errStr = (reply->error() == QNetworkReply::NoError) ? QString{} : reply->errorString();
        reply->deleteLater();
        if (!self) return;

        QrSession session;
        session.source = MusicSource::QqMusic;
        if (httpStatus < 200 || httpStatus >= 300 || png.isEmpty() || qrsig.isEmpty()) {
            session.state = QrLoginState::Failed;
            session.message = errStr.isEmpty() ? QStringLiteral("获取 QQ 扫码二维码失败") : errStr;
            if (callback) callback(session);
            return;
        }
        session.key = qrsig;
        session.pngBase64 = QString::fromLatin1(png.toBase64());
        session.qrUrl = QStringLiteral("data:image/png;base64,") + session.pngBase64;
        session.state = QrLoginState::Waiting;
        session.message = QStringLiteral("请使用手机 QQ 扫码登录");
        if (callback) callback(session);
    });
}

void QqClient::pollWebQrLogin(const QString& qrsig, QrPollCallback callback) {
    if (qrsig.isEmpty()) {
        QrSession s;
        s.source = MusicSource::QqMusic;
        s.state = QrLoginState::Failed;
        s.message = QStringLiteral("qrsig 为空");
        if (callback) callback(s, {});
        return;
    }

    const int64_t token = ptqrHash33(qrsig);
    const int64_t ts = QDateTime::currentMSecsSinceEpoch();
    const QString u1Enc = QString::fromLatin1(CryptoUtils::urlEncodeComponent(kPtU1));
    const QUrl url(QStringLiteral("https://ssl.ptlogin2.qq.com/ptqrlogin?u1=%1&ptqrtoken=%2&ptredirect=0&h=1&t=1&g=1&from_ui=1&ptlang=2052&action=0-0-%3&js_ver=20102616&js_type=1&pt_uistyle=40&aid=%4&daid=%5&pt_3rd_aid=%6&")
                       .arg(u1Enc)
                       .arg(token)
                       .arg(ts)
                       .arg(QString::fromLatin1(kPtAppId))
                       .arg(QString::fromLatin1(kPtDaid))
                       .arg(QString::fromLatin1(kPt3rdAid)));

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(kUaWeb));
    req.setRawHeader("Referer", "https://xui.ptlogin2.qq.com/");
    req.setRawHeader("Cookie", QByteArray("qrsig=") + qrsig.toUtf8());
    req.setTransferTimeout(10000);

    QPointer<QqClient> self(this);
    QNetworkReply* reply = nam_->get(req);
    connect(reply, &QNetworkReply::finished, this, [self, reply, qrsig, callback = std::move(callback)]() {
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString body = QString::fromUtf8(reply->readAll());
        const QString errStr = (reply->error() == QNetworkReply::NoError) ? QString{} : reply->errorString();
        reply->deleteLater();
        if (!self) return;

        QrSession session;
        session.source = MusicSource::QqMusic;
        session.key = qrsig;
        if (httpStatus < 200 || httpStatus >= 300) {
            session.state = QrLoginState::Failed;
            session.message = errStr.isEmpty() ? QStringLiteral("HTTP %1").arg(httpStatus) : errStr;
            if (callback) callback(session, {});
            return;
        }
        const auto cb = parsePtuiCb(body);
        if (!cb) {
            session.state = QrLoginState::Failed;
            session.message = QStringLiteral("无法解析扫码状态");
            if (callback) callback(session, {});
            return;
        }
        session.state = cb->state;
        session.message = cb->message;
        if (callback) callback(session, cb->url);
    });
}

// ---------------------------------------------------------------------------
// App QR Login (CreateQRCode + MQTT-5-over-WSS + Login tmeLoginType=6)
// ---------------------------------------------------------------------------

void QqClient::startAppQrLogin(QrSessionCallback callback) {
    QJsonObject param;
    param.insert(QStringLiteral("tmeAppID"), QStringLiteral("qqmusic"));
    param.insert(QStringLiteral("ct"), 11);
    param.insert(QStringLiteral("cv"), 14090008);

    QJsonObject reqObj;
    reqObj.insert(QStringLiteral("module"), QStringLiteral("music.login.LoginServer"));
    reqObj.insert(QStringLiteral("method"), QStringLiteral("CreateQRCode"));
    reqObj.insert(QStringLiteral("param"), param);

    postMusicu(reqObj, /*appIdentity=*/true, /*sendCookie=*/false, std::nullopt,
               [callback = std::move(callback)](int httpStatus, const QJsonObject& respObj, const QString& errStr) {
                   QrSession session;
                   session.source = MusicSource::QqMusic;
                   const QJsonObject data = respObj.value(QStringLiteral("data")).toObject();
                   const QString qrId = data.value(QStringLiteral("qrcodeID")).toString();
                   QString img = data.value(QStringLiteral("qrcode")).toString();
                   if (img.isEmpty()) img = data.value(QStringLiteral("img")).toString();
                   if (httpStatus < 200 || httpStatus >= 300 ||
                       respObj.value(QStringLiteral("code")).toInt(-1) != 0 || qrId.isEmpty()) {
                       session.state = QrLoginState::Failed;
                       session.message = errStr.isEmpty() ? QStringLiteral("申请 QQ 音乐 App 二维码失败") : errStr;
                       if (callback) callback(session);
                       return;
                   }
                   session.key = qrId;
                   if (img.startsWith(QLatin1String("data:image/"))) {
                       session.qrUrl = img;
                       const qsizetype comma = img.indexOf(QLatin1Char(','));
                       if (comma >= 0) session.pngBase64 = img.mid(comma + 1);
                   } else if (!img.isEmpty()) {
                       session.pngBase64 = img;
                       session.qrUrl = QStringLiteral("data:image/png;base64,") + img;
                   }
                   session.state = QrLoginState::Waiting;
                   session.message = QStringLiteral("请使用 QQ 音乐 App 扫码登录");
                   if (callback) callback(session);
               });
}

void QqClient::listenAppQrMqtt(const QString& qrCodeId, AppQrEventCallback callback) {
    cancelAppQrMqtt();
    if (qrCodeId.isEmpty()) {
        QrSession s;
        s.source = MusicSource::QqMusic;
        s.state = QrLoginState::Failed;
        s.message = QStringLiteral("qrcodeID 为空");
        if (callback) callback(s, {});
        return;
    }

    mqttQrCodeId_ = qrCodeId;
    mqttClientId_ = QStringLiteral("arris_") + QString::fromLatin1(CryptoUtils::randomHex(6));
    mqttCurrentPath_ = QString::fromLatin1(kMqttDefaultPath);
    mqttRedirects_ = 0;
    mqttSubscribed_ = false;
    mqttDone_ = false;
    mqttCallback_ = std::move(callback);

    connectMqttWs(QString::fromLatin1(kMqttHost) + mqttCurrentPath_, qrCodeId, mqttClientId_, 0);
}

void QqClient::cancelAppQrMqtt() {
    mqttDone_ = true;
    mqttCallback_ = nullptr;
    if (mqttPingTimer_) {
        mqttPingTimer_->stop();
        mqttPingTimer_->deleteLater();
        mqttPingTimer_ = nullptr;
    }
    if (mqttWs_) {
        QWebSocket* old = mqttWs_;
        mqttWs_ = nullptr;
        old->disconnect(this);
        old->abort();
        old->deleteLater();
    }
}

void QqClient::connectMqttWs(const QString& wsUrl,
                             const QString& qrCodeId,
                             const QString& clientId,
                             int redirects) {
    if (mqttPingTimer_) {
        mqttPingTimer_->stop();
        mqttPingTimer_->deleteLater();
        mqttPingTimer_ = nullptr;
    }
    if (mqttWs_) {
        QWebSocket* old = mqttWs_;
        mqttWs_ = nullptr;
        old->disconnect(this);
        old->abort();
        old->deleteLater();
    }
    mqttRedirects_ = redirects;
    mqttSubscribed_ = false;

    auto* ws = new QWebSocket(QString{}, QWebSocketProtocol::VersionLatest, this);
    if (directCnConnection_) {
        ws->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    }
    mqttWs_ = ws;

    auto* pingTimer = new QTimer(this);
    pingTimer->setInterval(kMqttPingIntervalMs);
    mqttPingTimer_ = pingTimer;

    QPointer<QqClient> self(this);
    connect(pingTimer, &QTimer::timeout, this, [self, ws]() {
        if (!self || self->mqttWs_ != ws || self->mqttDone_) return;
        ws->sendBinaryMessage(buildMqttPingReq());
    });

    connect(ws, &QWebSocket::connected, this, [self, ws, qrCodeId, clientId]() {
        if (!self || self->mqttWs_ != ws || self->mqttDone_) return;
        ws->sendBinaryMessage(buildMqttConnect(clientId, qrCodeId));
    });
    connect(ws, &QWebSocket::binaryMessageReceived, this, [self, ws](const QByteArray& msg) {
        if (!self || self->mqttWs_ != ws || self->mqttDone_) return;
        self->handleMqttBinary(msg);
    });
    connect(ws, &QWebSocket::errorOccurred, this, [self, ws](QAbstractSocket::SocketError) {
        if (!self || self->mqttWs_ != ws || self->mqttDone_) return;
        const QString errMsg = ws->errorString(); // Capture BEFORE cancelAppQrMqtt()/abort()!
        auto cb = std::move(self->mqttCallback_);
        self->cancelAppQrMqtt();
        if (cb) {
            QrSession s;
            s.source = MusicSource::QqMusic;
            s.state = QrLoginState::Failed;
            s.message = errMsg.isEmpty() ? QStringLiteral("MQTT 连接错误") : errMsg;
            cb(s, {});
        }
    });
    connect(ws, &QWebSocket::disconnected, this, [self, ws]() {
        if (!self || self->mqttWs_ != ws || self->mqttDone_) return;
        auto cb = std::move(self->mqttCallback_);
        self->cancelAppQrMqtt();
        if (cb) {
            QrSession s;
            s.source = MusicSource::QqMusic;
            s.state = QrLoginState::Failed;
            s.message = QStringLiteral("MQTT 连接已断开");
            cb(s, {});
        }
    });

    QNetworkRequest req{QUrl(wsUrl)};
    req.setRawHeader("Sec-WebSocket-Protocol", "mqtt");
    ws->open(req);
}

void QqClient::handleMqttBinary(const QByteArray& data) {
    qsizetype offset = 0;
    while (offset < data.size() && !mqttDone_) {
        if (offset + 2 > data.size()) return;
        const uint8_t fixed = static_cast<uint8_t>(data[offset++]);
        const uint8_t type = fixed >> 4;
        const uint8_t flags = fixed & 0x0F;

        uint32_t remLen = 0;
        if (!readVarIntBounded(data, offset, data.size(), remLen)) return;
        const qsizetype frameEnd = offset + static_cast<qsizetype>(remLen);
        if (frameEnd > data.size()) return;

        const QByteArray frameBody = data.mid(offset, static_cast<qsizetype>(remLen));
        offset = frameEnd;
        handleMqttPacket(type, flags, frameBody);
    }
}

void QqClient::handleMqttPacket(uint8_t type, uint8_t flags, const QByteArray& body) {
    if (mqttDone_) return;
    qsizetype pos = 0;
    const qsizetype limit = body.size();

    if (type == 0x02) { // CONNACK
        if (pos + 2 > limit) return;
        ++pos; // ack flags
        const uint8_t reason = static_cast<uint8_t>(body[pos++]);
        QString serverRef;
        QHash<QString, QString> userProps;
        decodeMqttProps(body, pos, limit, serverRef, userProps);

        if ((reason == 0x9C || reason == 0x9D) && !serverRef.isEmpty()) {
            if (mqttRedirects_ >= kMaxMqttRedirects) {
                auto cb = std::move(mqttCallback_);
                cancelAppQrMqtt();
                if (cb) {
                    QrSession s;
                    s.source = MusicSource::QqMusic;
                    s.state = QrLoginState::Failed;
                    s.message = QStringLiteral("MQTT 重定向次数过多");
                    cb(s, {});
                }
                return;
            }
            mqttCurrentPath_ = buildRedirectPath(mqttCurrentPath_, serverRef);
            connectMqttWs(QString::fromLatin1(kMqttHost) + mqttCurrentPath_,
                          mqttQrCodeId_, mqttClientId_, mqttRedirects_ + 1);
            return;
        }
        if (reason != 0) {
            auto cb = std::move(mqttCallback_);
            cancelAppQrMqtt();
            if (cb) {
                QrSession s;
                s.source = MusicSource::QqMusic;
                s.state = QrLoginState::Failed;
                s.message = QStringLiteral("MQTT CONNACK 被拒 (0x%1)").arg(reason, 2, 16, QLatin1Char('0'));
                cb(s, {});
            }
            return;
        }
        if (mqttPingTimer_) {
            mqttPingTimer_->start();
        }
        if (mqttWs_) {
            mqttWs_->sendBinaryMessage(buildMqttSubscribe(
                1, QStringLiteral("management.qrcode_login/") + mqttQrCodeId_));
        }
        return;
    }

    if (type == 0x09) { // SUBACK
        mqttSubscribed_ = true;
        return;
    }

    if (type == 0x0D) { // PINGRESP
        return;
    }

    if (type == 0x03) { // PUBLISH
        QByteArray topic;
        if (!readMqttUtf8Bounded(body, pos, limit, topic)) return;
        const int qos = (flags >> 1) & 0x03;
        if (qos > 0) {
            if (pos + 2 > limit) return;
            const uint16_t packetId =
                (static_cast<uint16_t>(static_cast<uint8_t>(body[pos])) << 8) |
                static_cast<uint16_t>(static_cast<uint8_t>(body[pos + 1]));
            pos += 2;
            if (qos == 1 && mqttWs_) {
                mqttWs_->sendBinaryMessage(buildMqttPuback(packetId));
            }
        }
        QString serverRef;
        QHash<QString, QString> userProps;
        if (!decodeMqttProps(body, pos, limit, serverRef, userProps)) return;
        const QByteArray payload = body.mid(pos);
        const QString evType = userProps.value(QStringLiteral("type"));

        QrSession s;
        s.source = MusicSource::QqMusic;
        s.key = mqttQrCodeId_;

        if (evType == QLatin1String("scanned")) {
            s.state = QrLoginState::Scanned;
            s.message = QStringLiteral("已扫码，请在手机上确认");
            if (mqttCallback_) mqttCallback_(s, {});
        } else if (evType == QLatin1String("canceled")) {
            auto cb = std::move(mqttCallback_);
            cancelAppQrMqtt();
            s.state = QrLoginState::Failed;
            s.message = QStringLiteral("已取消登录");
            if (cb) cb(s, {});
        } else if (evType == QLatin1String("timeout")) {
            auto cb = std::move(mqttCallback_);
            cancelAppQrMqtt();
            s.state = QrLoginState::Expired;
            s.message = QStringLiteral("二维码已过期");
            if (cb) cb(s, {});
        } else if (evType == QLatin1String("loginFailed")) {
            auto cb = std::move(mqttCallback_);
            cancelAppQrMqtt();
            s.state = QrLoginState::Failed;
            s.message = QStringLiteral("扫码登录失败");
            if (cb) cb(s, {});
        } else if (evType == QLatin1String("cookies")) {
            const QJsonObject cookies = QJsonDocument::fromJson(payload).object()
                                            .value(QStringLiteral("cookies")).toObject();
            const QString uinStr = cookies.value(QStringLiteral("qqmusic_uin")).toObject()
                                       .value(QStringLiteral("value")).toString();
            const QString token = cookies.value(QStringLiteral("qqmusic_key")).toObject()
                                      .value(QStringLiteral("value")).toString();
            if (uinStr.isEmpty() || token.isEmpty()) {
                auto cb = std::move(mqttCallback_);
                cancelAppQrMqtt();
                s.state = QrLoginState::Failed;
                s.message = QStringLiteral("推送凭证不完整");
                if (cb) cb(s, {});
                return;
            }
            const QString qrId = mqttQrCodeId_;
            exchangeScanLogin(qrId, uinStr, token);
        }
    }
}

void QqClient::exchangeScanLogin(const QString& qrCodeId, const QString& uinStr, const QString& token) {
    QJsonObject param;
    param.insert(QStringLiteral("musicid"), static_cast<qint64>(uinStr.toLongLong()));
    param.insert(QStringLiteral("qrCodeID"), qrCodeId);
    param.insert(QStringLiteral("token"), token);

    QJsonObject reqObj;
    reqObj.insert(QStringLiteral("module"), QStringLiteral("music.login.LoginServer"));
    reqObj.insert(QStringLiteral("method"), QStringLiteral("Login"));
    reqObj.insert(QStringLiteral("param"), param);

    QPointer<QqClient> self(this);
    postMusicu(reqObj, /*appIdentity=*/true, /*sendCookie=*/false, /*tmeLoginType=*/6,
               [self, qrCodeId, uinStr, token](int httpStatus, const QJsonObject& respObj, const QString& errStr) {
                   if (!self) return;
                   auto cb = std::move(self->mqttCallback_);
                   self->cancelAppQrMqtt();

                   QrSession s;
                   s.source = MusicSource::QqMusic;
                   s.key = qrCodeId;
                   const QJsonObject data = respObj.value(QStringLiteral("data")).toObject();
                   const QString musicKey = data.value(QStringLiteral("musickey")).toString();
                   const QString strMusicId = data.value(QStringLiteral("str_musicid")).toString();
                   QString euin = data.value(QStringLiteral("encrypt_uin")).toString();
                   if (euin.isEmpty()) euin = data.value(QStringLiteral("euin")).toString();
                   if (!euin.isEmpty()) self->encryptUin_ = euin;

                   const QString finalUin = strMusicId.isEmpty() ? uinStr : strMusicId;
                   const QString finalKey = musicKey.isEmpty() ? token : musicKey;

                   if (httpStatus >= 200 && httpStatus < 300 && !finalUin.isEmpty() && !finalKey.isEmpty()) {
                       QString built = QStringLiteral("uin=%1; qqmusic_uin=%1; qqmusic_key=%2; qm_keyst=%2")
                                           .arg(finalUin, finalKey);
                       if (!euin.isEmpty()) {
                           built += QStringLiteral("; euin=") + euin;
                       }
                       self->setCookie(mergeCookies(self->cookie_, built));
                       s.state = QrLoginState::Success;
                       s.message = QStringLiteral("登录成功");
                       if (cb) cb(s, self->cookie_);
                   } else {
                       s.state = QrLoginState::Failed;
                       s.message = errStr.isEmpty() ? QStringLiteral("换取登录凭证失败") : errStr;
                       if (cb) cb(s, {});
                   }
               });
}

} // namespace arris
