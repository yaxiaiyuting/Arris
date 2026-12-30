#pragma once

#include "audio/MediaControls.hpp"
#include "audio/MpvAudioEngine.hpp"
#include "audio/PlaybackController.hpp"
#include "core/LocalStore.hpp"
#include "core/LyricsEngine.hpp"
#include "core/SettingsStore.hpp"
#include "core/StatsTracker.hpp"
#include "providers/ArtworkCache.hpp"
#include "providers/BiliClient.hpp"
#include "providers/DesktopUpdater.hpp"
#include "providers/NeteaseClient.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "providers/ProviderManager.hpp"
#include "providers/QqClient.hpp"
#include "providers/TogetherClient.hpp"
#include "ui/ThemeManager.hpp"

#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QPropertyAnimation>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QTimer>

#include <atomic>
#include <memory>
#include <vector>

namespace arris {

class AlbumDetailPage;
class ArrisWindowBackdrop;
class ArtistDetailPage;
class DesktopLyricsWindow;
class HomePage;
class LibraryPage;
class LocalPlaylistDetailPage;
class MetroSidebar;
class MiniPlayerTray;
class NowPlayingView;
class PlaylistDetailPage;
class RecognizeDialog;
class SearchPage;
class SettingsPage;
class StatsPage;
class TogetherPage;
class UpdateDialog;

struct AppContext {
    SettingsStore* settings = nullptr;
    LocalLibraryStore* localLibrary = nullptr;
    LocalPlaylistStore* localPlaylists = nullptr;
    SavedSongsStore* savedSongs = nullptr;
    SearchHistoryStore* searchHistory = nullptr;
    StatsTracker* stats = nullptr;
    LyricsCache* lyricsCache = nullptr;
    NeteaseClient* netease = nullptr;
    QqClient* qq = nullptr;
    BiliClient* bili = nullptr;
    ArtworkCache* artwork = nullptr;
    OfflineAudioCache* offline = nullptr;
    TogetherClient* together = nullptr;
    ProviderManager* providers = nullptr;
    MpvAudioEngine* mpvAudio = nullptr;
    PlaybackController* playback = nullptr;
    MediaControls* mediaControls = nullptr;
    ThemeManager* theme = nullptr;
    QString credentialsPath;
    QString localCoversDir;
    bool enableTray = true;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const AppContext& ctx, QWidget* parent = nullptr);
    ~MainWindow() override;

    void loadInitialData();
    void openLocalPaths(const QStringList& paths);
    void showToast(const QString& message, bool isError = false);
    void captureScreenshots(const QString& outDir);
    void bringToFront();
    void quitApplication();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void buildUi();
    void wireSignals();
    void setupShortcuts();
    void setupTray();
    void applySettingsToServices();
    void syncDesktopLyricsFromSettings();
    void repositionToast();

    // Navigation
    void switchTab(int index);
    void pushDetailPage(QWidget* page);
    void popDetailPage();
    void openNowPlaying(bool showLyrics);
    void closeNowPlaying();
    void toggleNowPlayingQueue();

    // Actions
    void refreshHome();
    void refreshRemotePlaylists();
    void verifyAccounts(bool refreshHomeOnComplete = false);
    void performSearch(const QString& query, SearchType type);
    void requestSearchSuggestions(const QString& query);
    void openRecognizeDialog();
    void showUpdateDialog(const DesktopUpdateInfo& info);
    void openPlaylist(const Playlist& playlist);
    void playPlaylist(const Playlist& playlist);
    void openAlbum(const AlbumDetail& album);
    void openArtist(const ArtistDetail& artist);
    void openSongContextMenu(const SongItem& song, const QPoint& globalPos);
    void openPlaylistContextMenu(const Playlist& playlist, const QPoint& globalPos);
    void resolvePlaylistTracks(const Playlist& playlist,
                               std::function<void(std::vector<SongItem>, QString)> callback);
    void openAddSongsToPlaylistDialog(const PlaylistKey& key);
    void scanLocalDirectories(const QStringList& dirs);
    void openEqualizerDialog();
    void updateActiveCover(const std::optional<SongItem>& song);
    void updateLikeButtons(const std::optional<SongItem>& song);

    // Credentials
    QString credentialsPath() const;
    QString localCoversDir() const;
    void loadCredentials();
    bool saveCredentials() const;

    // QR login flows
    void startQrLogin(MusicSource source);
    void cancelQrLogin();
    void pollActiveQr();

    void handleOpenLocalPaths(const QStringList& paths);

    AppContext m_ctx;
    int m_activeTabIndex = 0;
    std::vector<QWidget*> m_detailStack;
    bool m_nowPlayingOpen = false;
    bool m_capturingScreenshots = false;
    bool m_quitting = false;
    bool m_toastIsError = false;
    bool m_scanInFlight = false;
    bool m_qrPollInFlight = false;
    QPointer<QPropertyAnimation> m_nowPlayingAnim;
    std::shared_ptr<std::atomic<bool>> m_scanCancelFlag;

    uint64_t m_coverGen = 0;
    uint64_t m_homeGen = 0;
    uint64_t m_searchGen = 0;
    uint64_t m_suggestGen = 0;
    uint64_t m_playlistGen = 0;
    uint64_t m_albumGen = 0;
    uint64_t m_artistGen = 0;
    int64_t m_ncmUid = 0;

    // QR polling state
    QTimer m_qrPollTimer;
    MusicSource m_qrSource = MusicSource::Netease;
    QString m_qrKey;
    int m_qrPollCount = 0;
    uint64_t m_qrGen = 0;
    QTimer m_resizeSaveTimer;

    // Widgets
    ArrisWindowBackdrop* m_backdrop = nullptr;
    MetroSidebar* m_sidebar = nullptr;
    QStackedWidget* m_pageStack = nullptr;
    MiniPlayerTray* m_miniTray = nullptr;
    NowPlayingView* m_nowPlaying = nullptr;
    DesktopLyricsWindow* m_desktopLyrics = nullptr;
    QPointer<RecognizeDialog> m_recognizeDialog;
    QPointer<UpdateDialog> m_updateDialog;
    std::unique_ptr<DesktopUpdater> m_updater;
    QLabel* m_toastLabel = nullptr;
    QTimer m_toastTimer;
    QSystemTrayIcon* m_tray = nullptr;
    QAction* m_trayPlayPauseAction = nullptr;
    QAction* m_trayDesktopLyricsAction = nullptr;
    QAction* m_trayLockLyricsAction = nullptr;

    // Pages
    HomePage* m_homePage = nullptr;
    LibraryPage* m_libraryPage = nullptr;
    SearchPage* m_searchPage = nullptr;
    StatsPage* m_statsPage = nullptr;
    TogetherPage* m_togetherPage = nullptr;
    SettingsPage* m_settingsPage = nullptr;
    PlaylistDetailPage* m_playlistDetail = nullptr;
    AlbumDetailPage* m_albumDetail = nullptr;
    ArtistDetailPage* m_artistDetail = nullptr;
    LocalPlaylistDetailPage* m_localPlaylistDetail = nullptr;

    HomeFeed m_cachedHomeFeed;
    Playlist m_lastOpenedPlaylist;
    AlbumDetail m_lastOpenedAlbum;
    ArtistDetail m_lastOpenedArtist;
};

} // namespace arris
