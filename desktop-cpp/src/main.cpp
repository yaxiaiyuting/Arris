#include <QtGlobal>
#if defined(Q_OS_WIN) && !defined(ARRIS_LEGACY_WIN7)
#include "audio/WindowsMediaControls.hpp"
#elif defined(Q_OS_MACOS)
#include "apple/AppleAudioEngine.hpp"
#include "apple/AppleMediaControls.hpp"
#include "apple/MacApplication.hpp"
#elif !defined(Q_OS_WIN)
#include "audio/Mpris2Service.hpp"
#endif
#ifndef Q_OS_MACOS
#include "audio/MpvAudioEngine.hpp"
#endif
#include "audio/PlaybackController.hpp"
#include "core/CredentialStore.hpp"
#include "core/LocalStore.hpp"
#include "core/LyricsEngine.hpp"
#include "core/SettingsStore.hpp"
#include "core/StatsTracker.hpp"
#include "providers/ArtworkCache.hpp"
#include "providers/BiliClient.hpp"
#include "providers/NeteaseClient.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "providers/ProviderManager.hpp"
#include "providers/QqClient.hpp"
#include "providers/TogetherClient.hpp"
#include "ui/MainWindow.hpp"
#include "ui/SingleInstanceGuard.hpp"
#include "ui/ThemeManager.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QTimer>
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
#include <QLibraryInfo>
#include <QShortcut>
#include <QTranslator>
#endif

#include <clocale>

int main(int argc, char* argv[]) {
#ifdef Q_OS_MACOS
    arris::MacApplication app(argc, argv);
#else
    QApplication app(argc, argv);
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    // Match Qt standard dialogs and menu labels to the Chinese interface.
    QTranslator qtTranslations;
    if (qtTranslations.load(QStringLiteral("qtbase_zh_CN"),
                            QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        app.installTranslator(&qtTranslations);
    }
#endif
    QApplication::setOrganizationName(QStringLiteral("Arris"));
    QApplication::setApplicationName(QStringLiteral(ARRIS_APP_ID));
    QApplication::setApplicationDisplayName(QStringLiteral("Arris"));
    QApplication::setApplicationVersion(QStringLiteral(ARRIS_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/tux-launcher.svg")));
#ifdef Q_OS_LINUX
    QGuiApplication::setDesktopFileName(QStringLiteral("arris-desktop"));
#endif

    // CRITICAL: Qt overrides LC_NUMERIC; libmpv requires C locale before mpv_create()!
    std::setlocale(LC_NUMERIC, "C");

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Arris native C++20 / Qt6 desktop music player"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption screenshotOpt(QStringLiteral("screenshot-dir"),
                                     QStringLiteral("Capture Dark & Light QA screenshots to directory and exit."),
                                     QStringLiteral("dir"));
    QCommandLineOption noTrayOpt(QStringLiteral("no-tray"),
                                 QStringLiteral("Disable system tray icon."));
    parser.addOption(screenshotOpt);
    parser.addOption(noTrayOpt);
    parser.addPositionalArgument(QStringLiteral("paths"),
                                 QStringLiteral("Optional local audio files or folders to open and play."),
                                 QStringLiteral("[paths...]"));
    parser.process(app);

    const bool screenshotMode = parser.isSet(screenshotOpt);
    const QString screenshotDir = parser.value(screenshotOpt);
    const bool enableTray = !parser.isSet(noTrayOpt) && !screenshotMode;

    // Prevent Qt6 from hanging when closing from a tray-hidden window, and keep
    // quit lifecycle explicitly controlled by MainWindow::quitApplication().
    if (enableTray) {
        QApplication::setQuitOnLastWindowClosed(false);
    }

    const QString dataDir = screenshotMode ? (screenshotDir + QStringLiteral("/_data")) : arris::SettingsStore::dataDir();
    const QString cfgDir  = screenshotMode ? (screenshotDir + QStringLiteral("/_cfg"))  : arris::SettingsStore::configDir();
    const QString cacheDir = screenshotMode ? (screenshotDir + QStringLiteral("/_cache")) : arris::SettingsStore::cacheDir();

    QDir().mkpath(cfgDir);
    QDir().mkpath(dataDir);
    QDir().mkpath(cacheDir);

    const QStringList positional = parser.positionalArguments();
    arris::SingleInstanceGuard singleInstance(
        arris::SingleInstanceGuard::serverNameForConfigDir(cfgDir),
        cfgDir + QStringLiteral("/arris-desktop.lock"));
    if (!screenshotMode && !singleInstance.tryAcquirePrimary()) {
        if (singleInstance.notifyPrimary(positional)) {
            return 0;
        }
        if (!singleInstance.tryAcquirePrimary()) {
            return 0;
        }
    }

    arris::SettingsStore settings(cfgDir + QStringLiteral("/settings.json"));
    arris::LocalLibraryStore localLibrary(dataDir + QStringLiteral("/local_library.json"));
    arris::LocalPlaylistStore localPlaylists(dataDir + QStringLiteral("/local_playlists.json"));
    arris::SavedSongsStore savedSongs(dataDir + QStringLiteral("/saved_songs.json"));
    arris::SearchHistoryStore searchHistory(dataDir + QStringLiteral("/search_history.json"));
    arris::StatsTracker stats(dataDir + QStringLiteral("/stats.json"));
    arris::LyricsCache lyricsCache(cacheDir + QStringLiteral("/lyrics_cache.json"));

    // Load all 7 persisted stores on real app startup (never in isolated screenshot mode).
    if (!screenshotMode) {
        settings.load();
        localLibrary.load();
        localPlaylists.load();
        savedSongs.load();
        searchHistory.load();
        stats.load();
        lyricsCache.load();
    }

    arris::NeteaseClient netease;
    arris::QqClient qq;
    arris::BiliClient bili;
    arris::ArtworkCache artwork(cacheDir + QStringLiteral("/artwork"));
    arris::OfflineAudioCache offline(dataDir + QStringLiteral("/offline/audio"),
                                     settings.settings().offlineCacheLimitMb);
    arris::TogetherClient together(settings.settings().relayBaseUrl);
    arris::ProviderManager providers(&netease, &qq, &bili, &localLibrary, &lyricsCache);

#ifdef Q_OS_MACOS
    arris::AppleAudioEngine audio;
    arris::AppleMediaControls desktopControls;
    auto* mediaControls = &desktopControls;
#else
    arris::MpvAudioEngine audio(nullptr, screenshotMode);
#ifdef ARRIS_LEGACY_WIN7
    arris::MediaControls* mediaControls = nullptr;
#elif defined(Q_OS_WIN)
    arris::WindowsMediaControls desktopControls;
    auto* mediaControls = &desktopControls;
#else
    arris::Mpris2Service desktopControls(nullptr, !screenshotMode);
    auto* mediaControls = &desktopControls;
#endif
#endif
    arris::PlaybackController playback(&audio, &providers, &offline, &settings, &stats, &savedSongs,
                                       &together, mediaControls, nullptr,
                                       dataDir + QStringLiteral("/playback_state.json"));
    arris::ThemeManager theme;
    theme.applyToApplication();

    arris::AppContext ctx;
    ctx.settings = &settings;
    ctx.localLibrary = &localLibrary;
    ctx.localPlaylists = &localPlaylists;
    ctx.savedSongs = &savedSongs;
    ctx.searchHistory = &searchHistory;
    ctx.stats = &stats;
    ctx.lyricsCache = &lyricsCache;
    ctx.netease = &netease;
    ctx.qq = &qq;
    ctx.bili = &bili;
    ctx.artwork = &artwork;
    ctx.offline = &offline;
    ctx.together = &together;
    ctx.providers = &providers;
    ctx.audio = &audio;
    ctx.playback = &playback;
    ctx.mediaControls = mediaControls;
    ctx.theme = &theme;
    ctx.credentialsPath = arris::CredentialStore::filePath(cfgDir);
    ctx.localCoversDir = cacheDir + QStringLiteral("/covers");
    ctx.enableTray = enableTray;

    arris::MainWindow window(ctx);

    if (!screenshotMode) {
        QObject::connect(&singleInstance, &arris::SingleInstanceGuard::activationRequested,
                         &window, [&window](const QStringList& paths) {
                             window.bringToFront();
                             if (!paths.isEmpty()) {
                                 window.openLocalPaths(paths);
                             }
                         });
    }

    if (screenshotMode) {
        window.captureScreenshots(screenshotDir);
        audio.shutdown();
        return 0;
    }

#ifdef Q_OS_WIN
#ifdef ARRIS_LEGACY_WIN7
    constexpr bool useLocalKeys = true;
#else
    const bool useLocalKeys = !desktopControls.attachToWindow(window.winId());
#endif
    if (useLocalKeys) {
        // Without an OS media session, route media keys while Arris has focus.
        // Installing both paths at once could deliver the same command twice.
        auto bind = [&](Qt::Key key, auto request) {
            auto* shortcut = new QShortcut(QKeySequence(key), &window, &playback, request,
                                           Qt::ApplicationShortcut);
            shortcut->setAutoRepeat(false);
        };
        bind(Qt::Key_MediaPlay, &arris::PlaybackController::play);
        bind(Qt::Key_MediaPause, &arris::PlaybackController::pause);
        bind(Qt::Key_MediaTogglePlayPause, &arris::PlaybackController::togglePlayPause);
        bind(Qt::Key_MediaStop, &arris::PlaybackController::stop);
        bind(Qt::Key_MediaNext, [&playback] { playback.next(false); });
        bind(Qt::Key_MediaPrevious, &arris::PlaybackController::previous);
    }
#endif
    playback.restorePlaybackState();
    window.show();
#ifdef Q_OS_MACOS
    app.open = [&window](const QStringList& paths) {
        window.bringToFront();
        window.openLocalPaths(paths);
    };
    app.flush();
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &window,
                     [&window](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive && !window.isVisible()) window.bringToFront();
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &window, [&app, &playback] {
        app.open = {};
        playback.saveAndStopForExit();
    });
#endif
    if (!positional.isEmpty()) {
        QTimer::singleShot(160, &window, [&window, positional]() {
            window.openLocalPaths(positional);
        });
    }
    QTimer::singleShot(120, &window, &arris::MainWindow::loadInitialData);

    const int rc = app.exec();
    audio.shutdown();
    return rc;
}
