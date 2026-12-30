#pragma once

#include "core/LocalStore.hpp"
#include "core/Models.hpp"
#include "core/SettingsStore.hpp"
#include "providers/ArtworkCache.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisWidgets.hpp"
#include "ui/widgets/SongListView.hpp"

#include <QGridLayout>
#include <QLabel>
#include <QProgressBar>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <array>
#include <unordered_map>
#include <vector>

namespace arris {

class LibraryPage : public QWidget {
    Q_OBJECT
public:
    explicit LibraryPage(ThemeManager* theme,
                         LocalPlaylistStore* localPlaylistStore = nullptr,
                         LocalLibraryStore* localLibraryStore = nullptr,
                         SavedSongsStore* savedSongsStore = nullptr,
                         OfflineAudioCache* offlineCache = nullptr,
                         ArtworkCache* artworkCache = nullptr,
                         SettingsStore* settingsStore = nullptr,
                         QWidget* parent = nullptr);

    void refresh();
    void setCurrentTab(int index);
    void setRemotePlaylists(MusicSource source, const std::vector<Playlist>& playlists);
    void setSavedSongs(const std::vector<SongItem>& songs);
    void setLocalSongs(const std::vector<SongItem>& songs);
    void setSavedAlbums(const std::vector<AlbumDetail>& albums);
    void setActiveSong(const TrackKey& key);

signals:
    void playSongRequested(const arris::SongItem& song, const std::vector<arris::SongItem>& contextList);
    void playNextRequested(const arris::SongItem& song);
    void songMoreRequested(const arris::SongItem& song, const QPoint& globalPos);
    void playlistOpened(const arris::Playlist& playlist);
    void playlistPlayRequested(const arris::Playlist& playlist);
    void playlistMoreRequested(const arris::Playlist& playlist, const QPoint& globalPos);
    void playlistCreateRequested(const QString& name);
    void albumOpened(const arris::AlbumDetail& album);
    void importFolderRequested(const QString& folderPath);
    void scanLocalRequested();
    void openRecognizeRequested();
    void openTogetherRequested();
    void offlineTrackPlayRequested(const arris::SongItem& song, const QString& localPath);
    void offlineTrackDeleteRequested(const arris::TrackKey& key);
    void offlineClearRequested();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildUi();
    void updateThemeStyles();
    void ensureTabBuilt(int index);
    void markTabDirty(int index, bool rebuildIfActive = true);
    void rebuildSongsList();
    void applySongFilter();
    void updateSongsEmptyState();
    void rebuildPlaylistsTab();
    void rebuildAlbumsTab();
    void rebuildOfflineTab();

    std::vector<SongItem> mergedSongs() const;
    std::vector<AlbumDetail> effectiveAlbums() const;
    bool isSectionCollapsed(const QString& sectionKey) const;
    void toggleSectionCollapsed(const QString& sectionKey);
    void onCreatePlaylistClicked();
    void onImportFolderClicked();
    void onClearOfflineClicked();
    static QString formatBytes(int64_t bytes);
    static void clearLayout(QLayout* layout);
    int cardColumnsForWidth(int width) const;

    ThemeManager* m_theme = nullptr;
    LocalPlaylistStore* m_localPlaylistStore = nullptr;
    LocalLibraryStore* m_localLibraryStore = nullptr;
    SavedSongsStore* m_savedSongsStore = nullptr;
    OfflineAudioCache* m_offlineCache = nullptr;
    ArtworkCache* m_artworkCache = nullptr;
    SettingsStore* m_settingsStore = nullptr;

    std::vector<SongItem> m_savedSongs;
    std::vector<SongItem> m_localSongs;
    bool m_hasExplicitSavedSongs = false;
    bool m_hasExplicitLocalSongs = false;
    std::vector<Playlist> m_ncmPlaylists;
    std::vector<Playlist> m_qmPlaylists;
    std::vector<AlbumDetail> m_savedAlbums;
    std::unordered_map<std::string, bool> m_localCollapsed;
    std::array<bool, 4> m_dirtyTabs{true, true, true, true};
    TrackKey m_activeKey;
    int m_albumFilterSource = -1; // -1 = all
    bool m_playlistListMode = false;
    int m_lastPlaylistColumns = 0;
    int m_lastAlbumColumns = 0;

    QWidget* m_inner = nullptr;
    ArrisMasthead* m_masthead = nullptr;
    ArrisSegmentedTabs* m_tabs = nullptr;
    QStackedWidget* m_stack = nullptr;

    // Shortcut cards (PC layout: 导入本地音乐 + 听歌识曲; 一起听 is already on sidebar)
    QLabel* m_importTitle = nullptr;
    QLabel* m_importSub = nullptr;
    ArrisVectorIcon* m_importIcon = nullptr;
    ArrisVectorIcon* m_importChevron = nullptr;
    QLabel* m_recognizeTitle = nullptr;
    QLabel* m_recognizeSub = nullptr;
    ArrisVectorIcon* m_recognizeIcon = nullptr;
    ArrisVectorIcon* m_recognizeChevron = nullptr;
    ArrisSoundWavesWidget* m_recognizeWaves = nullptr;

    // Tab 0: Songs (virtualized)
    ArrisSearchField* m_songFilter = nullptr;
    QTimer m_songFilterTimer;
    QLabel* m_songCountLabel = nullptr;
    QStackedWidget* m_songsViewStack = nullptr;
    SongListView* m_songListView = nullptr;
    QLabel* m_songsEmptyTitle = nullptr;
    QLabel* m_songsEmptyDesc = nullptr;

    // Tab 1: Playlists
    QScrollArea* m_playlistsScroll = nullptr;
    QWidget* m_playlistsContent = nullptr;
    ArrisIconButton* m_cardModeBtn = nullptr;
    ArrisIconButton* m_listModeBtn = nullptr;
    QLabel* m_playlistSummaryLabel = nullptr;
    QVBoxLayout* m_playlistsSectionsLayout = nullptr;

    // Tab 2: Albums
    QScrollArea* m_albumsScroll = nullptr;
    std::vector<std::pair<int, ArrisChip*>> m_albumFilterChips;
    QWidget* m_albumsContainer = nullptr;

    // Tab 3: Offline
    QScrollArea* m_offlineScroll = nullptr;
    QWidget* m_offlineContent = nullptr;
    QLabel* m_offlineUsageLabel = nullptr;
    QLabel* m_offlineLimitLabel = nullptr;
    QProgressBar* m_offlineProgress = nullptr;
    ArrisButton* m_offlineClearBtn = nullptr;
    QVBoxLayout* m_offlineListLayout = nullptr;
};

} // namespace arris
