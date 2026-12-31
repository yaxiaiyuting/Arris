#include "AppleAudioEngine.hpp"
#include "AppleMediaControls.hpp"
#include "MobilePaths.hpp"
#include "MobileWindow.hpp"
#include "audio/PlaybackController.hpp"
#include "providers/ArtworkCache.hpp"
#include "providers/BiliClient.hpp"
#include "providers/NeteaseClient.hpp"
#include "providers/QqClient.hpp"

#include <QApplication>
#include <QDir>
#include <QTimer>
#include <QTranslator>

using namespace arris;

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Arris"));
    QCoreApplication::setApplicationName(QStringLiteral(ARRIS_APP_ID));
    QCoreApplication::setApplicationVersion(QStringLiteral(ARRIS_VERSION));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Arris"));
    QTranslator translations;
    if (translations.load(QStringLiteral("qtbase_zh_CN"), QCoreApplication::applicationDirPath()))
        app.installTranslator(&translations);

    const auto data = SettingsStore::dataDir();
    const auto config = SettingsStore::configDir();
    const auto cache = SettingsStore::cacheDir();
    for (const auto& path : {data, config, cache}) {
        if (path.isEmpty() || !QDir().mkpath(path)) return 1;
    }
    SettingsStore settings(config + "/settings.json");
    LocalLibraryStore library(data + "/library.json");
    SavedSongsStore liked(data + "/liked.json");
    StatsTracker stats(data + "/stats.json");
    LyricsCache lyrics(cache + "/lyrics.json");
    settings.load();
    library.load();
    liked.load();
    stats.load();
    lyrics.load();

    NeteaseClient netease;
    QqClient qq;
    BiliClient bili;
    ProviderManager providers(&netease, &qq, &bili, &library, &lyrics);
    providers.setBilibiliEnabled(true);
    providers.setDirectCnConnection(settings.settings().bypassProxyForCnMusic);
    providers.setTtmlEnabled(settings.settings().ttmlEnabled);
    providers.setTtmlFirst(settings.settings().ttmlFirst);
    ArtworkCache artwork(cache + "/artwork");
    artwork.setDirectCnConnection(settings.settings().bypassProxyForCnMusic);
    OfflineAudioCache offline(cache + "/audio", settings.settings().offlineCacheLimitMb);
    AppleAudioEngine engine;
    AppleMediaControls controls;
    PlaybackController playback(&engine, &providers, &offline, &settings, &stats, &liked,
                                nullptr, &controls, nullptr, data + "/playback.json");
    apple::MobileWindow window(playback, library, liked, artwork, providers,
                               apple::musicDirectory(), cache + "/covers");
    playback.restorePlaybackState();
    // Background audio must keep running. Persist the queue before a suspension
    // rather than stopping the player when UIKit hides the scene.
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &window,
        [&](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive) return;
            playback.savePlaybackState();
            stats.save();
            lyrics.save();
            settings.save();
        });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &window, [&] {
        playback.saveAndStopForExit();
        settings.save();
        stats.save();
        lyrics.save();
    });
    window.show();
    QTimer::singleShot(0, &window, [&] { window.scan(); });
    return app.exec();
}
