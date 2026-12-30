#pragma once

#include "Models.hpp"

#include <QString>

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace arris {

// ---------------------------------------------------------------------------
// LocalPlaylistStore (7 add-only tombstone sync rules)
// ---------------------------------------------------------------------------
enum class LocalTrackOrigin : uint8_t {
    Remote = 0,
    Local = 1,
};

struct LocalPlaylist {
    static constexpr const char* kLocalOnlyIdPrefix = "local:";

    PlaylistKey key;
    std::string name;
    int64_t createdAt = 0;
    int64_t updatedAt = 0;
    int64_t lastSyncedAt = 0;
    int64_t dirId = 0;

    bool hasRemoteSource() const noexcept {
        return !key.isLocalOnly();
    }
};

struct LocalPlaylistTrack {
    TrackKey trackKey;
    LocalTrackOrigin origin = LocalTrackOrigin::Local;
    int64_t addedAt = 0;
    bool tombstoned = false;
    std::optional<SongItem> song;
    int64_t tombstonedAt = 0;

    bool isVisible() const noexcept { return !tombstoned; }
};

struct PlaylistSyncResult {
    std::vector<LocalPlaylistTrack> tracks;
    int added = 0;
    int skipped = 0;
};

namespace LocalPlaylistSync {

inline constexpr int kMaxTracksPerPlaylist = 2000;
inline constexpr int kMaxPlaylists = 100;
inline constexpr int64_t kSyncTtlMs = 10LL * 60 * 1000;

PlaylistSyncResult merge(const std::vector<LocalPlaylistTrack>& existing,
                         const std::vector<SongItem>& remoteSongs,
                         int64_t nowMs);

std::vector<LocalPlaylistTrack> remove(const std::vector<LocalPlaylistTrack>& tracks,
                                       const TrackKey& trackKey,
                                       int64_t nowMs = 0);

std::vector<LocalPlaylistTrack> addManual(const std::vector<LocalPlaylistTrack>& tracks,
                                          const SongItem& song,
                                          int64_t nowMs);

std::vector<LocalPlaylistTrack> clearAll(const std::vector<LocalPlaylistTrack>& tracks,
                                         int64_t nowMs = 0);

std::vector<LocalPlaylistTrack> trimToLimit(const std::vector<LocalPlaylistTrack>& tracks,
                                            int maxTracks = kMaxTracksPerPlaylist);

bool shouldAutoSync(int64_t lastSyncedAt, int64_t nowMs, bool force = false) noexcept;

PlaylistKey localOnlyKey(const std::string& id, const std::string& ownerId = "anonymous");

} // namespace LocalPlaylistSync

class LocalPlaylistStore {
public:
    explicit LocalPlaylistStore(QString filePath = {});

    const QString& filePath() const noexcept { return m_filePath; }

    bool load();
    bool save() const;

    const std::vector<LocalPlaylist>& playlists() const noexcept { return m_playlists; }
    std::optional<LocalPlaylist> findPlaylist(const PlaylistKey& key) const;

    LocalPlaylist createPlaylist(const std::string& name, int64_t nowMs = 0);
    LocalPlaylist createPlaylist(const PlaylistKey& key,
                                 const std::string& name,
                                 int64_t nowMs = 0,
                                 int64_t dirId = 0);
    bool renamePlaylist(const PlaylistKey& key, const std::string& newName, int64_t nowMs = 0);
    bool deletePlaylist(const PlaylistKey& key);
    bool clearPlaylist(const PlaylistKey& key, int64_t nowMs = 0);

    std::vector<LocalPlaylistTrack> tracks(const PlaylistKey& key) const;
    std::vector<LocalPlaylistTrack> visibleTracks(const PlaylistKey& key) const;
    int visibleTrackCount(const PlaylistKey& key) const;
    QString firstCoverUrl(const PlaylistKey& key) const;

    bool addTrack(const PlaylistKey& key, const SongItem& song, int64_t nowMs = 0);
    bool addTracks(const PlaylistKey& key, const std::vector<SongItem>& songs, int64_t nowMs = 0);
    bool removeTrack(const PlaylistKey& key, const TrackKey& trackKey, int64_t nowMs = 0);
    bool removeTracks(const PlaylistKey& key, const std::vector<TrackKey>& trackKeys, int64_t nowMs = 0);

    PlaylistSyncResult syncRemote(const Playlist& playlist,
                                  const std::vector<SongItem>& remoteSongs,
                                  int64_t nowMs = 0);

    void trimToLimit(const PlaylistKey& key, int maxTracks = LocalPlaylistSync::kMaxTracksPerPlaylist);

private:
    void enforcePlaylistCap();

    QString m_filePath;
    std::vector<LocalPlaylist> m_playlists;
    std::unordered_map<std::string, std::vector<LocalPlaylistTrack>> m_tracksByTag;
};

// ---------------------------------------------------------------------------
// SavedSongsStore (7 add-only tombstone sync rules)
// ---------------------------------------------------------------------------
enum class SavedSongOrigin : uint8_t {
    Remote = 0,
    Local = 1,
};

struct SavedSongEntry {
    TrackKey trackKey;
    SavedSongOrigin origin = SavedSongOrigin::Local;
    int64_t addedAt = 0;
    bool tombstoned = false;
    SongItem song;

    bool isVisible() const noexcept { return !tombstoned; }
};

namespace SavedSongSync {

inline constexpr int kMaxTombstones = 500;

std::vector<SavedSongEntry> merge(const std::vector<SavedSongEntry>& local,
                                  const std::vector<SongItem>& remoteSongs,
                                  int64_t nowMs);

std::vector<SavedSongEntry> addManual(const std::vector<SavedSongEntry>& local,
                                      const SongItem& song,
                                      int64_t nowMs,
                                      bool* changed = nullptr);

std::vector<SavedSongEntry> remove(const std::vector<SavedSongEntry>& local,
                                   const TrackKey& key,
                                   bool* changed = nullptr);

std::vector<SavedSongEntry> boundTombstones(const std::vector<SavedSongEntry>& local,
                                            int maxTombstones = kMaxTombstones);

bool isRemoteLikeEligible(int64_t songId) noexcept;

} // namespace SavedSongSync

class SavedSongsStore {
public:
    explicit SavedSongsStore(QString filePath = {});

    const QString& filePath() const noexcept { return m_filePath; }

    bool load();
    bool save() const;

    const std::vector<SavedSongEntry>& entries() const noexcept { return m_entries; }
    std::vector<SongItem> visibleSongs() const;

    bool isLiked(const TrackKey& key) const;
    bool addSong(const SongItem& song, int64_t nowMs = 0);
    int addSongs(const std::vector<SongItem>& songs, int64_t nowMs = 0);
    bool removeSong(const TrackKey& key);
    bool toggleLike(const SongItem& song, int64_t nowMs = 0);

    void syncRemote(const std::vector<SongItem>& remoteSongs, int64_t nowMs = 0);
    void clear();

private:
    void rebuildLikedIndex();

    QString m_filePath;
    std::vector<SavedSongEntry> m_entries;
    std::unordered_set<TrackKey, TrackKeyHash> m_likedKeys;
};

// ---------------------------------------------------------------------------
// SearchHistoryStore (sections: songs, albums, artists; max 10; TTL 14 days)
// ---------------------------------------------------------------------------
enum class SearchHistorySection : uint8_t {
    Songs = 0,
    Albums = 1,
    Artists = 2,
};

struct SearchHistoryItem {
    int64_t id = 0;
    QString title;
    QString coverUrl;
    QString subtitle;
    int64_t timestampMs = 0;
    QString source;
    QString sourceId;
    QString mediaId;

    QString dedupeKey(SearchHistorySection section) const;
};

class SearchHistoryStore {
public:
    static constexpr int kMaxItemsPerSection = 10;
    static constexpr int64_t kTtlMs = 14LL * 24 * 60 * 60 * 1000;

    explicit SearchHistoryStore(QString filePath = {});

    const QString& filePath() const noexcept { return m_filePath; }

    bool load();
    bool save() const;

    void add(SearchHistorySection section, SearchHistoryItem item, int64_t nowMs = 0);
    void addSong(const SongItem& song, int64_t nowMs = 0);
    std::vector<SearchHistoryItem> items(SearchHistorySection section, int64_t nowMs = 0);
    void remove(SearchHistorySection section, const SearchHistoryItem& item);
    void clearSection(SearchHistorySection section);
    void clearAll();

private:
    static QString sectionKey(SearchHistorySection section);
    std::vector<SearchHistoryItem>& bucket(SearchHistorySection section);
    const std::vector<SearchHistoryItem>& bucket(SearchHistorySection section) const;

    QString m_filePath;
    std::vector<SearchHistoryItem> m_songs;
    std::vector<SearchHistoryItem> m_albums;
    std::vector<SearchHistoryItem> m_artists;
};

// ---------------------------------------------------------------------------
// LocalLibraryStore (persisted local scanned songs)
// ---------------------------------------------------------------------------
class LocalLibraryStore {
public:
    explicit LocalLibraryStore(QString filePath = {});

    const QString& filePath() const noexcept { return m_filePath; }

    bool load();
    bool save() const;

    const std::vector<SongItem>& songs() const noexcept { return m_songs; }
    void setSongs(const std::vector<SongItem>& songs);
    int mergeScanned(const std::vector<SongItem>& scanned);
    int removeMissing();
    void clear();

private:
    QString m_filePath;
    std::vector<SongItem> m_songs;
};

} // namespace arris
