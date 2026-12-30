#pragma once

#include "core/Models.hpp"

#include <QString>
#include <QStringList>
#include <cstdint>
#include <optional>
#include <vector>

namespace arris {

// ---------------------------------------------------------------------------
// Search & Home Feed Types
// ---------------------------------------------------------------------------
enum class SearchType : int {
    Songs = 1,
    Albums = 10,
    Artists = 100,
    Lyrics = 1006,
};

struct SourceSearchStatus {
    MusicSource source = MusicSource::Netease;
    bool pending = false;
    bool ok = false;
    bool timedOut = false;
    int totalCount = 0;
    bool hasMore = false;
    QString errorMessage;
};

struct SearchResult {
    std::vector<SongItem> songs;
    std::vector<AlbumDetail> albums;
    std::vector<ArtistDetail> artists;
    std::vector<SourceSearchStatus> statuses;
};

struct SearchSuggestResult {
    QString query;
    QStringList keywords;
    std::vector<SongItem> songs;
    std::vector<ArtistDetail> artists;
    std::vector<AlbumDetail> albums;
};

struct RecognizeMatch {
    SongItem song;
    int64_t startTimeMs = 0;
    double score = 0.0;
};

struct HomeFeed {
    std::vector<SongItem> dailySongs;
    std::vector<Playlist> recommendedPlaylists;
    std::vector<Playlist> toplists;
    std::vector<SongItem> newSongs;
    std::vector<SongItem> fmSongs;
    bool degraded = false;
    QString errorMessage;
    int64_t fetchedAtMs = 0;
};

// ---------------------------------------------------------------------------
// Auth / Account Types
// ---------------------------------------------------------------------------
enum class QrLoginState : uint8_t {
    Idle = 0,
    Waiting,
    Scanned,
    Success,
    Expired,
    Failed,
};

struct AccountProfile {
    MusicSource source = MusicSource::Netease;
    bool loggedIn = false;
    bool sessionExpired = false;
    QString userId;
    QString nickname;
    QString avatarUrl;
    QString vipLabel;
    bool isVip = false;
    int64_t vipExpireMs = 0;
};

struct QrSession {
    MusicSource source = MusicSource::Netease;
    QString key;          // NCM unikey / Bili qrcode_key / QQ qrcodeID or qrsig
    QString qrUrl;        // URL to render as QR (or data:image/png;base64,... for QQ App QR)
    QString pngBase64;    // Optional pre-rendered PNG
    QrLoginState state = QrLoginState::Waiting;
    QString message;
};

// ---------------------------------------------------------------------------
// Listen Together Relay Types
// ---------------------------------------------------------------------------
struct TogetherRoomInfo {
    QString roomId;
    QString host;
    int members = 0;
    QString title;
    int64_t seenAtMs = 0;
};

struct TogetherTrack {
    QString roomTrackId;
    QString title;
    QString artist;
    QString album;
    int64_t durationMs = 0;
    QString songId;
    QString sourceKey;
    QString sourceId;
    QString mediaId;
};

struct TogetherMember {
    QString userId;
    QString nickname;
    int64_t joinedAtMs = 0;
    bool isHost = false;
};

struct TogetherSnapshot {
    int protocolVersion = 1;
    QString roomId;
    int64_t epoch = 0;
    int64_t seq = 0;
    QString hostUserId;
    std::vector<TogetherMember> members;
    std::vector<TogetherTrack> queue;
    QString currentRoomTrackId;
    bool playing = false;
    int64_t positionMs = 0;
    double rate = 1.0;
    int64_t stampedAtMs = 0;
};

} // namespace arris
