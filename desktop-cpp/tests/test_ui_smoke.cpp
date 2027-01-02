#include <QtTest/QtTest>

#include "audio/MpvAudioEngine.hpp"
#include "audio/PlaybackController.hpp"
#include "core/EqualizerModel.hpp"
#include "core/LocalStore.hpp"
#include "core/LyricsEngine.hpp"
#include "core/SettingsStore.hpp"
#include "core/StatsTracker.hpp"
#include "providers/ArtworkCache.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "providers/ProviderManager.hpp"
#include "ui/MainWindow.hpp"
#include "ui/SingleInstanceGuard.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/UpdateDialog.hpp"
#include "UpdaterNetwork.hpp"
#include "ui/pages/DetailPages.hpp"
#include "ui/pages/HomePage.hpp"
#include "ui/pages/SettingsPage.hpp"
#include "ui/pages/TogetherPage.hpp"
#include "ui/widgets/ArrisWidgets.hpp"
#include "ui/player/DesktopLyricsWindow.hpp"
#include "ui/player/EqualizerDialog.hpp"
#include "ui/player/LyricsCanvasWidget.hpp"
#include "ui/player/QueuePanel.hpp"
#include "ui/player/RecognizeDialog.hpp"
#include "ui/widgets/SongListView.hpp"

#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QImage>
#include <QMenu>
#include <QMouseEvent>
#include <QWindow>
#include <QPixmap>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QSslSocket>
#include <QImageReader>
#include <QIcon>
#include <atomic>
#include <clocale>
#include <thread>

using namespace arris;

class UpdateFolderRecorder final : public QObject {
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void open(const QUrl& url) { opened.append(url); }
};

class UiSmokeTest final : public QObject {
    Q_OBJECT
private slots:
    void desktopRuntimeDependencies() {
        QVERIFY(!QIcon(QStringLiteral(":/icons/tux-launcher.svg")).pixmap(48, 48).isNull());
        QVERIFY(QImageReader::supportedImageFormats().contains("jpeg"));
        QVERIFY(QSslSocket::supportsSsl());
#ifdef Q_OS_WIN
        QVERIFY(QSslSocket::availableBackends().contains(QStringLiteral("schannel")));
        QVERIFY(QImageReader::supportedImageFormats().contains("webp"));
#endif
    }

    void accentInkMeetsWcagContrastInAllPresets() {
        ThemeManager tm;
        for (ThemeMode mode : {ThemeMode::Dark, ThemeMode::Light}) {
            tm.setThemeMode(mode);
            for (int idx = 0; idx < 6; ++idx) {
                tm.setAccentIndex(idx);
                const auto& p = tm.palette();
                const double cBg = ThemeManager::contrastRatio(p.accentInk, p.background);
                const double cSf = ThemeManager::contrastRatio(p.accentInk, p.surface);
                const double cHi = ThemeManager::contrastRatio(p.accentInk, p.surfaceContainerHighest);
                QVERIFY2(cBg >= 4.5, qPrintable(QStringLiteral("mode=%1 idx=%2 bg=%3").arg(int(mode)).arg(idx).arg(cBg)));
                QVERIFY2(cSf >= 4.5, qPrintable(QStringLiteral("mode=%1 idx=%2 sf=%3").arg(int(mode)).arg(idx).arg(cSf)));
                QVERIFY2(cHi >= 4.5, qPrintable(QStringLiteral("mode=%1 idx=%2 hi=%3").arg(int(mode)).arg(idx).arg(cHi)));
            }
        }
    }

    void coverPaletteAndShapes() {
        QCOMPARE(AppShapes::coverRadius(64), AppShapes::Small);
        QCOMPARE(AppShapes::coverRadius(159), AppShapes::Small);
        QCOMPARE(AppShapes::coverRadius(160), AppShapes::Large);
        QCOMPARE(AppShapes::coverRadius(360), AppShapes::Large);

        QImage greenImg(64, 64, QImage::Format_RGB32);
        greenImg.fill(QColor(0x1E, 0xA8, 0x72));
        const QColor extracted = ThemeManager::extractCoverAccent(greenImg, true);
        QVERIFY(extracted.isValid());
        QVERIFY(extracted.hsvSaturationF() > 0.08f);

        QImage grayImg(64, 64, QImage::Format_RGB32);
        grayImg.fill(QColor(0x80, 0x80, 0x80));
        QVERIFY(!ThemeManager::extractCoverAccent(grayImg, true).isValid());

        const QColor c1 = ThemeManager::vinylLabelColor(QStringLiteral("晴天"));
        const QColor c2 = ThemeManager::vinylLabelColor(QStringLiteral("晴天"));
        QCOMPARE(c1, c2);
    }

    void virtualizedSongListView3000SongsPerformance() {
        ThemeManager theme;
        theme.setThemeMode(ThemeMode::Dark);
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        ArtworkCache art(tmp.path() + QStringLiteral("/art"));

        std::vector<SongItem> songs;
        songs.reserve(3000);
        for (int i = 1; i <= 3000; ++i) {
            SongItem s;
            s.id = i;
            s.name = "Long Playlist Track " + std::to_string(i);
            s.source = (i % 2 == 0) ? "netease" : "qqmusic";
            s.durationMs = 210'000 + (i % 60) * 1000;
            s.artists.push_back(ArtistItem{i % 200, "Artist " + std::to_string(i % 200), std::nullopt});
            songs.push_back(std::move(s));
        }

        SongListView view(&theme, SongRowDelegate::Style::List);
        view.setArtworkCache(&art);
        view.resize(860, 620);

        QElapsedTimer et;
        et.start();
        view.setSongs(songs, true);
        for (int k = 0; k < 50; ++k) {
            view.setActiveSong(songs[static_cast<size_t>(k * 50)].trackKey());
        }
        view.setFilterText(QStringLiteral("Track 123"));
        QVERIFY(view.songModel()->visibleSongCount() >= 1);
        view.setFilterText(QString{});
        QCOMPARE(view.songModel()->visibleSongCount(), 3000);
        const QPixmap shot = view.grab();
        const qint64 elapsedMs = et.elapsed();

        QVERIFY(!shot.isNull() && shot.width() == 860 && shot.height() == 620);
        QVERIFY2(elapsedMs < 1000, qPrintable(QStringLiteral("3000-song SongListView ops took %1 ms").arg(elapsedMs)));
    }

    void widgetsRenderNonEmptyOffscreen() {
        std::setlocale(LC_NUMERIC, "C");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        ThemeManager theme;
        theme.setThemeMode(ThemeMode::Dark);

        LyricsCanvasWidget lrc(&theme);
        lrc.resize(520, 420);
        const auto bundle = buildBundle(QStringLiteral("[00:01.00]Hello Arris\n[00:05.00]Second line"),
                                        QStringLiteral("[00:01.00]你好 Arris\n[00:05.00]第二行"),
                                        {}, {}, {}, false);
        lrc.setLyricBundle(bundle);
        lrc.setPositionMs(1500);
        const QPixmap lrcPix = lrc.grab();
        QVERIFY(!lrcPix.isNull() && lrcPix.width() >= 500);

        DesktopLyricsWindow dly(&theme);
        dly.setLyricBundle(bundle);
        dly.setPositionMs(1500);
        dly.resize(680, 128);
        const QPixmap dlyPix = dly.grab();
        QVERIFY(!dlyPix.isNull() && dlyPix.width() >= 600);

        QueuePanel qp(&theme);
        qp.resize(420, 480);
        const QPixmap qpPix = qp.grab();
        QVERIFY(!qpPix.isNull() && qpPix.height() >= 400);

        EqualizerDialog eq(&theme, true, QStringLiteral("流行"),
                           EqualizerModel::findBuiltInPreset(QStringLiteral("流行"))->gainsMb, {});
        eq.resize(780, 620);
        const QPixmap eqPix = eq.grab();
        QVERIFY(!eqPix.isNull() && eqPix.width() >= 700);

        SettingsStore settings(tmp.path() + QStringLiteral("/settings.json"));
        LocalLibraryStore localLib(tmp.path() + QStringLiteral("/local.json"));
        LocalPlaylistStore localPls(tmp.path() + QStringLiteral("/pls.json"));
        SavedSongsStore saved(tmp.path() + QStringLiteral("/saved.json"));
        SearchHistoryStore hist(tmp.path() + QStringLiteral("/hist.json"));
        StatsTracker stats(tmp.path() + QStringLiteral("/stats.json"));
        LyricsCache lcache(tmp.path() + QStringLiteral("/lrc.json"));
        ArtworkCache art(tmp.path() + QStringLiteral("/art"));
        OfflineAudioCache offline(tmp.path() + QStringLiteral("/off"), 64);
        ProviderManager providers(nullptr, nullptr, nullptr, &localLib, &lcache);
        MpvAudioEngine audio(nullptr, true);
        PlaybackController playback(&audio, &providers, &offline, &settings, &stats, &saved,
                                    nullptr, nullptr, nullptr, tmp.path() + QStringLiteral("/playback_state.json"));

        RecognizeDialog rec(&theme, &providers, &art);
        rec.resize(520, 560);
        const QPixmap recPix = rec.grab();
        QVERIFY(!recPix.isNull() && recPix.width() >= 500);

        AppContext ctx;
        ctx.settings = &settings;
        ctx.localLibrary = &localLib;
        ctx.localPlaylists = &localPls;
        ctx.savedSongs = &saved;
        ctx.searchHistory = &hist;
        ctx.stats = &stats;
        ctx.lyricsCache = &lcache;
        ctx.artwork = &art;
        ctx.offline = &offline;
        ctx.providers = &providers;
        ctx.mpvAudio = &audio;
        ctx.playback = &playback;
        ctx.theme = &theme;
        ctx.credentialsPath = tmp.path() + QStringLiteral("/credentials.json");
        ctx.localCoversDir = tmp.path() + QStringLiteral("/covers");
        ctx.enableTray = false;

        MainWindow win(ctx);
        win.resize(1280, 820);
        const QPixmap winPix = win.grab();
        QVERIFY(!winPix.isNull() && winPix.width() == 1280 && winPix.height() == 820);

        // Verify the tray and system media quit path cleanly shuts down even when window is hidden
        QGuiApplication::setQuitOnLastWindowClosed(false);
        win.hide();
        QEventLoop quitLoop;
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, &quitLoop, &QEventLoop::quit);
        win.quitApplication();
        QVERIFY(QGuiApplication::quitOnLastWindowClosed());
        QVERIFY(!win.isVisible());
    }

    void settingsSubPagesAndTogetherModesRenderOffscreen() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        ThemeManager theme;
        SettingsStore settings(tmp.path() + QStringLiteral("/settings.json"));
        OfflineAudioCache offline(tmp.path() + QStringLiteral("/off"), 64);
        ArtworkCache art(tmp.path() + QStringLiteral("/art"));
        TogetherClient client;

        SettingsPage sp(&theme, &settings, &offline, &art);
        sp.resize(960, 720);
        for (ThemeMode mode : {ThemeMode::Dark, ThemeMode::Light}) {
            theme.setThemeMode(mode);
            QCOMPARE(sp.currentGroup(), SettingsGroup::Hub);
            QVERIFY(!sp.isInSubPage());
            const QPixmap hubPix = sp.grab();
            QVERIFY(!hubPix.isNull() && hubPix.width() == 960 && hubPix.height() == 720);

            for (SettingsGroup g : {
                     SettingsGroup::Account,
                     SettingsGroup::Appearance,
                     SettingsGroup::Playback,
                     SettingsGroup::Lyrics,
                     SettingsGroup::DesktopLyrics,
                     SettingsGroup::Storage,
                     SettingsGroup::About}) {
                sp.openGroup(g);
                QCOMPARE(sp.currentGroup(), g);
                QVERIFY(sp.isInSubPage());
                if (g == SettingsGroup::About) {
                    const auto* version = sp.findChild<QLabel*>(QStringLiteral("aboutVersion"));
                    QVERIFY(version);
                    QString expected = QStringLiteral("v") + QCoreApplication::applicationVersion();
#ifdef ARRIS_LEGACY_WIN7
                    expected += QStringLiteral(" · Legacy · Windows 7 SP1 x64");
#endif
                    QCOMPARE(version->text(), expected);
                    QVERIFY(sp.findChild<QWidget*>(QStringLiteral("aboutCheckUpdateRow")));
                }
                const QPixmap subPix = sp.grab();
                QVERIFY(!subPix.isNull() && subPix.width() == 960 && subPix.height() == 720);
                sp.goBack();
                QCOMPARE(sp.currentGroup(), SettingsGroup::Hub);
            }
        }

        TogetherPage tp(&theme, &client, &settings);
        tp.resize(960, 720);
        for (ThemeMode mode : {ThemeMode::Dark, ThemeMode::Light}) {
            theme.setThemeMode(mode);
            const QPixmap relayPix = tp.grab();
            QVERIFY(!relayPix.isNull() && relayPix.width() == 960 && relayPix.height() == 720);

            if (auto* tabs = tp.findChild<ArrisSegmentedTabs*>()) {
                tabs->setCurrentIndex(1, true);
                const QPixmap lanPix = tp.grab();
                QVERIFY(!lanPix.isNull() && lanPix.width() == 960 && lanPix.height() == 720);
                tabs->setCurrentIndex(0, true);
            }
        }
    }

    void playlistCardContextMenuSignalAndActions() {
        ThemeManager theme;
        theme.setThemeMode(ThemeMode::Dark);

        Playlist remotePl;
        remotePl.key = PlaylistKey{MusicSource::Netease, "123456", "test"};
        remotePl.name = "Remote Test Playlist";
        remotePl.trackCount = 42;

        PlaylistCardWidget card(remotePl, &theme, PlaylistCardWidget::Mode::Card, 152);
        bool signaled = false;
        Playlist receivedPl;
        QObject::connect(&card, &PlaylistCardWidget::contextMenuRequested, this,
                         [&](const Playlist& p, const QPoint&) {
                             signaled = true;
                             receivedPl = p;
                         });

        QContextMenuEvent ev(QContextMenuEvent::Mouse, QPoint(20, 20), QPoint(100, 100));
        QCoreApplication::sendEvent(&card, &ev);
        QVERIFY(signaled);
        QCOMPARE(receivedPl.nameQ(), remotePl.nameQ());

        QWidget host;
        PlaylistContextMenuActions remoteActions;
        remoteActions.playNow = [] {};
        remoteActions.openDetail = [] {};
        remoteActions.addToQueue = [] {};
        remoteActions.importToLibrary = [] {};
        remoteActions.saveAllSongs = [] {};
        showPlaylistContextMenu(&host, QPoint(10, 10), remotePl, &theme, remoteActions);
        auto* remoteMenu = host.findChild<QMenu*>();
        QVERIFY(remoteMenu != nullptr);
        QStringList remoteTexts;
        for (QAction* act : remoteMenu->actions()) {
            if (!act->isSeparator()) remoteTexts.push_back(act->text());
        }
        QVERIFY(remoteTexts.contains(QStringLiteral("导入到本地音乐库")));
        QVERIFY(remoteTexts.contains(QStringLiteral("收藏全部歌曲到「喜欢」")));
        QVERIFY(remoteTexts.contains(QStringLiteral("复制歌单名称与链接")));
        remoteMenu->close();

        Playlist localPl;
        localPl.key = LocalPlaylistSync::localOnlyKey("local:abc");
        localPl.name = "Local Test Playlist";
        localPl.trackCount = 3;
        QWidget localHost;
        PlaylistContextMenuActions localActions;
        localActions.playNow = [] {};
        localActions.openDetail = [] {};
        localActions.addToQueue = [] {};
        localActions.duplicatePlaylist = [] {};
        localActions.saveAllSongs = [] {};
        localActions.renamePlaylist = [] {};
        localActions.deletePlaylist = [] {};
        showPlaylistContextMenu(&localHost, QPoint(10, 10), localPl, &theme, localActions);
        auto* localMenu = localHost.findChild<QMenu*>();
        QVERIFY(localMenu != nullptr);
        QStringList localTexts;
        for (QAction* act : localMenu->actions()) {
            if (!act->isSeparator()) localTexts.push_back(act->text());
        }
        QVERIFY(localTexts.contains(QStringLiteral("复制歌单")));
        QVERIFY(localTexts.contains(QStringLiteral("重命名歌单")));
        QVERIFY(localTexts.contains(QStringLiteral("删除歌单")));
        localMenu->close();
    }

    void singleInstanceGuardBlocksDuplicateAndForwardsActivation() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString serverName = SingleInstanceGuard::serverNameForConfigDir(tmp.path());
        const QString lockPath = tmp.path() + QStringLiteral("/arris-desktop.lock");

        {
            SingleInstanceGuard primary(serverName, lockPath);
            QVERIFY(primary.tryAcquirePrimary());

            QStringList receivedPaths;
            int receivedCount = 0;
            QObject::connect(&primary, &SingleInstanceGuard::activationRequested, this,
                             [&](const QStringList& paths) {
                                 receivedPaths = paths;
                                 ++receivedCount;
                             });

            SingleInstanceGuard secondary(serverName, lockPath);
            QVERIFY(!secondary.tryAcquirePrimary());

            std::atomic<bool> notified{false};
            std::thread worker([&]() {
                notified.store(secondary.notifyPrimary({QStringLiteral("/tmp/test.flac")}));
            });

            QTRY_COMPARE(receivedCount, 1);
            worker.join();
            QVERIFY(notified.load());
            QCOMPARE(receivedPaths, QStringList{QStringLiteral("/tmp/test.flac")});
        }

        SingleInstanceGuard reacquired(serverName, lockPath);
        QVERIFY(reacquired.tryAcquirePrimary());
    }

    void homePageUsesFixedGridsWithoutHorizontalScrollers() {
        ThemeManager theme;
        theme.setThemeMode(ThemeMode::Dark);
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        ArtworkCache art(tmp.path() + QStringLiteral("/art"));

        HomePage home(&theme);
        home.setArtworkCache(&art);

        HomeFeed feed;
        for (int i = 1; i <= 12; ++i) {
            SongItem d;
            d.id = 500 + i;
            d.name = "Daily Song " + std::to_string(i);
            d.source = "netease";
            d.durationMs = 190'000;
            d.artists.push_back(ArtistItem{i, "Daily Artist " + std::to_string(i), std::nullopt});
            feed.dailySongs.push_back(std::move(d));
        }
        for (int i = 1; i <= 14; ++i) {
            Playlist pl;
            pl.key = PlaylistKey{MusicSource::Netease, std::to_string(1000 + i), "rec"};
            pl.name = "Recommended Playlist " + std::to_string(i);
            pl.trackCount = 20 + i;
            feed.recommendedPlaylists.push_back(std::move(pl));
        }
        for (int i = 1; i <= 4; ++i) {
            Playlist chart;
            chart.key = PlaylistKey{MusicSource::Netease, std::to_string(2000 + i), "chart"};
            chart.name = "Chart " + std::to_string(i);
            chart.trackCount = 100;
            feed.toplists.push_back(std::move(chart));
        }
        for (int i = 1; i <= 15; ++i) {
            SongItem s;
            s.id = 3000 + i;
            s.name = "New Song " + std::to_string(i);
            s.source = "netease";
            s.durationMs = 200'000;
            s.artists.push_back(ArtistItem{i, "Artist " + std::to_string(i), std::nullopt});
            feed.newSongs.push_back(std::move(s));
        }

        home.setHomeFeed(feed);
        home.resize(1020, 640);
        home.show();
        QCoreApplication::processEvents();

        const auto scrollers = home.findChildren<QScrollArea*>();
        QCOMPARE(scrollers.size(), 1);
        QScrollArea* outer = scrollers.front();
        QCOMPARE(outer->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
        QVERIFY(outer->verticalScrollBar()->maximum() > 0);

        auto visibleCards = [&home]() {
            int n = 0;
            for (auto* c : home.findChildren<PlaylistCardWidget*>()) {
                if (c->isVisible()) ++n;
            }
            return n;
        };
        const int initialVisible = visibleCards();
        QCOMPARE(initialVisible, 12);

        QVERIFY(!home.findChildren<SongRowWidget*>().isEmpty());

        PlaylistCardWidget* card = home.findChild<PlaylistCardWidget*>();
        QVERIFY(card != nullptr);
        auto* cover = card->findChild<RoundedCoverWidget*>();
        QVERIFY(cover != nullptr);
        const QRect coverRect(cover->mapTo(card, QPoint(0, 0)), cover->size());
        for (QLabel* lbl : card->findChildren<QLabel*>()) {
            const QRect lblRect(lbl->mapTo(card, QPoint(0, 0)), lbl->size());
            QVERIFY2(lblRect.top() >= coverRect.bottom(),
                     qPrintable(QStringLiteral("label '%1' top=%2 overlaps cover bottom=%3")
                                    .arg(lbl->text()).arg(lblRect.top()).arg(coverRect.bottom())));
        }
        QWheelEvent ev(QPointF(20, 20), card->mapToGlobal(QPointF(20, 20)),
                       QPoint(0, 0), QPoint(0, -120),
                       Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        for (QWidget* w = card; w != nullptr; w = w->parentWidget()) {
            ev.setAccepted(true);
            const bool res = QApplication::sendEvent(w, &ev);
            if (res && ev.isAccepted()) break;
        }
        QVERIFY(outer->verticalScrollBar()->value() > 0);

        ArrisButton* toggleBtn = nullptr;
        for (auto* b : home.findChildren<ArrisButton*>()) {
            if (b->text() == QStringLiteral("展开全部")) {
                toggleBtn = b;
                break;
            }
        }
        QVERIFY(toggleBtn != nullptr);
        toggleBtn->click();
        QCoreApplication::processEvents();

        QCOMPARE(visibleCards(), 14);
        QCOMPARE(toggleBtn->text(), QStringLiteral("收起"));
    }

    void desktopLyricsRemembersPositionAndResetStaysVisible() {
        ThemeManager theme;
        theme.setThemeMode(ThemeMode::Dark);
        DesktopLyricsWindow w(&theme);

        int emittedX = -999;
        int emittedY = -999;
        int emittedW = -1;
        double emittedRx = -1.0;
        double emittedRy = -1.0;
        int emitCount = 0;
        QObject::connect(&w, &DesktopLyricsWindow::geometryPersisted, this,
                         [&](int x, int y, int width) {
                             emittedX = x;
                             emittedY = y;
                             emittedW = width;
                             ++emitCount;
                         });
        QObject::connect(&w, &DesktopLyricsWindow::placementPersisted, this,
                         [&](double rx, double ry, int, int, int, const QString&) {
                             emittedRx = rx;
                             emittedRy = ry;
                         });

        // (-1, -1) sentinel must place near bottom-center via normalized default ratios (0.50, 0.92)
        w.restoreGeometryOrCenter(-1, -1, 740);
        const QPoint centeredPos = w.pos();
        QVERIFY(centeredPos != QPoint(0, 0) || QGuiApplication::primaryScreen() == nullptr);
        QCOMPARE(w.width(), 740);
        QVERIFY(std::abs(w.ratioX() - 0.50) < 0.01);
        QVERIFY(std::abs(w.ratioY() - 0.92) < 0.01);
        if (QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect avail = scr->availableGeometry();
            QVERIFY(w.y() > avail.center().y());
        }

        // Move and resize to a custom position that fits inside the 800x600 offscreen screen
        w.show();
        w.move(100, 140);
        w.resize(620, w.height());
        w.persistGeometryNow();
        QVERIFY(emitCount >= 1);
        QCOMPARE(emittedX, 100);
        QCOMPARE(emittedY, 140);
        QCOMPARE(emittedW, 620);
        QVERIFY(emittedRx >= 0.0 && emittedRx <= 1.0);
        QVERIFY(emittedRy >= 0.0 && emittedRy <= 1.0);

        // Restoring strictly from normalized ratios reproduces the exact position without pixel coords
        w.hide();
        w.restorePlacementOrDefault(emittedRx, emittedRy, -1, -1, emittedW);
        w.show();
        QCoreApplication::processEvents();
        QCOMPARE(w.pos(), QPoint(100, 140));
        QCOMPARE(w.width(), 620);

        // Reset while visible must keep window visible and restore bottom-center default ratios
        const int beforeReset = emitCount;
        w.resetPosition();
        QCoreApplication::processEvents();
        QVERIFY(w.isVisible());
        QCOMPARE(w.width(), 740);
        QVERIFY(emitCount > beforeReset);
        QVERIFY(emittedX != -1 && emittedY != -1);
        QVERIFY(std::abs(emittedRx - 0.50) < 0.01);
        QVERIFY(std::abs(emittedRy - 0.92) < 0.01);
        if (QScreen* scr = QGuiApplication::primaryScreen()) {
            const QRect avail = scr->availableGeometry();
            QVERIFY(w.y() > avail.center().y());
        }

        // Verify symmetric 3-zone hover toolbar: [A− A+ 译] ... [Prev Play Next] ... [Lock Close]
        QEnterEvent enter(QPointF(w.width() * 0.5, w.height() * 0.5),
                          QPointF(w.width() * 0.5, w.height() * 0.5),
                          QPointF(w.x() + w.width() * 0.5, w.y() + w.height() * 0.5));
        QCoreApplication::sendEvent(&w, &enter);
        QCoreApplication::processEvents();

        auto* toolbar = w.findChild<QWidget*>(QStringLiteral("lyricsToolbar"));
        auto* fontDown = w.findChild<QWidget*>(QStringLiteral("lyricsFontDownBtn"));
        auto* fontUp = w.findChild<QWidget*>(QStringLiteral("lyricsFontUpBtn"));
        auto* transBtn = w.findChild<QWidget*>(QStringLiteral("lyricsTransBtn"));
        auto* prevBtn = w.findChild<QWidget*>(QStringLiteral("lyricsPrevBtn"));
        auto* playBtn = w.findChild<QWidget*>(QStringLiteral("lyricsPlayPauseBtn"));
        auto* nextBtn = w.findChild<QWidget*>(QStringLiteral("lyricsNextBtn"));
        auto* lockBtn = w.findChild<QWidget*>(QStringLiteral("lyricsLockBtn"));
        auto* closeBtn = w.findChild<QWidget*>(QStringLiteral("lyricsCloseBtn"));
        QVERIFY(toolbar && toolbar->isVisible());
        QVERIFY(fontDown && fontUp && transBtn && prevBtn && playBtn && nextBtn && lockBtn && closeBtn);

        auto xInWin = [&w](QWidget* child) { return child->mapTo(&w, QPoint(0, 0)).x(); };
        const int playCenter = xInWin(playBtn) + playBtn->width() / 2;
        QVERIFY(xInWin(fontDown) < xInWin(fontUp));
        QVERIFY(xInWin(fontUp) < xInWin(transBtn));
        QVERIFY(xInWin(transBtn) + transBtn->width() < xInWin(prevBtn));
        QVERIFY(xInWin(prevBtn) < xInWin(playBtn));
        QVERIFY(xInWin(playBtn) < xInWin(nextBtn));
        QVERIFY(xInWin(nextBtn) + nextBtn->width() < xInWin(lockBtn));
        QVERIFY(xInWin(lockBtn) < xInWin(closeBtn));
        QVERIFY2(std::abs(playCenter - w.width() / 2) <= 6,
                 qPrintable(QStringLiteral("playCenter=%1 width/2=%2").arg(playCenter).arg(w.width() / 2)));
    }

    void desktopLyricsLockUnlockCycleAndCornerHandle() {
        ThemeManager theme;
        theme.setThemeMode(ThemeMode::Dark);
        DesktopLyricsWindow w(&theme);
        w.restorePlacementOrDefault(-1.0, -1.0, 100, 140, 620);
        w.show();
        QCoreApplication::processEvents();
        QVERIFY(w.isVisible());
        QVERIFY(w.windowHandle() != nullptr);

        QWidget* handle = w.lockHandleWidget();
        QVERIFY(handle != nullptr);
        QVERIFY(!handle->isVisible());
#ifdef Q_OS_MACOS
        QVERIFY(w.testAttribute(Qt::WA_MacAlwaysShowToolWindow));
        QVERIFY(handle->testAttribute(Qt::WA_MacAlwaysShowToolWindow));
#endif
        QWindow* const originalWindow = w.windowHandle();
        const WId originalId = w.winId();

        int unlockEmitCount = 0;
        QObject::connect(&w, &DesktopLyricsWindow::lockToggled, this, [&](bool locked) {
            if (!locked) ++unlockEmitCount;
        });

        for (int cycle = 0; cycle < 3; ++cycle) {
            // Lock in-place: window stays visible and becomes click-through, handle appears at top-right
            w.setLocked(true);
            QCoreApplication::processEvents();
            QVERIFY(w.isVisible());
            QVERIFY(w.isLocked());
            QCOMPARE(w.windowHandle(), originalWindow);
            QCOMPARE(w.winId(), originalId);
            QVERIFY(w.testAttribute(Qt::WA_TransparentForMouseEvents));
            QVERIFY(w.windowHandle()->flags().testFlag(Qt::WindowTransparentForInput));
            QVERIFY(handle->isVisible());
            QVERIFY(!handle->testAttribute(Qt::WA_TransparentForMouseEvents));
            QVERIFY(!handle->windowHandle() ||
                    !handle->windowHandle()->flags().testFlag(Qt::WindowTransparentForInput));

            const QPoint offset = w.lockHandleOffset();
            QVERIFY(offset.x() > w.width() * 3 / 4);
            QVERIFY(offset.y() < 40);
            QCOMPARE(handle->pos(), w.pos() + offset);

            // Unlock via clicking handle on cycles 0 and 2, via setLocked(false) on cycle 1
            const int beforeUnlockEmit = unlockEmitCount;
            if (cycle == 1) {
                w.setLocked(false);
            } else {
                const QPointF localPt(handle->width() * 0.5, handle->height() * 0.5);
                const QPointF globalPt = handle->mapToGlobal(localPt);
                QMouseEvent press(QEvent::MouseButtonPress, localPt, globalPt,
                                  Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(handle, &press);
                QMouseEvent release(QEvent::MouseButtonRelease, localPt, globalPt,
                                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(handle, &release);
            }
            QCoreApplication::processEvents();

            QCOMPARE(unlockEmitCount, beforeUnlockEmit + (cycle == 1 ? 0 : 1));
            QVERIFY(!w.isLocked());
            QCOMPARE(w.windowHandle(), originalWindow);
            QCOMPARE(w.winId(), originalId);
            QVERIFY(w.isVisible());
            QVERIFY(!w.testAttribute(Qt::WA_TransparentForMouseEvents));
            QVERIFY(!w.windowHandle()->flags().testFlag(Qt::WindowTransparentForInput));
            QVERIFY(!handle->isVisible());

            // Qt 6.8 shares mouse point data across events. Send each event before
            // constructing the next one so the press keeps its original position.
            const QPoint beforeDrag = w.pos();
            const QPointF center(w.width() * 0.5, w.height() * 0.5);
            const QPointF globalStart = w.mapToGlobal(center);
            const QPointF globalEnd = globalStart + QPointF(45.0, -25.0);
            QMouseEvent dragPress(QEvent::MouseButtonPress, center, globalStart,
                                  Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&w, &dragPress);
            QMouseEvent dragMove(QEvent::MouseMove, center + QPointF(45.0, -25.0), globalEnd,
                                 Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&w, &dragMove);
            QMouseEvent dragRelease(QEvent::MouseButtonRelease, center + QPointF(45.0, -25.0), globalEnd,
                                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&w, &dragRelease);
            QCoreApplication::processEvents();
            QCOMPARE(w.pos(), beforeDrag + QPoint(45, -25));
        }

        // Hiding while locked hides handle; showing again restores handle
        w.setLocked(true);
        QCoreApplication::processEvents();
        QVERIFY(handle->isVisible());
        w.move(85, 105);
        w.resize(580, w.height());
        QCoreApplication::processEvents();
        QCOMPARE(handle->pos(), w.pos() + w.lockHandleOffset());
        w.hide();
        QCoreApplication::processEvents();
        QVERIFY(!handle->isVisible());
        w.show();
        QCoreApplication::processEvents();
        QVERIFY(handle->isVisible());
        QCOMPARE(handle->pos(), w.pos() + w.lockHandleOffset());
        w.close();
        QCoreApplication::processEvents();
        QVERIFY(!handle->isVisible());

        // Settings may request click-through before the native window exists.
        DesktopLyricsWindow restored(&theme);
        restored.setLocked(true);
        QVERIFY(!restored.lockHandleWidget()->isVisible());
        restored.show();
        QCoreApplication::processEvents();
        QVERIFY(restored.lockHandleWidget()->isVisible());
        QVERIFY(restored.windowHandle()->flags().testFlag(Qt::WindowTransparentForInput));
        restored.setLocked(false);
        QVERIFY(!restored.lockHandleWidget()->isVisible());
        QVERIFY(!restored.windowHandle()->flags().testFlag(Qt::WindowTransparentForInput));
    }

    void portableUpdateOpensFolderAndClosingCancelsDownload() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        ThemeManager theme;
        const QString dir = tmp.filePath(QStringLiteral("下载 100% #1"));
        test::UpdaterNetwork network;
        DesktopUpdater updater(nullptr, "1.0.0", dir, nullptr, &network);
        DesktopUpdateInfo info;
        info.version = "1.0.1";
        info.assets = {test::updateAsset("Arris-Windows-x64.zip", "standard"),
                       test::updateAsset("Arris-Legacy-Win7-x64.zip", "legacy")};
        UpdateFolderRecorder recorder;
        QDesktopServices::setUrlHandler("file", &recorder, "open");
        const auto reset = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
        for (bool legacy : {false, true}) {
            UpdateDialog::PlatformOverride env;
            env.isWindows = true;
            env.isLegacyWin7 = legacy;
            env.winMode = WindowsInstallMode::Portable;
            const auto& asset = info.assets[legacy ? 1 : 0];
            network.responses.enqueue({legacy ? "legacy" : "standard"});
            UpdateDialog dialog(&updater, info, &theme, env);
            QSignalSpy quitting(&dialog, &UpdateDialog::quitForUpdateRequested);
            auto* button = dialog.findChild<QPushButton*>("updateDialogPrimaryBtn");
            QVERIFY(button);
            const auto before = recorder.opened.size();
            button->click();
            QTRY_COMPARE(recorder.opened.size(), before + 1);
            QCOMPARE(recorder.opened.last(), QUrl::fromLocalFile(dir));
            QCOMPARE(DesktopUpdater::sha256File(QDir(dir).filePath(asset.name)), asset.sha256);
            QCOMPARE(quitting.size(), 0);
            dialog.close();

            network.responses.enqueue({"a", 200, true});
            UpdateDialog cancelled(&updater, info, &theme, env);
            cancelled.show();
            auto* start = cancelled.findChild<QPushButton*>("updateDialogPrimaryBtn");
            QVERIFY(start);
            start->click();
            QVERIFY(updater.isDownloading());
            QTest::keyClick(&cancelled, Qt::Key_Escape);
            QVERIFY(!updater.isDownloading());
            QCOMPARE(recorder.opened.size(), before + 1);
        }
    }

    void updateDialogRendersOffscreen() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        ThemeManager theme;
        SettingsStore settings(tmp.path() + QStringLiteral("/settings.json"));
        DesktopUpdater updater(&settings, QStringLiteral("1.0.0"), tmp.path());

        DesktopUpdateInfo info;
        info.tag = QStringLiteral("desktop-v1.0.1");
        info.version = QStringLiteral("1.0.1");
        info.publishedAt = QStringLiteral("2026-12-31T00:00:00Z");
        info.pageUrl = QStringLiteral("https://arris.de5.net/#download");
        info.body = QStringLiteral("新增应用内更新器，支持 Windows 一键更新与 Linux 命令引导。");
        info.assets.push_back({
            QStringLiteral("Arris-Setup-x64.exe"),
            QStringLiteral("win-setup"),
            QStringLiteral("https://arris.de5.net/get/Arris-Setup-x64.exe?tag=desktop-v1.0.1"),
            QStringLiteral("https://github.com/yaxiaiyuting/Arris/releases/download/desktop-v1.0.1/Arris-Setup-x64.exe"),
            QString(64, QLatin1Char('a')),
            101775405,
        });

        for (ThemeMode mode : {ThemeMode::Dark, ThemeMode::Light}) {
            theme.setThemeMode(mode);
            UpdateDialog::PlatformOverride winOv;
            winOv.isWindows = true;
            winOv.winMode = WindowsInstallMode::Installer;
            UpdateDialog winDlg(&updater, info, &theme, winOv);
            winDlg.resize(560, 500);
            const QPixmap wp = winDlg.grab();
            QVERIFY(!wp.isNull() && wp.width() == 560 && wp.height() == 500);

            UpdateDialog::PlatformOverride linuxOv;
            linuxOv.isWindows = false;
            linuxOv.linuxDistro = LinuxDistroFamily::Arch;
            UpdateDialog linuxDlg(&updater, info, &theme, linuxOv);
            linuxDlg.resize(560, 500);
            const QPixmap lp = linuxDlg.grab();
            QVERIFY(!lp.isNull() && lp.width() == 560 && lp.height() == 500);
        }
    }
};

QTEST_MAIN(UiSmokeTest)
#include "test_ui_smoke.moc"
