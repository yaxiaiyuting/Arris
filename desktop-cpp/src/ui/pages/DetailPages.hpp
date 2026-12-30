#pragma once

#include "core/Models.hpp"

#include <QPoint>
#include <QString>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

class QHBoxLayout;
class QLabel;
class QLayout;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

namespace arris {

class ArtworkCache;
class ArrisBackButton;
class ArrisButton;
class ArrisSegmentedTabs;
class ArrisSurface;
class LocalPlaylistStore;
class RoundedCoverWidget;
class SavedSongsStore;
class SongListView;
class ThemeManager;

// ---------------------------------------------------------------------------
// DetailHeader — shared header for Playlist / Album / Artist detail pages
// ---------------------------------------------------------------------------
class DetailHeader : public QWidget {
    Q_OBJECT
public:
    explicit DetailHeader(ThemeManager* theme, bool circularCover = false, QWidget* parent = nullptr);

    void setCircularCover(bool circular);
    void setArtwork(const QPixmap& pixmap);
    void clearArtwork(const QString& fallbackTitle);
    void setEyebrow(const QString& eyebrow);
    void setTitle(const QString& title);
    void setSubtitle(const QString& subtitle);
    void setDescription(const QString& description);
    void setPlayAllText(const QString& text);
    void setPlayAllEnabled(bool enabled);
    ArrisButton* addSecondaryAction(const QString& text);
    void clearSecondaryActions();

signals:
    void backClicked();
    void playAllClicked();

private:
    void applyTheme();

    ThemeManager* m_theme = nullptr;
    ArrisBackButton* m_backBtn = nullptr;
    RoundedCoverWidget* m_cover = nullptr;
    QLabel* m_eyebrow = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;
    QLabel* m_description = nullptr;
    ArrisButton* m_playAllBtn = nullptr;
    QHBoxLayout* m_actionsLayout = nullptr;
};

// ---------------------------------------------------------------------------
// PlaylistDetailPage — remote playlist or Daily Recommendations (virtualized)
// ---------------------------------------------------------------------------
class PlaylistDetailPage : public QWidget {
    Q_OBJECT
public:
    explicit PlaylistDetailPage(ThemeManager* theme, QWidget* parent = nullptr);

    void setArtworkCache(ArtworkCache* cache);
    void setPlaylist(const Playlist& playlist, const std::vector<SongItem>& songs);
    void setDaily(const std::vector<SongItem>& songs);
    void setLoading(bool loading);
    void setError(const QString& error);
    void setCurrentSong(const std::optional<TrackKey>& key);
    bool isDaily() const noexcept { return m_isDaily; }

signals:
    void backRequested();
    void retryRequested();
    void playSongRequested(const arris::SongItem& song);
    void playListRequested(const std::vector<arris::SongItem>& songs, int startIndex);
    void insertNextRequested(const arris::SongItem& song);
    void songMoreRequested(const arris::SongItem& song, const QPoint& globalPos);
    void saveAsLocalRequested(const arris::Playlist& playlist, const std::vector<arris::SongItem>& songs);

private:
    void updateBodyView();
    void loadHeaderCover(const QString& url);
    void clearLayout(QLayout* layout);

    ThemeManager* m_theme = nullptr;
    ArtworkCache* m_artwork = nullptr;
    bool m_isDaily = false;
    bool m_loading = false;
    QString m_error;
    Playlist m_playlist;
    std::vector<SongItem> m_songs;
    std::optional<TrackKey> m_currentKey;
    uint64_t m_coverGen = 0;

    DetailHeader* m_header = nullptr;
    ArrisButton* m_saveLocalBtn = nullptr;
    ArrisSurface* m_listCard = nullptr;
    QStackedWidget* m_bodyStack = nullptr;
    QWidget* m_statusHost = nullptr;
    QVBoxLayout* m_statusLayout = nullptr;
    SongListView* m_songListView = nullptr;
};

// ---------------------------------------------------------------------------
// AlbumDetailPage (virtualized)
// ---------------------------------------------------------------------------
class AlbumDetailPage : public QWidget {
    Q_OBJECT
public:
    explicit AlbumDetailPage(ThemeManager* theme, QWidget* parent = nullptr);

    void setArtworkCache(ArtworkCache* cache);
    void setAlbum(const AlbumDetail& album);
    void setLoading(bool loading);
    void setError(const QString& error);
    void setCurrentSong(const std::optional<TrackKey>& key);

signals:
    void backRequested();
    void retryRequested();
    void playSongRequested(const arris::SongItem& song);
    void playListRequested(const std::vector<arris::SongItem>& songs, int startIndex);
    void insertNextRequested(const arris::SongItem& song);
    void songMoreRequested(const arris::SongItem& song, const QPoint& globalPos);
    void openArtistRequested(const arris::ArtistDetail& artist);

private:
    void updateBodyView();
    void loadHeaderCover(const QString& url);
    void clearLayout(QLayout* layout);

    ThemeManager* m_theme = nullptr;
    ArtworkCache* m_artwork = nullptr;
    bool m_loading = false;
    QString m_error;
    AlbumDetail m_album;
    std::vector<SongItem> m_displaySongs;
    std::optional<TrackKey> m_currentKey;
    uint64_t m_coverGen = 0;

    DetailHeader* m_header = nullptr;
    ArrisButton* m_artistBtn = nullptr;
    ArrisSurface* m_listCard = nullptr;
    QStackedWidget* m_bodyStack = nullptr;
    QWidget* m_statusHost = nullptr;
    QVBoxLayout* m_statusLayout = nullptr;
    SongListView* m_songListView = nullptr;
};

// ---------------------------------------------------------------------------
// ArtistDetailPage (tabbed: virtualized hot songs + responsive album grid)
// ---------------------------------------------------------------------------
class ArtistDetailPage : public QWidget {
    Q_OBJECT
public:
    explicit ArtistDetailPage(ThemeManager* theme, QWidget* parent = nullptr);

    void setArtworkCache(ArtworkCache* cache);
    void setArtist(const ArtistDetail& artist);
    void setLoading(bool loading);
    void setError(const QString& error);
    void setCurrentSong(const std::optional<TrackKey>& key);

signals:
    void backRequested();
    void retryRequested();
    void playSongRequested(const arris::SongItem& song);
    void playListRequested(const std::vector<arris::SongItem>& songs, int startIndex);
    void insertNextRequested(const arris::SongItem& song);
    void songMoreRequested(const arris::SongItem& song, const QPoint& globalPos);
    void openAlbumRequested(const arris::AlbumDetail& album);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void updateViews();
    void rebuildAlbumsGrid();
    void loadHeaderCover(const QString& url);
    void loadCover(RoundedCoverWidget* target, const QString& url, int sizePx);
    void clearLayout(QLayout* layout);
    int computeAlbumColumns() const;

    ThemeManager* m_theme = nullptr;
    ArtworkCache* m_artwork = nullptr;
    bool m_loading = false;
    QString m_error;
    ArtistDetail m_artist;
    std::optional<TrackKey> m_currentKey;
    uint64_t m_coverGen = 0;
    int m_lastAlbumCols = 4;

    QWidget* m_inner = nullptr;
    DetailHeader* m_header = nullptr;
    ArrisSegmentedTabs* m_tabs = nullptr;
    QStackedWidget* m_bodyStack = nullptr;

    ArrisSurface* m_statusCard = nullptr;
    QVBoxLayout* m_statusLayout = nullptr;

    ArrisSurface* m_songsCard = nullptr;
    QStackedWidget* m_songsStack = nullptr;
    QWidget* m_songsEmptyHost = nullptr;
    QVBoxLayout* m_songsEmptyLayout = nullptr;
    SongListView* m_songListView = nullptr;

    QScrollArea* m_albumsScroll = nullptr;
    QWidget* m_albumsHost = nullptr;
    QVBoxLayout* m_albumsLayout = nullptr;
};

// ---------------------------------------------------------------------------
// SongContextMenu helper
// ---------------------------------------------------------------------------
struct SongContextMenuActions {
    std::function<void()> playNow;
    std::function<void()> playNext;
    std::function<void()> addToQueue;
    std::function<void(bool nowLiked)> toggleLike;
    std::function<void(const PlaylistKey& key)> addToPlaylist;
    std::function<void(const QString& newName)> createPlaylistAndAdd;
    std::function<void()> cacheOffline;
    std::function<void()> openAlbum;
    std::function<void()> openArtist;
};

void showSongContextMenu(QWidget* parent,
                         const QPoint& globalPos,
                         const SongItem& song,
                         ThemeManager* theme,
                         SavedSongsStore* savedStore,
                         LocalPlaylistStore* playlistStore,
                         const SongContextMenuActions& actions);

// ---------------------------------------------------------------------------
// PlaylistContextMenu helper
// ---------------------------------------------------------------------------
struct PlaylistContextMenuActions {
    std::function<void()> playNow;
    std::function<void()> openDetail;
    std::function<void()> addToQueue;
    std::function<void()> importToLibrary;
    std::function<void()> duplicatePlaylist;
    std::function<void()> saveAllSongs;
    std::function<void()> renamePlaylist;
    std::function<void()> deletePlaylist;
};

void showPlaylistContextMenu(QWidget* parent,
                             const QPoint& globalPos,
                             const Playlist& playlist,
                             ThemeManager* theme,
                             const PlaylistContextMenuActions& actions);

} // namespace arris
