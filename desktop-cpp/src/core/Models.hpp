#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#ifdef Q_OS_IOS
#include "apple/MobilePaths.hpp"
#endif

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace arris {

// ---------------------------------------------------------------------------
// MusicSource & 64-bit synthetic ID partitioning
// Precedence: bit 62 (QQ) -> bit 61 (Bilibili) -> bit 59 (Local) -> NetEase
// ---------------------------------------------------------------------------
enum class MusicSource : uint8_t {
    Netease = 0,
    QqMusic = 1,
    Bilibili = 2,
    Local = 3,
};

inline constexpr int64_t QQ_ID_FLAG             = int64_t{1} << 62;
inline constexpr int64_t BILI_ID_FLAG           = int64_t{1} << 61;
inline constexpr int64_t BILI_AV_PARTITION_FLAG = int64_t{1} << 60;
inline constexpr int64_t LOCAL_ID_FLAG          = int64_t{1} << 59;
inline constexpr int64_t NETEASE_ID_MAX         = int64_t{1} << 40;

inline constexpr std::string_view sourceKey(MusicSource s) noexcept {
    switch (s) {
        case MusicSource::Netease:  return "netease";
        case MusicSource::QqMusic:  return "qqmusic";
        case MusicSource::Bilibili: return "bilibili";
        case MusicSource::Local:    return "local";
    }
    return "netease";
}

inline QString sourceKeyQ(MusicSource s) {
    const auto sv = sourceKey(s);
    return QString::fromUtf8(sv.data(), static_cast<qsizetype>(sv.size()));
}

inline QString sourceDisplayName(MusicSource s) {
    switch (s) {
        case MusicSource::Netease:  return QStringLiteral("ncm");
        case MusicSource::QqMusic:  return QStringLiteral("qm");
        case MusicSource::Bilibili: return QStringLiteral("B站");
        case MusicSource::Local:    return QStringLiteral("本地");
    }
    return QStringLiteral("ncm");
}

inline QString sourceShortLabel(MusicSource s) {
    switch (s) {
        case MusicSource::Netease:  return QStringLiteral("网易云");
        case MusicSource::QqMusic:  return QStringLiteral("QQ");
        case MusicSource::Bilibili: return QStringLiteral("B站");
        case MusicSource::Local:    return QStringLiteral("本地");
    }
    return QStringLiteral("网易云");
}

inline QString sourceFriendlyName(MusicSource s) {
    switch (s) {
        case MusicSource::Netease:  return QStringLiteral("网易云音乐");
        case MusicSource::QqMusic:  return QStringLiteral("QQ 音乐");
        case MusicSource::Bilibili: return QStringLiteral("B 站");
        case MusicSource::Local:    return QStringLiteral("本地音乐");
    }
    return QStringLiteral("网易云音乐");
}

inline MusicSource parseSourceKey(std::string_view key) noexcept {
    if (key == "qqmusic" || key == "qq" || key == "qm") return MusicSource::QqMusic;
    if (key == "bilibili" || key == "bili") return MusicSource::Bilibili;
    if (key == "local") return MusicSource::Local;
    return MusicSource::Netease;
}

inline MusicSource parseSourceKeyQ(const QString& key) {
    return parseSourceKey(key.trimmed().toLower().toStdString());
}

inline bool isQqId(int64_t id) noexcept    { return (id & QQ_ID_FLAG) != 0; }
inline bool isBiliId(int64_t id) noexcept  { return !isQqId(id) && (id & BILI_ID_FLAG) != 0; }
inline bool isLocalId(int64_t id) noexcept { return !isQqId(id) && !isBiliId(id) && (id & LOCAL_ID_FLAG) != 0; }

inline MusicSource sourceOfId(int64_t id) noexcept {
    if (isQqId(id)) return MusicSource::QqMusic;
    if (isBiliId(id)) return MusicSource::Bilibili;
    if (isLocalId(id)) return MusicSource::Local;
    return MusicSource::Netease;
}

inline bool isNeteaseId(int64_t id) noexcept {
    return id > 0 && id < NETEASE_ID_MAX && sourceOfId(id) == MusicSource::Netease;
}

inline uint64_t fnv1a64(std::string_view data) noexcept {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (unsigned char c : data) {
        h ^= c;
        h *= 0x100000001b3ULL;
    }
    return h;
}

inline int64_t hashSourceId(std::string_view mid) noexcept {
    int64_t low = static_cast<int64_t>(fnv1a64(mid) & (static_cast<uint64_t>(QQ_ID_FLAG) - 1ULL));
    return low == 0 ? 1 : low;
}

inline int64_t makeQqId(int64_t rawSongId, std::string_view mid) noexcept {
    int64_t raw = (rawSongId > 0 && rawSongId < QQ_ID_FLAG) ? rawSongId : hashSourceId(mid);
    return QQ_ID_FLAG | raw;
}

inline int64_t makeBiliAudioId(int64_t rawAuid) noexcept {
    int64_t raw = (rawAuid > 0 && rawAuid < BILI_AV_PARTITION_FLAG) ? rawAuid : 1;
    return BILI_ID_FLAG | raw;
}

inline int64_t makeBiliVideoId(int64_t rawAid) noexcept {
    int64_t raw = (rawAid > 0 && rawAid < BILI_AV_PARTITION_FLAG) ? rawAid : 1;
    return BILI_ID_FLAG | BILI_AV_PARTITION_FLAG | raw;
}

inline int64_t makeLocalId(std::string_view canonicalPath) noexcept {
    int64_t low = static_cast<int64_t>(fnv1a64(canonicalPath) & (static_cast<uint64_t>(LOCAL_ID_FLAG) - 1ULL));
    if (low == 0) low = 1;
    return LOCAL_ID_FLAG | low;
}

inline int64_t unmaskQqRawId(int64_t id) noexcept {
    return id & (QQ_ID_FLAG - 1);
}

inline int64_t unmaskBiliRawId(int64_t id) noexcept {
    return id & (BILI_AV_PARTITION_FLAG - 1);
}

inline std::optional<MusicSource> otherCrossSource(MusicSource s) noexcept {
    if (s == MusicSource::Netease) return MusicSource::QqMusic;
    if (s == MusicSource::QqMusic) return MusicSource::Netease;
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// TrackKey: equality & hashing use ONLY (source, id)
// ---------------------------------------------------------------------------
struct TrackKey {
    MusicSource source = MusicSource::Netease;
    int64_t id = -1;
    std::optional<std::string> sourceId; // QQ: songmid; Bili: "au:<id>" or "bv:<bvid>:<cid>"
    std::optional<std::string> mediaId;  // QQ: file.media_mid

    bool operator==(const TrackKey& o) const noexcept {
        return source == o.source && id == o.id;
    }
    bool operator!=(const TrackKey& o) const noexcept { return !(*this == o); }

    bool isValid() const noexcept { return id > 0; }

    std::string tag() const {
        return std::string(sourceKey(source)) + ":" + std::to_string(id);
    }
    QString tagQ() const { return QString::fromStdString(tag()); }

    static TrackKey of(std::string_view srcKey,
                       int64_t id,
                       std::optional<std::string> sourceId = std::nullopt,
                       std::optional<std::string> mediaId = std::nullopt) {
        MusicSource src = srcKey.empty() ? sourceOfId(id) : parseSourceKey(srcKey);
        return TrackKey{src, id, std::move(sourceId), std::move(mediaId)};
    }

    static std::optional<TrackKey> parseTag(std::string_view tagStr) {
        const auto pos = tagStr.find(':');
        if (pos == std::string_view::npos || pos + 1 >= tagStr.size()) return std::nullopt;
        const auto srcStr = tagStr.substr(0, pos);
        const auto idStr = tagStr.substr(pos + 1);
        int64_t parsedId = 0;
        bool ok = false;
        parsedId = QString::fromUtf8(idStr.data(), static_cast<qsizetype>(idStr.size())).toLongLong(&ok);
        if (!ok || parsedId <= 0) return std::nullopt;
        return TrackKey{parseSourceKey(srcStr), parsedId, std::nullopt, std::nullopt};
    }
};

struct TrackKeyHash {
    size_t operator()(const TrackKey& k) const noexcept {
        size_t h1 = std::hash<uint8_t>{}(static_cast<uint8_t>(k.source));
        size_t h2 = std::hash<int64_t>{}(k.id);
        return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
    }
};

// ---------------------------------------------------------------------------
// Catalog / Track Models
// ---------------------------------------------------------------------------
struct ArtistItem {
    std::optional<int64_t> id;
    std::string name;
    std::optional<std::string> mid; // QQ singerMID

    QString nameQ() const { return QString::fromStdString(name); }
};

struct AlbumItem {
    std::optional<int64_t> id;
    std::optional<std::string> name;
    std::optional<std::string> picUrl;
    std::optional<std::string> mid; // QQ albumMID (never pmid)

    QString nameQ() const { return name ? QString::fromStdString(*name) : QString{}; }
    QString picUrlQ() const { return picUrl ? QString::fromStdString(*picUrl) : QString{}; }
};

struct SongPrivilege {
    std::optional<int> st;         // NCM: 0=normal, -200=no copyright, -1=ambiguous
    std::optional<int> pl;         // NCM: playable max bitrate (>0 => playable)
    std::optional<int> fee;        // NCM: 0=free, 1=VIP, 4=digital album, 8=free play+VIP HQ
    std::optional<std::string> maxBrLevel;
};

struct OriginSongRef {
    std::optional<int64_t> songId;
    std::optional<std::string> name;
    std::vector<ArtistItem> artists;
};

struct SongItem {
    int64_t id = 0;
    std::string name;
    std::vector<ArtistItem> artists;
    std::optional<AlbumItem> album;
    std::optional<int64_t> durationMs;
    std::optional<std::string> source;    // nullopt | "netease" | "qqmusic" | "bilibili" | "local"
    std::optional<std::string> sourceId;  // QQ songmid; Bili "au:<id>"|"bv:<bvid>:<cid>"
    std::optional<std::string> mediaId;   // QQ file.media_mid
    std::optional<int64_t> qqSongId;      // raw QQ songid
    std::optional<int> fee;
    std::optional<bool> memberOnly;
    std::optional<SongPrivilege> privilege;
    bool hasNoCopyrightRcmd = false;
    std::optional<int> originCoverType;   // 1=original, 2=cover
    std::optional<OriginSongRef> originSong;
    std::optional<std::string> localPath; // absolute local audio file path when MusicSource::Local

    MusicSource resolvedSource() const noexcept {
        if (source && !source->empty()) return parseSourceKey(*source);
        return sourceOfId(id);
    }

    TrackKey trackKey() const {
        return TrackKey{resolvedSource(), id, sourceId, mediaId};
    }

    QString nameQ() const { return QString::fromStdString(name); }

    QString artistDisplay() const {
        if (artists.empty()) return {};
        QStringList names;
        names.reserve(static_cast<qsizetype>(artists.size()));
        for (const auto& a : artists) {
            if (!a.name.empty()) names.push_back(QString::fromStdString(a.name));
        }
        return names.join(QStringLiteral(" / "));
    }

    QString albumDisplay() const {
        return album && album->name ? QString::fromStdString(*album->name) : QString{};
    }

    QString coverUrl() const {
        return album && album->picUrl ? QString::fromStdString(*album->picUrl) : QString{};
    }

    bool isExplicitlyUnavailable() const noexcept {
        if (hasNoCopyrightRcmd) return true;
        if (privilege && privilege->st && *privilege->st == -200) return true;
        return false;
    }

    bool isVipOnly() const noexcept {
        if (memberOnly && *memberOnly) return true;
        if (fee && *fee == 1) return true;
        if (privilege && privilege->fee && *privilege->fee == 1 && (!privilege->pl || *privilege->pl <= 0)) {
            return true;
        }
        return false;
    }

    QJsonObject toJson() const {
        QJsonObject obj;
        obj[QStringLiteral("id")] = static_cast<qint64>(id);
        obj[QStringLiteral("name")] = QString::fromStdString(name);
        QJsonArray arArr;
        for (const auto& a : artists) {
            QJsonObject ao;
            if (a.id) ao[QStringLiteral("id")] = static_cast<qint64>(*a.id);
            ao[QStringLiteral("name")] = QString::fromStdString(a.name);
            if (a.mid) ao[QStringLiteral("mid")] = QString::fromStdString(*a.mid);
            arArr.push_back(ao);
        }
        obj[QStringLiteral("artists")] = arArr;
        if (album) {
            QJsonObject al;
            if (album->id) al[QStringLiteral("id")] = static_cast<qint64>(*album->id);
            if (album->name) al[QStringLiteral("name")] = QString::fromStdString(*album->name);
            if (album->picUrl) al[QStringLiteral("picUrl")] = QString::fromStdString(*album->picUrl);
            if (album->mid) al[QStringLiteral("mid")] = QString::fromStdString(*album->mid);
            obj[QStringLiteral("album")] = al;
        }
        if (durationMs) obj[QStringLiteral("durationMs")] = static_cast<qint64>(*durationMs);
        if (source) obj[QStringLiteral("source")] = QString::fromStdString(*source);
        if (sourceId) obj[QStringLiteral("mid")] = QString::fromStdString(*sourceId);
        if (mediaId) obj[QStringLiteral("media_id")] = QString::fromStdString(*mediaId);
        if (qqSongId) obj[QStringLiteral("qq_songid")] = static_cast<qint64>(*qqSongId);
        if (fee) obj[QStringLiteral("fee")] = *fee;
        if (memberOnly) obj[QStringLiteral("member_only")] = *memberOnly;
        if (privilege) {
            QJsonObject p;
            if (privilege->st) p[QStringLiteral("st")] = *privilege->st;
            if (privilege->pl) p[QStringLiteral("pl")] = *privilege->pl;
            if (privilege->fee) p[QStringLiteral("fee")] = *privilege->fee;
            if (privilege->maxBrLevel) p[QStringLiteral("maxBrLevel")] = QString::fromStdString(*privilege->maxBrLevel);
            obj[QStringLiteral("privilege")] = p;
        }
        if (hasNoCopyrightRcmd) obj[QStringLiteral("hasNoCopyrightRcmd")] = true;
        if (originCoverType) obj[QStringLiteral("originCoverType")] = *originCoverType;
        if (localPath) {
            auto path = QString::fromStdString(*localPath);
#ifdef Q_OS_IOS
            path = apple::persistentPath(path, apple::musicDirectory());
#endif
            obj[QStringLiteral("localPath")] = path;
        }
        return obj;
    }

    static SongItem fromJson(const QJsonObject& obj) {
        SongItem s;
        s.id = obj.value(QStringLiteral("id")).toInteger(0);
        s.name = obj.value(QStringLiteral("name")).toString().toStdString();
        const auto arArr = obj.value(QStringLiteral("artists")).toArray();
        for (const auto& v : arArr) {
            const auto ao = v.toObject();
            ArtistItem a;
            if (ao.contains(QStringLiteral("id")) && !ao.value(QStringLiteral("id")).isNull())
                a.id = ao.value(QStringLiteral("id")).toInteger();
            a.name = ao.value(QStringLiteral("name")).toString().toStdString();
            if (ao.contains(QStringLiteral("mid")) && !ao.value(QStringLiteral("mid")).isNull())
                a.mid = ao.value(QStringLiteral("mid")).toString().toStdString();
            s.artists.push_back(std::move(a));
        }
        if (obj.contains(QStringLiteral("album")) && obj.value(QStringLiteral("album")).isObject()) {
            const auto al = obj.value(QStringLiteral("album")).toObject();
            AlbumItem a;
            if (al.contains(QStringLiteral("id")) && !al.value(QStringLiteral("id")).isNull())
                a.id = al.value(QStringLiteral("id")).toInteger();
            if (al.contains(QStringLiteral("name")) && !al.value(QStringLiteral("name")).isNull())
                a.name = al.value(QStringLiteral("name")).toString().toStdString();
            if (al.contains(QStringLiteral("picUrl")) && !al.value(QStringLiteral("picUrl")).isNull())
                a.picUrl = al.value(QStringLiteral("picUrl")).toString().toStdString();
            if (al.contains(QStringLiteral("mid")) && !al.value(QStringLiteral("mid")).isNull())
                a.mid = al.value(QStringLiteral("mid")).toString().toStdString();
            s.album = std::move(a);
        }
        if (obj.contains(QStringLiteral("durationMs")) && !obj.value(QStringLiteral("durationMs")).isNull())
            s.durationMs = obj.value(QStringLiteral("durationMs")).toInteger();
        if (obj.contains(QStringLiteral("source")) && !obj.value(QStringLiteral("source")).isNull())
            s.source = obj.value(QStringLiteral("source")).toString().toStdString();
        if (obj.contains(QStringLiteral("mid")) && !obj.value(QStringLiteral("mid")).isNull())
            s.sourceId = obj.value(QStringLiteral("mid")).toString().toStdString();
        if (obj.contains(QStringLiteral("media_id")) && !obj.value(QStringLiteral("media_id")).isNull())
            s.mediaId = obj.value(QStringLiteral("media_id")).toString().toStdString();
        if (obj.contains(QStringLiteral("qq_songid")) && !obj.value(QStringLiteral("qq_songid")).isNull())
            s.qqSongId = obj.value(QStringLiteral("qq_songid")).toInteger();
        if (obj.contains(QStringLiteral("fee")) && !obj.value(QStringLiteral("fee")).isNull())
            s.fee = obj.value(QStringLiteral("fee")).toInt();
        if (obj.contains(QStringLiteral("member_only")) && !obj.value(QStringLiteral("member_only")).isNull())
            s.memberOnly = obj.value(QStringLiteral("member_only")).toBool();
        if (obj.contains(QStringLiteral("privilege")) && obj.value(QStringLiteral("privilege")).isObject()) {
            const auto p = obj.value(QStringLiteral("privilege")).toObject();
            SongPrivilege sp;
            if (p.contains(QStringLiteral("st")) && !p.value(QStringLiteral("st")).isNull())
                sp.st = p.value(QStringLiteral("st")).toInt();
            if (p.contains(QStringLiteral("pl")) && !p.value(QStringLiteral("pl")).isNull())
                sp.pl = p.value(QStringLiteral("pl")).toInt();
            if (p.contains(QStringLiteral("fee")) && !p.value(QStringLiteral("fee")).isNull())
                sp.fee = p.value(QStringLiteral("fee")).toInt();
            if (p.contains(QStringLiteral("maxBrLevel")) && !p.value(QStringLiteral("maxBrLevel")).isNull())
                sp.maxBrLevel = p.value(QStringLiteral("maxBrLevel")).toString().toStdString();
            s.privilege = std::move(sp);
        }
        s.hasNoCopyrightRcmd = obj.value(QStringLiteral("hasNoCopyrightRcmd")).toBool(false);
        if (obj.contains(QStringLiteral("originCoverType")) && !obj.value(QStringLiteral("originCoverType")).isNull())
            s.originCoverType = obj.value(QStringLiteral("originCoverType")).toInt();
        if (obj.contains(QStringLiteral("localPath")) && !obj.value(QStringLiteral("localPath")).isNull()) {
            auto path = obj.value(QStringLiteral("localPath")).toString();
#ifdef Q_OS_IOS
            path = apple::resolvePersistentPath(path, apple::musicDirectory());
#endif
            s.localPath = path.toStdString();
        }
        return s;
    }
};

// ---------------------------------------------------------------------------
// Playlist / AlbumDetail / ArtistDetail
// ---------------------------------------------------------------------------
struct PlaylistKey {
    MusicSource source = MusicSource::Local;
    std::string id;
    std::string ownerId; // account id / uin, or "local" / "anonymous"

    bool operator==(const PlaylistKey& o) const noexcept {
        return source == o.source && id == o.id && ownerId == o.ownerId;
    }
    std::string tag() const {
        return std::string(sourceKey(source)) + ":" + ownerId + ":" + id;
    }
    QString tagQ() const { return QString::fromStdString(tag()); }
    bool isLocalOnly() const noexcept {
        return source == MusicSource::Local ||
               (id.size() >= 6 && id.compare(0, 6, "local:") == 0);
    }
};

struct Playlist {
    PlaylistKey key;
    std::string name;
    std::optional<std::string> coverUrl;
    std::optional<std::string> description;
    int trackCount = 0;
    bool isOwned = false;
    bool isFavorite = false;
    int64_t updatedAt = 0; // unix seconds
    int64_t dirId = 0;     // QQ payload only

    QString nameQ() const { return QString::fromStdString(name); }
    QString coverUrlQ() const { return coverUrl ? QString::fromStdString(*coverUrl) : QString{}; }
};

struct PlaylistTrack {
    MusicSource source = MusicSource::Local;
    TrackKey trackKey;
    int order = 0;
    std::optional<int64_t> addedAt;
};

struct AlbumDetail {
    MusicSource source = MusicSource::Netease;
    int64_t id = 0;
    std::string name;
    std::optional<std::string> mid;
    std::optional<std::string> picUrl;
    std::optional<ArtistItem> artist;
    std::optional<int64_t> publishTimeMs;
    std::optional<std::string> company;
    std::optional<std::string> description;
    std::optional<int> size;
    std::vector<SongItem> songs;
};

struct ArtistDetail {
    MusicSource source = MusicSource::Netease;
    int64_t id = 0;
    std::string name;
    std::optional<std::string> mid;
    std::optional<std::string> picUrl;
    std::optional<std::string> cover;
    std::optional<std::string> briefDesc;
    std::optional<int> albumSize;
    std::optional<int> musicSize;
    std::vector<SongItem> hotSongs;
    std::vector<AlbumDetail> albums;
};

// ---------------------------------------------------------------------------
// Playback Resolution & Failure Types
// ---------------------------------------------------------------------------
enum class ResolveFailureKind : uint8_t {
    None = 0,
    Unresolvable,
    Network,
    NeedLogin,
    AuthExpired,
    NeedVip,
    NeedPurchase,
    CopyrightGone,
    RegionLocked,
    Unknown,
};

inline bool suggestsOtherSource(ResolveFailureKind kind) noexcept {
    return kind == ResolveFailureKind::CopyrightGone ||
           kind == ResolveFailureKind::RegionLocked ||
           kind == ResolveFailureKind::NeedVip ||
           kind == ResolveFailureKind::NeedPurchase;
}

inline bool allowsAutoSkip(ResolveFailureKind kind) noexcept {
    return kind == ResolveFailureKind::Unresolvable;
}

inline QString resolveFailureLabel(ResolveFailureKind kind) {
    switch (kind) {
        case ResolveFailureKind::None:          return {};
        case ResolveFailureKind::Unresolvable:  return QStringLiteral("无法解析播放地址");
        case ResolveFailureKind::Network:       return QStringLiteral("网络请求失败");
        case ResolveFailureKind::NeedLogin:     return QStringLiteral("需要登录后播放");
        case ResolveFailureKind::AuthExpired:   return QStringLiteral("登录已过期，请重新登录");
        case ResolveFailureKind::NeedVip:       return QStringLiteral("需要 VIP 会员播放");
        case ResolveFailureKind::NeedPurchase:  return QStringLiteral("需要购买数字专辑");
        case ResolveFailureKind::CopyrightGone: return QStringLiteral("暂无版权");
        case ResolveFailureKind::RegionLocked:  return QStringLiteral("受地区限制无法播放");
        case ResolveFailureKind::Unknown:       return QStringLiteral("暂无法播放");
    }
    return QStringLiteral("暂无法播放");
}

struct SongUrlResult {
    bool ok = false;
    std::string url;
    std::string requestedLevel;
    std::string actualLevel;
    int64_t br = 0; // bps
    std::string type; // container e.g. "flac", "mp3", "m4a", "mp4"
    std::string songMaxLevel;
    bool levelFromFile = false;
    std::string fallbackFromLevel;
    int64_t expiresAtMs = 0; // 0 = unspecified
    bool isTrial = false;
    int64_t trialStartMs = 0;
    int64_t trialEndMs = 0;
    std::optional<MusicSource> unblockedFrom;
    std::string trialReason; // "vip" | "album" | "login"
    ResolveFailureKind failure = ResolveFailureKind::None;
    std::string errorMessage;
    std::vector<std::pair<std::string, std::string>> httpHeaders;
    std::string cacheKey;
};

// ---------------------------------------------------------------------------
// Lyrics Models
// ---------------------------------------------------------------------------
struct LrcWord {
    int64_t startMs = 0;
    int64_t durationMs = 0;
    std::string text;
    int32_t charStart = 0;        // UTF-16 code unit offset in QString
    int32_t charEndExclusive = 0; // UTF-16 code unit end offset
};

struct LrcLine {
    int64_t timeMs = 0;
    std::string text;
    std::vector<LrcWord> words;
    std::optional<int64_t> endMs;
};

struct TtmlMeta {
    std::optional<std::string> ncmMusicId;
    std::optional<std::string> musicName;
    std::optional<std::string> artists;
    std::optional<std::string> album;
    std::optional<std::string> author;
};

enum class LyricSourceKind : uint8_t { Lrc, Yrc, Qrc, Ttml };

struct LyricBundle {
    std::vector<LrcLine> lines;
    std::vector<LrcLine> translations;
    std::vector<LrcLine> romans;
    LyricSourceKind kind = LyricSourceKind::Lrc;
    TtmlMeta meta;
    bool hasWordTiming() const noexcept {
        for (const auto& l : lines) {
            if (!l.words.empty()) return true;
        }
        return false;
    }
    bool empty() const noexcept { return lines.empty(); }
};

// ---------------------------------------------------------------------------
// Formatting Utilities
// ---------------------------------------------------------------------------
inline QString formatDurationMs(int64_t ms) {
    if (ms < 0) ms = 0;
    const int64_t totalSec = ms / 1000;
    const int64_t h = totalSec / 3600;
    const int64_t m = (totalSec % 3600) / 60;
    const int64_t s = totalSec % 60;
    if (h > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(h)
            .arg(m, 2, 10, QLatin1Char('0'))
            .arg(s, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'));
}

} // namespace arris
