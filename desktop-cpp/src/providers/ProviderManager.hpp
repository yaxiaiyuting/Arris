#pragma once

#include "core/LocalStore.hpp"
#include "core/LyricsEngine.hpp"
#include "core/Models.hpp"
#include "providers/BiliClient.hpp"
#include "providers/NeteaseClient.hpp"
#include "providers/ProviderTypes.hpp"
#include "providers/QqClient.hpp"

#include <QHash>
#include <QObject>
#include <QString>

#include <cstdint>
#include <functional>
#include <vector>

namespace arris {

class ProviderManager : public QObject {
    Q_OBJECT
public:
    using SearchCallback = std::function<void(const SearchResult&)>;
    using SuggestCallback = std::function<void(const SearchSuggestResult&, const QString& error)>;
    using RecognizeCallback = std::function<void(const std::vector<RecognizeMatch>&, const QString& error)>;
    using UrlCallback = std::function<void(const SongUrlResult&)>;
    using LyricCallback = std::function<void(const LyricBundle&, const QString& error)>;
    using HomeCallback = std::function<void(const HomeFeed&)>;
    using PlaylistsCallback = std::function<void(const std::vector<Playlist>&, const QString& error)>;
    using PlaylistDetailCallback = std::function<void(const std::optional<Playlist>&, const std::vector<SongItem>&, const QString& error)>;
    using AlbumDetailCallback = std::function<void(const std::optional<AlbumDetail>&, const QString& error)>;
    using ArtistDetailCallback = std::function<void(const std::optional<ArtistDetail>&, const QString& error)>;
    using SongsCallback = std::function<void(const std::vector<SongItem>&, const QString& error)>;

    explicit ProviderManager(NeteaseClient* netease,
                             QqClient* qq,
                             BiliClient* bili,
                             LocalLibraryStore* localLib,
                             LyricsCache* lyricsCache = nullptr,
                             QObject* parent = nullptr);

    NeteaseClient* netease() const noexcept { return m_netease; }
    QqClient* qq() const noexcept { return m_qq; }
    BiliClient* bili() const noexcept { return m_bili; }
    LocalLibraryStore* localLibrary() const noexcept { return m_localLib; }

    void setDirectCnConnection(bool direct);
    bool directCnConnection() const noexcept { return m_directCnConnection; }
    void setCrossSourceUnblock(bool enabled) noexcept { m_crossSourceUnblock = enabled; }
    bool crossSourceUnblock() const noexcept { return m_crossSourceUnblock; }

    void setBilibiliEnabled(bool enabled) noexcept { m_bilibiliEnabled = enabled; }
    bool bilibiliEnabled() const noexcept { return m_bilibiliEnabled; }
    void setBiliPreferFlac(bool prefer) noexcept { m_biliPreferFlac = prefer; }
    void setTtmlEnabled(bool enabled) noexcept { m_ttmlEnabled = enabled; }
    void setTtmlFirst(bool first) noexcept { m_ttmlFirst = first; }
    void setNeteaseSessionValid(bool valid) noexcept { m_neteaseSessionValid = valid; }

    void searchAll(const QString& query, SearchType type, int page, int limit, SearchCallback callback);
    void searchAllProgressive(const QString& query, SearchType type, int page, int limit, SearchCallback onUpdate);
    void fetchSearchSuggest(const QString& query, SuggestCallback callback);
    void recognizeAudio(const QString& audioFP, double durationSec, RecognizeCallback callback);
    void resolvePlayUrl(const SongItem& song, const QString& requestedLevel, UrlCallback callback);
    void fetchLyrics(const SongItem& song, LyricCallback callback);
    void fetchHomeFeed(HomeCallback callback);
    void fetchPersonalFm(SongsCallback callback);
    void fetchSimilarSongs(const SongItem& song, SongsCallback callback);
    void fetchPlaylistDetail(MusicSource source, const QString& id, int64_t dirId, PlaylistDetailCallback callback);
    void fetchAlbumDetail(MusicSource source, int64_t id, const QString& mid, AlbumDetailCallback callback);
    void fetchArtistDetail(MusicSource source, int64_t id, const QString& mid, ArtistDetailCallback callback);
    void fetchUserPlaylists(MusicSource source, int64_t ncmUid, PlaylistsCallback callback);

    void clearUrlCache();

private:
    struct CachedUrl {
        SongUrlResult result;
        int64_t storedAtMs = 0;
        int64_t effectiveExpiresAtMs = 0;
    };

    void runSearch(const QString& query,
                   SearchType type,
                   int page,
                   int limit,
                   bool progressive,
                   SearchCallback callback);
    void cachePlayUrl(const QString& cacheKey, const SongUrlResult& res);

    static constexpr int64_t kDefaultUrlCacheTtlMs = 300'000;
    static constexpr int64_t kUrlCacheExpiryMarginMs = 60'000;
    static constexpr int kMaxUrlCacheEntries = 24;
    static constexpr int kPerSourceSearchTimeoutMs = 5000;

    NeteaseClient* m_netease = nullptr;
    QqClient* m_qq = nullptr;
    BiliClient* m_bili = nullptr;
    LocalLibraryStore* m_localLib = nullptr;
    LyricsCache* m_lyricsCache = nullptr;

    bool m_directCnConnection = true;
    bool m_crossSourceUnblock = true;
    bool m_bilibiliEnabled = false;
    bool m_biliPreferFlac = true;
    bool m_ttmlEnabled = true;
    bool m_ttmlFirst = false;
    bool m_neteaseSessionValid = false;

    QHash<QString, CachedUrl> m_urlCache;
};

} // namespace arris
