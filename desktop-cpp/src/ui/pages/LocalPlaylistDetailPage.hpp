#pragma once

#include "core/LocalStore.hpp"
#include "core/Models.hpp"
#include "providers/ArtworkCache.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisWidgets.hpp"
#include "ui/widgets/SongListView.hpp"

#include <QLabel>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdint>
#include <vector>

namespace arris {

class LocalPlaylistDetailPage : public QWidget {
    Q_OBJECT
public:
    explicit LocalPlaylistDetailPage(ThemeManager* theme,
                                     LocalPlaylistStore* store = nullptr,
                                     ArtworkCache* artworkCache = nullptr,
                                     QWidget* parent = nullptr);

    void openPlaylist(const PlaylistKey& key);
    void openPlaylist(const Playlist& playlist);
    void refresh();
    void setActiveSong(const TrackKey& key);
    PlaylistKey currentPlaylistKey() const noexcept { return m_playlistKey; }

signals:
    void backRequested();
    void playSongRequested(const arris::SongItem& song, const std::vector<arris::SongItem>& contextList);
    void playNextRequested(const arris::SongItem& song);
    void songMoreRequested(const arris::SongItem& song, const QPoint& globalPos);
    void addSongsRequested(const arris::PlaylistKey& key);
    void playlistMutated(const arris::PlaylistKey& key);
    void playlistDeleted(const arris::PlaylistKey& key);

private:
    void buildUi();
    void updateThemeStyles();
    void rebuildTracks();
    void applyFilter();
    void updateMetaAndEmptyState();
    void updateSelectionBar();
    void toggleSelectionMode(bool enabled);
    void onSelectAllVisible();
    void onRemoveSelected();
    void onRenamePlaylist();
    void onClearPlaylist();
    void onDeletePlaylist();

    ThemeManager* m_theme = nullptr;
    LocalPlaylistStore* m_store = nullptr;
    ArtworkCache* m_artworkCache = nullptr;

    PlaylistKey m_playlistKey;
    QString m_playlistTitle;
    TrackKey m_activeKey;
    uint64_t m_coverGen = 0;
    bool m_selectionMode = false;

    QTimer m_filterTimer;

    QWidget* m_headerWidget = nullptr;
    RoundedCoverWidget* m_cover = nullptr;
    QLabel* m_eyebrowLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_metaLabel = nullptr;
    QPushButton* m_playAllBtn = nullptr;
    ArrisButton* m_selectBtn = nullptr;
    ArrisIconButton* m_menuBtn = nullptr;

    QWidget* m_selectionBarWrap = nullptr;
    ArrisSurface* m_selectionBar = nullptr;
    QLabel* m_selectionLabel = nullptr;
    ArrisButton* m_removeSelectedBtn = nullptr;

    ArrisSearchField* m_filterField = nullptr;
    QStackedWidget* m_listStack = nullptr;
    SongListView* m_songListView = nullptr;
    QLabel* m_emptyTitle = nullptr;
    QLabel* m_emptyDesc = nullptr;
};

} // namespace arris
