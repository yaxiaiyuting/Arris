#include "ui/MainWindow.hpp"

#include "core/CredentialStore.hpp"
#include "core/LocalScanner.hpp"
#include "ui/UpdateDialog.hpp"
#include "ui/pages/DetailPages.hpp"
#include "ui/pages/HomePage.hpp"
#include "ui/pages/LibraryPage.hpp"
#include "ui/pages/LocalPlaylistDetailPage.hpp"
#include "ui/pages/SearchPage.hpp"
#include "ui/pages/SettingsPage.hpp"
#include "ui/pages/StatsPage.hpp"
#include "ui/pages/TogetherPage.hpp"
#include "ui/player/DesktopLyricsWindow.hpp"
#include "ui/player/EqualizerDialog.hpp"
#include "ui/player/LyricsCanvasWidget.hpp"
#include "ui/player/MiniPlayerTray.hpp"
#include "ui/player/NowPlayingView.hpp"
#include "ui/player/QueuePanel.hpp"
#include "ui/player/RecognizeDialog.hpp"
#include "ui/widgets/ArrisWidgets.hpp"
#include "ui/widgets/MetroSidebar.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPropertyAnimation>
#include <QRadialGradient>
#include <QSet>
#include <QShortcut>
#include <QSlider>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>

namespace arris {

namespace {

QString generateDemoCoverFile(const QString& dir,
                              const QString& fileName,
                              const QColor& c1,
                              const QColor& c2,
                              const QColor& accent,
                              const QString& variant) {
    QDir().mkpath(dir);
    const QString path = dir + QLatin1Char('/') + fileName;
    QImage img(512, 512, QImage::Format_RGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);

    QLinearGradient bg(0, 0, 512, 512);
    bg.setColorAt(0.0, c1);
    bg.setColorAt(1.0, c2);
    p.fillRect(img.rect(), bg);

    if (variant == QLatin1String("pine")) {
        QRadialGradient moon(QPointF(348, 152), 180);
        moon.setColorAt(0.0, ThemeManager::withAlpha(accent, 0.72));
        moon.setColorAt(0.45, ThemeManager::withAlpha(accent, 0.18));
        moon.setColorAt(1.0, Qt::transparent);
        p.fillRect(img.rect(), moon);

        p.setPen(Qt::NoPen);
        p.setBrush(ThemeManager::withAlpha(QColor(0xE8, 0xFB, 0xF1), 0.90));
        p.drawEllipse(QPointF(348, 152), 48, 48);

        QPainterPath hill1;
        hill1.moveTo(0, 340);
        hill1.cubicTo(140, 270, 280, 380, 512, 300);
        hill1.lineTo(512, 512);
        hill1.lineTo(0, 512);
        hill1.closeSubpath();
        p.setBrush(ThemeManager::withAlpha(QColor(0x0B, 0x26, 0x22), 0.78));
        p.drawPath(hill1);

        QPainterPath hill2;
        hill2.moveTo(0, 396);
        hill2.cubicTo(180, 346, 360, 446, 512, 372);
        hill2.lineTo(512, 512);
        hill2.lineTo(0, 512);
        hill2.closeSubpath();
        p.setBrush(QColor(0x07, 0x18, 0x16));
        p.drawPath(hill2);
    } else if (variant == QLatin1String("amber")) {
        QRadialGradient sun(QPointF(256, 260), 250);
        sun.setColorAt(0.0, ThemeManager::withAlpha(accent, 0.65));
        sun.setColorAt(0.5, ThemeManager::withAlpha(accent, 0.22));
        sun.setColorAt(1.0, Qt::transparent);
        p.fillRect(img.rect(), sun);

        QLinearGradient orb(150, 140, 360, 360);
        orb.setColorAt(0.0, QColor(0xFF, 0xD9, 0x9C));
        orb.setColorAt(1.0, QColor(0xE8, 0x7A, 0x3D));
        p.setPen(Qt::NoPen);
        p.setBrush(orb);
        p.drawEllipse(QPointF(256, 248), 116, 116);

        p.setBrush(ThemeManager::withAlpha(QColor(0x18, 0x11, 0x18), 0.90));
        p.drawRect(0, 326, 512, 186);
        for (int i = 0; i < 6; ++i) {
            const double y = 342 + i * 18;
            const double w = 180 - i * 24;
            p.setBrush(ThemeManager::withAlpha(QColor(0xFF, 0xC8, 0x82), 0.34 - i * 0.045));
            p.drawRoundedRect(QRectF(256 - w * 0.5, y, w, 5), 2.5, 2.5);
        }
    } else if (variant == QLatin1String("violet")) {
        QRadialGradient neb(QPointF(190, 180), 300);
        neb.setColorAt(0.0, ThemeManager::withAlpha(accent, 0.55));
        neb.setColorAt(1.0, Qt::transparent);
        p.fillRect(img.rect(), neb);

        p.setBrush(Qt::NoBrush);
        for (int i = 1; i <= 7; ++i) {
            p.setPen(QPen(ThemeManager::withAlpha(QColor(0xE4, 0xD7, 0xFF), 0.14 + (i % 2) * 0.10), i == 3 ? 2.5 : 1.3));
            p.drawEllipse(QPointF(256, 256), 52 + i * 28, 52 + i * 28);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xF1, 0xE6, 0xFF));
        p.drawEllipse(QPointF(346, 166), 12, 12);
        p.setBrush(QColor(0xC4, 0xB0, 0xEF));
        p.drawEllipse(QPointF(164, 344), 19, 19);
    } else {
        QRadialGradient glow(QPointF(380, 120), 320);
        glow.setColorAt(0.0, ThemeManager::withAlpha(accent, 0.62));
        glow.setColorAt(1.0, Qt::transparent);
        p.fillRect(img.rect(), glow);

        p.setPen(Qt::NoPen);
        for (int i = 0; i < 8; ++i) {
            const double y = 180 + i * 42;
            const QColor band = ThemeManager::lerpColor(QColor(0x74, 0xB9, 0xDA), QColor(0x0B, 0x20, 0x30), i / 7.0);
            p.setBrush(ThemeManager::withAlpha(band, 0.65));
            QPainterPath wave;
            wave.moveTo(0, y);
            wave.cubicTo(160, y - 28 + (i % 2) * 18, 340, y + 26 - (i % 2) * 18, 512, y - 8);
            wave.lineTo(512, 512);
            wave.lineTo(0, 512);
            wave.closeSubpath();
            p.drawPath(wave);
        }
    }

    p.end();
    img.save(path, "PNG");
    return QUrl::fromLocalFile(path).toString();
}

} // namespace

MainWindow::MainWindow(const AppContext& ctx, QWidget* parent)
    : QMainWindow(parent),
      m_ctx(ctx),
      m_scanCancelFlag(std::make_shared<std::atomic<bool>>(false)) {
    setWindowTitle(QStringLiteral("Arris"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/tux-launcher.svg")));
    setAcceptDrops(true);
    setMinimumSize(820, 560);

    if (m_ctx.settings) {
        const auto& s = m_ctx.settings->settings();
        resize(std::max(820, s.windowWidth), std::max(560, s.windowHeight));
        if (m_ctx.theme) {
            m_ctx.theme->setThemeMode(static_cast<ThemeMode>(std::clamp(s.themeMode, 0, 2)));
            m_ctx.theme->setAccentIndex(s.accentIndex);
            m_ctx.theme->setAccentSource(static_cast<AccentSource>(std::clamp(s.accentSource, 0, 2)));
        }
    } else {
        resize(1280, 820);
    }

    buildUi();
    loadCredentials();
    applySettingsToServices();
#ifndef Q_OS_MACOS
    m_updater = std::make_unique<DesktopUpdater>(
        m_ctx.settings,
        QCoreApplication::applicationVersion(),
        SettingsStore::cacheDir() + QStringLiteral("/updates"),
        this);
#endif
    wireSignals();
    setupShortcuts();
    if (m_ctx.enableTray) setupTray();

    m_qrPollTimer.setInterval(2000);
    connect(&m_qrPollTimer, &QTimer::timeout, this, &MainWindow::pollActiveQr);

    m_toastTimer.setSingleShot(true);
    m_toastTimer.setInterval(3200);
    connect(&m_toastTimer, &QTimer::timeout, this, [this]() {
        if (m_toastLabel) m_toastLabel->hide();
    });

    m_resizeSaveTimer.setSingleShot(true);
    m_resizeSaveTimer.setInterval(450);
    connect(&m_resizeSaveTimer, &QTimer::timeout, this, [this]() {
        if (m_ctx.settings && !m_capturingScreenshots) {
            auto s = m_ctx.settings->settings();
            s.windowWidth = width();
            s.windowHeight = height();
            m_ctx.settings->setSettings(s, false);
        }
    });
}

MainWindow::~MainWindow() {
    if (m_scanCancelFlag) m_scanCancelFlag->store(true, std::memory_order_relaxed);
    cancelQrLogin();
    if (m_recognizeDialog) {
        m_recognizeDialog->close();
        delete m_recognizeDialog;
    }
    if (m_desktopLyrics) {
        m_desktopLyrics->hide();
        delete m_desktopLyrics;
        m_desktopLyrics = nullptr;
    }
    if (m_tray) {
        m_tray->hide();
    }
}

void MainWindow::buildUi() {
    m_backdrop = new ArrisWindowBackdrop(m_ctx.theme, this);
    setCentralWidget(m_backdrop);

    auto* root = new QVBoxLayout(m_backdrop);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* midRow = new QHBoxLayout();
    midRow->setContentsMargins(0, 0, 0, 0);
    midRow->setSpacing(0);

    m_sidebar = new MetroSidebar(m_ctx.theme, m_backdrop);
    midRow->addWidget(m_sidebar);

    m_pageStack = new QStackedWidget(m_backdrop);
    m_homePage = new HomePage(m_ctx.theme, m_pageStack);
    m_homePage->setArtworkCache(m_ctx.artwork);

    m_libraryPage = new LibraryPage(m_ctx.theme,
                                    m_ctx.localPlaylists,
                                    m_ctx.localLibrary,
                                    m_ctx.savedSongs,
                                    m_ctx.offline,
                                    m_ctx.artwork,
                                    m_ctx.settings,
                                    m_pageStack);

    m_searchPage = new SearchPage(m_ctx.theme, m_pageStack);
    m_searchPage->setArtworkCache(m_ctx.artwork);
    m_searchPage->setHistoryStore(m_ctx.searchHistory);

    m_statsPage = new StatsPage(m_ctx.theme, m_ctx.stats, m_pageStack);
    m_togetherPage = new TogetherPage(m_ctx.theme, m_ctx.together, m_ctx.settings, m_pageStack);
    m_settingsPage = new SettingsPage(m_ctx.theme, m_ctx.settings, m_ctx.offline, m_ctx.artwork, m_pageStack);

    m_playlistDetail = new PlaylistDetailPage(m_ctx.theme, m_pageStack);
    m_playlistDetail->setArtworkCache(m_ctx.artwork);

    m_albumDetail = new AlbumDetailPage(m_ctx.theme, m_pageStack);
    m_albumDetail->setArtworkCache(m_ctx.artwork);

    m_artistDetail = new ArtistDetailPage(m_ctx.theme, m_pageStack);
    m_artistDetail->setArtworkCache(m_ctx.artwork);

    m_localPlaylistDetail = new LocalPlaylistDetailPage(m_ctx.theme, m_ctx.localPlaylists, m_ctx.artwork, m_pageStack);

    // Order matches MetroSidebar 0..5
    m_pageStack->addWidget(m_homePage);
    m_pageStack->addWidget(m_libraryPage);
    m_pageStack->addWidget(m_searchPage);
    m_pageStack->addWidget(m_statsPage);
    m_pageStack->addWidget(m_togetherPage);
    m_pageStack->addWidget(m_settingsPage);
    // Detail pages
    m_pageStack->addWidget(m_playlistDetail);
    m_pageStack->addWidget(m_albumDetail);
    m_pageStack->addWidget(m_artistDetail);
    m_pageStack->addWidget(m_localPlaylistDetail);

    midRow->addWidget(m_pageStack, 1);
    root->addLayout(midRow, 1);

    m_miniTray = new MiniPlayerTray(m_ctx.theme, m_backdrop);
    root->addWidget(m_miniTray);

    // Full-window Now Playing overlay
    m_nowPlaying = new NowPlayingView(m_ctx.theme, m_backdrop);
    m_nowPlaying->hide();

    // Independent floating Desktop Lyrics window
    m_desktopLyrics = new DesktopLyricsWindow(m_ctx.theme, nullptr);
    if (m_ctx.settings) {
        const auto& s = m_ctx.settings->settings();
        m_desktopLyrics->restorePlacementOrDefault(s.desktopLyricsRatioX,
                                                   s.desktopLyricsRatioY,
                                                   s.desktopLyricsX,
                                                   s.desktopLyricsY,
                                                   s.desktopLyricsWidth,
                                                   s.desktopLyricsScreen);
    }

    // Floating toast label
    m_toastLabel = new QLabel(m_backdrop);
    m_toastLabel->setAlignment(Qt::AlignCenter);
    m_toastLabel->hide();

    switchTab(0);
}

void MainWindow::wireSignals() {
    // Sidebar
    connect(m_sidebar, &MetroSidebar::navigationRequested, this, &MainWindow::switchTab);
    connect(m_sidebar, &MetroSidebar::themeToggleRequested, this, [this]() {
        if (!m_ctx.theme) return;
        const ThemeMode next = m_ctx.theme->isDark() ? ThemeMode::Light : ThemeMode::Dark;
        m_ctx.theme->setThemeMode(next);
        if (m_ctx.settings) {
            auto s = m_ctx.settings->settings();
            s.themeMode = static_cast<int>(next);
            m_ctx.settings->setSettings(s);
        }
    });

    // Theme changes update toast style (preserving error styling without restarting timer)
    if (m_ctx.theme) {
        connect(m_ctx.theme, &ThemeManager::themeChanged, this, [this]() {
            if (m_toastLabel && m_toastLabel->isVisible()) {
                const auto& pal = m_ctx.theme->palette();
                const QColor bg = m_toastIsError ? QColor(0x8B, 0x26, 0x26) : pal.surfaceContainerHighest;
                const QColor fg = m_toastIsError ? Qt::white : pal.onSurface;
                m_toastLabel->setStyleSheet(QStringLiteral(
                    "QLabel { background: %1; color: %2; border: 1px solid %3; border-radius: 16px;"
                    " padding: 8px 18px; font-size: 13px; font-weight: 500; }")
                    .arg(bg.name(), fg.name(), m_toastIsError ? QStringLiteral("#EF4444") : pal.outlineVariant.name()));
            }
        });
    }

    // Settings persistence -> live services
    if (m_ctx.settings) {
        connect(m_ctx.settings, &SettingsStore::settingsChanged, this, &MainWindow::applySettingsToServices);
    }

    // HomePage
    connect(m_homePage, &HomePage::refreshRequested, this, &MainWindow::refreshHome);
    connect(m_homePage, &HomePage::playSongRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->playSong(s);
    });
    connect(m_homePage, &HomePage::playListRequested, this, [this](const std::vector<SongItem>& list, int idx) {
        if (m_ctx.playback) m_ctx.playback->playList(list, idx);
    });
    connect(m_homePage, &HomePage::insertNextRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->insertNext(s);
    });
    connect(m_homePage, &HomePage::songMoreRequested, this, &MainWindow::openSongContextMenu);
    connect(m_homePage, &HomePage::openPlaylistRequested, this, &MainWindow::openPlaylist);
    connect(m_homePage, &HomePage::playPlaylistRequested, this, &MainWindow::playPlaylist);
    connect(m_homePage, &HomePage::playlistMoreRequested, this, &MainWindow::openPlaylistContextMenu);
    connect(m_homePage, &HomePage::openDailyRequested, this, [this]() {
        m_playlistDetail->setDaily(m_cachedHomeFeed.dailySongs);
        pushDetailPage(m_playlistDetail);
    });
    connect(m_homePage, &HomePage::startFmRequested, this, [this]() {
        if (!m_ctx.providers || !m_ctx.playback) return;
        showToast(QStringLiteral("正在加载私人 FM…"));
        QPointer<MainWindow> self(this);
        m_ctx.providers->fetchPersonalFm([self](const std::vector<SongItem>& songs, const QString& err) {
            if (!self) return;
            if (!songs.empty()) {
                self->m_ctx.playback->playList(songs, 0, /*enterFm=*/true);
            } else {
                self->showToast(err.isEmpty() ? QStringLiteral("私人 FM 暂不可用（请先登录网易云）") : err, true);
            }
        });
    });

    // SearchPage (with live suggest & song recognition)
    connect(m_searchPage, &SearchPage::searchSubmitted, this, &MainWindow::performSearch);
    connect(m_searchPage, &SearchPage::suggestRequested, this, &MainWindow::requestSearchSuggestions);
    connect(m_searchPage, &SearchPage::recognizeRequested, this, &MainWindow::openRecognizeDialog);
    connect(m_searchPage, &SearchPage::playSongRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->playSong(s);
    });
    connect(m_searchPage, &SearchPage::playListRequested, this, [this](const std::vector<SongItem>& list, int idx) {
        if (m_ctx.playback) m_ctx.playback->playList(list, idx);
    });
    connect(m_searchPage, &SearchPage::insertNextRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->insertNext(s);
    });
    connect(m_searchPage, &SearchPage::songMoreRequested, this, &MainWindow::openSongContextMenu);
    connect(m_searchPage, &SearchPage::openAlbumRequested, this, &MainWindow::openAlbum);
    connect(m_searchPage, &SearchPage::openArtistRequested, this, &MainWindow::openArtist);

    // LibraryPage
    connect(m_libraryPage, &LibraryPage::playSongRequested, this,
            [this](const SongItem& s, const std::vector<SongItem>& ctxList) {
                if (!m_ctx.playback) return;
                if (!ctxList.empty()) {
                    int idx = 0;
                    for (size_t i = 0; i < ctxList.size(); ++i) {
                        if (ctxList[i].trackKey() == s.trackKey()) { idx = static_cast<int>(i); break; }
                    }
                    m_ctx.playback->playList(ctxList, idx);
                } else {
                    m_ctx.playback->playSong(s);
                }
            });
    connect(m_libraryPage, &LibraryPage::playNextRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->insertNext(s);
    });
    connect(m_libraryPage, &LibraryPage::songMoreRequested, this, &MainWindow::openSongContextMenu);
    connect(m_libraryPage, &LibraryPage::playlistOpened, this, &MainWindow::openPlaylist);
    connect(m_libraryPage, &LibraryPage::playlistPlayRequested, this, &MainWindow::playPlaylist);
    connect(m_libraryPage, &LibraryPage::playlistMoreRequested, this, &MainWindow::openPlaylistContextMenu);
    connect(m_libraryPage, &LibraryPage::playlistCreateRequested, this, [this](const QString& name) {
        if (m_ctx.localPlaylists) {
            m_ctx.localPlaylists->createPlaylist(name.toStdString());
            m_libraryPage->refresh();
            showToast(QStringLiteral("已创建歌单：%1").arg(name));
        }
    });
    connect(m_libraryPage, &LibraryPage::albumOpened, this, &MainWindow::openAlbum);
    connect(m_libraryPage, &LibraryPage::importFolderRequested, this, [this](const QString& folder) {
        if (m_ctx.settings) {
            auto s = m_ctx.settings->settings();
            if (!s.localMusicDirs.contains(folder)) {
                s.localMusicDirs.push_back(folder);
                m_ctx.settings->setSettings(s);
            }
        }
        scanLocalDirectories({folder});
    });
    connect(m_libraryPage, &LibraryPage::scanLocalRequested, this, [this]() {
        if (m_ctx.settings) scanLocalDirectories(m_ctx.settings->settings().localMusicDirs);
    });
    connect(m_libraryPage, &LibraryPage::openRecognizeRequested, this, &MainWindow::openRecognizeDialog);
    connect(m_libraryPage, &LibraryPage::openTogetherRequested, this, [this]() { switchTab(4); });
    connect(m_libraryPage, &LibraryPage::offlineTrackPlayRequested, this, [this](const SongItem& song, const QString&) {
        if (m_ctx.playback) m_ctx.playback->playSong(song);
    });
    connect(m_libraryPage, &LibraryPage::offlineTrackDeleteRequested, this, [this](const TrackKey& key) {
        if (m_ctx.offline) {
            m_ctx.offline->removeSong(key);
            showToast(QStringLiteral("已移除离线缓存"));
        }
    });
    connect(m_libraryPage, &LibraryPage::offlineClearRequested, this, [this]() {
        if (m_ctx.offline) {
            m_ctx.offline->clearAll();
            showToast(QStringLiteral("已清空全部离线缓存"));
        }
    });

    // LocalPlaylistDetailPage
    connect(m_localPlaylistDetail, &LocalPlaylistDetailPage::backRequested, this, &MainWindow::popDetailPage);
    connect(m_localPlaylistDetail, &LocalPlaylistDetailPage::playSongRequested, this,
            [this](const SongItem& s, const std::vector<SongItem>& ctxList) {
                if (!m_ctx.playback) return;
                int idx = 0;
                for (size_t i = 0; i < ctxList.size(); ++i) {
                    if (ctxList[i].trackKey() == s.trackKey()) { idx = static_cast<int>(i); break; }
                }
                m_ctx.playback->playList(ctxList, idx);
            });
    connect(m_localPlaylistDetail, &LocalPlaylistDetailPage::playNextRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->insertNext(s);
    });
    connect(m_localPlaylistDetail, &LocalPlaylistDetailPage::songMoreRequested, this, &MainWindow::openSongContextMenu);
    connect(m_localPlaylistDetail, &LocalPlaylistDetailPage::addSongsRequested, this, &MainWindow::openAddSongsToPlaylistDialog);
    connect(m_localPlaylistDetail, &LocalPlaylistDetailPage::playlistMutated, this, [this](const PlaylistKey&) {
        m_libraryPage->refresh();
    });
    connect(m_localPlaylistDetail, &LocalPlaylistDetailPage::playlistDeleted, this, [this](const PlaylistKey&) {
        m_libraryPage->refresh();
        popDetailPage();
    });

    // Detail pages
    connect(m_playlistDetail, &PlaylistDetailPage::backRequested, this, &MainWindow::popDetailPage);
    connect(m_playlistDetail, &PlaylistDetailPage::retryRequested, this, [this]() {
        if (m_playlistDetail->isDaily()) {
            refreshHome();
            m_playlistDetail->setDaily(m_cachedHomeFeed.dailySongs);
        } else {
            openPlaylist(m_lastOpenedPlaylist);
        }
    });
    connect(m_playlistDetail, &PlaylistDetailPage::playSongRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->playSong(s);
    });
    connect(m_playlistDetail, &PlaylistDetailPage::playListRequested, this, [this](const std::vector<SongItem>& l, int idx) {
        if (m_ctx.playback) m_ctx.playback->playList(l, idx);
    });
    connect(m_playlistDetail, &PlaylistDetailPage::insertNextRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->insertNext(s);
    });
    connect(m_playlistDetail, &PlaylistDetailPage::songMoreRequested, this, &MainWindow::openSongContextMenu);
    connect(m_playlistDetail, &PlaylistDetailPage::saveAsLocalRequested, this,
            [this](const Playlist& pl, const std::vector<SongItem>& songs) {
                if (!m_ctx.localPlaylists) return;
                const auto created = m_ctx.localPlaylists->createPlaylist(pl.name);
                m_ctx.localPlaylists->addTracks(created.key, songs);
                m_libraryPage->refresh();
                showToast(QStringLiteral("已保存到本地歌单：%1").arg(pl.nameQ()));
            });

    connect(m_albumDetail, &AlbumDetailPage::backRequested, this, &MainWindow::popDetailPage);
    connect(m_albumDetail, &AlbumDetailPage::retryRequested, this, [this]() { openAlbum(m_lastOpenedAlbum); });
    connect(m_albumDetail, &AlbumDetailPage::playSongRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->playSong(s);
    });
    connect(m_albumDetail, &AlbumDetailPage::playListRequested, this, [this](const std::vector<SongItem>& l, int idx) {
        if (m_ctx.playback) m_ctx.playback->playList(l, idx);
    });
    connect(m_albumDetail, &AlbumDetailPage::insertNextRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->insertNext(s);
    });
    connect(m_albumDetail, &AlbumDetailPage::songMoreRequested, this, &MainWindow::openSongContextMenu);
    connect(m_albumDetail, &AlbumDetailPage::openArtistRequested, this, &MainWindow::openArtist);

    connect(m_artistDetail, &ArtistDetailPage::backRequested, this, &MainWindow::popDetailPage);
    connect(m_artistDetail, &ArtistDetailPage::retryRequested, this, [this]() { openArtist(m_lastOpenedArtist); });
    connect(m_artistDetail, &ArtistDetailPage::playSongRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->playSong(s);
    });
    connect(m_artistDetail, &ArtistDetailPage::playListRequested, this, [this](const std::vector<SongItem>& l, int idx) {
        if (m_ctx.playback) m_ctx.playback->playList(l, idx);
    });
    connect(m_artistDetail, &ArtistDetailPage::insertNextRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->insertNext(s);
    });
    connect(m_artistDetail, &ArtistDetailPage::songMoreRequested, this, &MainWindow::openSongContextMenu);
    connect(m_artistDetail, &ArtistDetailPage::openAlbumRequested, this, &MainWindow::openAlbum);

    // SettingsPage
    connect(m_settingsPage, &SettingsPage::qrLoginRequested, this, &MainWindow::startQrLogin);
    connect(m_settingsPage, &SettingsPage::qrCancelRequested, this, [this](MusicSource) { cancelQrLogin(); });
    connect(m_settingsPage, &SettingsPage::cookieImportRequested, this, [this](MusicSource src, const QString& cookie) {
        if (src == MusicSource::Netease && m_ctx.netease) m_ctx.netease->setCookie(cookie);
        else if (src == MusicSource::QqMusic && m_ctx.qq) m_ctx.qq->setCookie(cookie);
        else if (src == MusicSource::Bilibili && m_ctx.bili) m_ctx.bili->setCookie(cookie);
        if (m_ctx.providers) m_ctx.providers->clearUrlCache();
        const bool saved = saveCredentials();
        verifyAccounts(src == MusicSource::Netease);
        showToast(saved ? QStringLiteral("已导入 Cookie，正在验证账号…")
                        : QStringLiteral("已导入 Cookie，但登录信息未能保存到本机"), !saved);
    });
    connect(m_settingsPage, &SettingsPage::logoutRequested, this, [this](MusicSource src) {
        if (src == MusicSource::Netease && m_ctx.netease) {
            m_ctx.netease->clearSession();
            m_ncmUid = 0;
            if (m_ctx.providers) m_ctx.providers->setNeteaseSessionValid(false);
        } else if (src == MusicSource::QqMusic && m_ctx.qq) {
            m_ctx.qq->clearSession();
        } else if (src == MusicSource::Bilibili && m_ctx.bili) {
            m_ctx.bili->clearSession();
        }
        if (m_ctx.providers) m_ctx.providers->clearUrlCache();
        const bool saved = saveCredentials();
        AccountProfile empty;
        empty.source = src;
        m_settingsPage->setAccountProfile(empty);
        if (src == MusicSource::Netease) refreshHome();
        showToast(saved ? QStringLiteral("已退出登录")
                        : QStringLiteral("已退出本次会话，但未能清除本机保存的登录信息"), !saved);
    });
    connect(m_settingsPage, &SettingsPage::qualityChanged, this, [this](const QString& level) {
        if (m_nowPlaying) m_nowPlaying->setPreferredQuality(level);
        if (m_ctx.playback) m_ctx.playback->setQuality(level);
    });
    connect(m_settingsPage, &SettingsPage::desktopLyricsSettingsChanged, this, &MainWindow::syncDesktopLyricsFromSettings);
    connect(m_settingsPage, &SettingsPage::resetDesktopLyricsPositionRequested, this, [this]() {
        if (m_desktopLyrics) {
            m_desktopLyrics->resetPosition();
            if (m_ctx.settings && m_ctx.settings->settings().desktopLyricsEnabled && !m_desktopLyrics->isVisible()) {
                m_desktopLyrics->show();
                m_desktopLyrics->raise();
            }
            showToast(QStringLiteral("已重置桌面歌词位置"));
        }
    });
    connect(m_settingsPage, &SettingsPage::openEqualizerRequested, this, &MainWindow::openEqualizerDialog);
    connect(m_settingsPage, &SettingsPage::openOfflineManagerRequested, this, [this]() {
        switchTab(1);
        m_libraryPage->setCurrentTab(3);
    });
    connect(m_settingsPage, &SettingsPage::scanLocalRequested, this, [this]() {
        if (m_ctx.settings) scanLocalDirectories(m_ctx.settings->settings().localMusicDirs);
    });
    connect(m_settingsPage, &SettingsPage::offlineCacheCleared, this, [this]() {
        showToast(QStringLiteral("已清空离线音频缓存"));
    });
    connect(m_settingsPage, &SettingsPage::artworkCacheCleared, this, [this]() {
        showToast(QStringLiteral("已清空封面缓存"));
    });
    connect(m_settingsPage, &SettingsPage::checkUpdateRequested, this, [this]() {
        if (!m_updater) return;
        if (const auto& avail = m_updater->availableUpdate(); avail.has_value()) {
            showUpdateDialog(*avail);
            return;
        }
        m_settingsPage->setUpdateStatus(QStringLiteral("正在检查更新…"), QStringLiteral("检查中"));
        m_updater->checkForUpdates(true);
    });

    if (m_updater) {
        connect(m_updater.get(), &DesktopUpdater::updateAvailable, this,
                [this](const DesktopUpdateInfo& info, bool) {
                    if (m_settingsPage) {
                        m_settingsPage->setUpdateStatus(
                            QStringLiteral("发现新版本 v%1").arg(info.version),
                            QStringLiteral("查看更新"),
                            true,
                            info.version);
                    }
                    showUpdateDialog(info);
                });
        connect(m_updater.get(), &DesktopUpdater::updateStateChanged, this, [this]() {
            if (!m_settingsPage || !m_updater) return;
            if (const auto& avail = m_updater->availableUpdate(); avail.has_value()) {
                m_settingsPage->setUpdateStatus(
                    QStringLiteral("发现新版本 v%1").arg(avail->version),
                    QStringLiteral("查看更新"),
                    true,
                    avail->version);
            }
        });
        connect(m_updater.get(), &DesktopUpdater::upToDate, this, [this](const QString& ver) {
            if (m_settingsPage) {
                m_settingsPage->setUpdateStatus(
                    QStringLiteral("当前已是最新版本 v%1").arg(ver),
                    QStringLiteral("检查"));
            }
            showToast(QStringLiteral("当前已是最新版本 v%1").arg(ver));
        });
        connect(m_updater.get(), &DesktopUpdater::checkFailed, this, [this](const QString& err) {
            if (m_settingsPage) {
                m_settingsPage->setUpdateStatus(
                    QStringLiteral("检查更新失败，请稍后重试"),
                    QStringLiteral("重试"));
            }
            showToast(QStringLiteral("检查更新失败：%1").arg(err), true);
        });
    }

    // MiniPlayerTray
    connect(m_miniTray, &MiniPlayerTray::expandRequested, this, &MainWindow::openNowPlaying);
    connect(m_miniTray, &MiniPlayerTray::queueToggleRequested, this, &MainWindow::toggleNowPlayingQueue);
    connect(m_miniTray, &MiniPlayerTray::equalizerRequested, this, &MainWindow::openEqualizerDialog);
    connect(m_miniTray, &MiniPlayerTray::desktopLyricsToggleRequested, this, [this]() {
        if (!m_ctx.settings) return;
        auto s = m_ctx.settings->settings();
        s.desktopLyricsEnabled = !s.desktopLyricsEnabled;
        m_ctx.settings->setSettings(s);
    });
    connect(m_miniTray, &MiniPlayerTray::togglePlayPauseRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->togglePlayPause();
    });
    connect(m_miniTray, &MiniPlayerTray::previousRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->previous();
    });
    connect(m_miniTray, &MiniPlayerTray::nextRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->next(false);
    });
    connect(m_miniTray, &MiniPlayerTray::seekRequested, this, [this](qint64 ms) {
        if (m_ctx.playback) m_ctx.playback->seekMs(ms);
    });
    connect(m_miniTray, &MiniPlayerTray::volumeChanged, this, [this](int pct) {
        if (m_ctx.playback) m_ctx.playback->setVolume(pct);
        m_nowPlaying->setVolume(pct);
    });
    connect(m_miniTray, &MiniPlayerTray::likeToggleRequested, this, [this]() {
        if (!m_ctx.playback || !m_ctx.savedSongs) return;
        if (const auto s = m_ctx.playback->currentSong()) {
            const bool liked = m_ctx.savedSongs->toggleLike(*s);
            updateLikeButtons(s);
            m_libraryPage->refresh();
            showToast(liked ? QStringLiteral("已加入喜欢") : QStringLiteral("已取消喜欢"));
        }
    });

    // DesktopLyricsWindow
    if (m_desktopLyrics) {
        connect(m_desktopLyrics, &DesktopLyricsWindow::togglePlayPauseRequested, this, [this]() {
            if (m_ctx.playback) m_ctx.playback->togglePlayPause();
        });
        connect(m_desktopLyrics, &DesktopLyricsWindow::previousRequested, this, [this]() {
            if (m_ctx.playback) m_ctx.playback->previous();
        });
        connect(m_desktopLyrics, &DesktopLyricsWindow::nextRequested, this, [this]() {
            if (m_ctx.playback) m_ctx.playback->next(false);
        });
        connect(m_desktopLyrics, &DesktopLyricsWindow::lockToggled, this, [this](bool locked) {
            if (m_ctx.settings) {
                auto s = m_ctx.settings->settings();
                s.desktopLyricsLocked = locked;
                m_ctx.settings->setSettings(s);
            }
            if (locked) {
                showToast(QStringLiteral("桌面歌词已锁定穿透（可在系统托盘或设置中解锁）"));
            }
        });
        connect(m_desktopLyrics, &DesktopLyricsWindow::fontSizeChanged, this, [this](int px) {
            if (m_ctx.settings) {
                auto s = m_ctx.settings->settings();
                s.desktopLyricsFontSize = px;
                m_ctx.settings->setSettings(s, false);
            }
        });
        connect(m_desktopLyrics, &DesktopLyricsWindow::showTranslationChanged, this, [this](bool show) {
            if (m_ctx.settings) {
                auto s = m_ctx.settings->settings();
                s.desktopLyricsShowTranslation = show;
                m_ctx.settings->setSettings(s);
            }
        });
        connect(m_desktopLyrics, &DesktopLyricsWindow::closedByUser, this, [this]() {
            if (m_ctx.settings) {
                auto s = m_ctx.settings->settings();
                s.desktopLyricsEnabled = false;
                m_ctx.settings->setSettings(s);
            }
        });
        connect(m_desktopLyrics, &DesktopLyricsWindow::placementPersisted, this,
                [this](double rx, double ry, int x, int y, int w, const QString& screen) {
                    if (m_ctx.settings && !m_capturingScreenshots) {
                        auto s = m_ctx.settings->settings();
                        s.desktopLyricsRatioX = rx;
                        s.desktopLyricsRatioY = ry;
                        s.desktopLyricsX = x;
                        s.desktopLyricsY = y;
                        s.desktopLyricsWidth = w;
                        s.desktopLyricsScreen = screen;
                        m_ctx.settings->setSettings(s, false);
                    }
                });
    }

    // NowPlayingView
    connect(m_nowPlaying, &NowPlayingView::dismissRequested, this, &MainWindow::closeNowPlaying);
    connect(m_nowPlaying, &NowPlayingView::togglePlayPauseRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->togglePlayPause();
    });
    connect(m_nowPlaying, &NowPlayingView::previousRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->previous();
    });
    connect(m_nowPlaying, &NowPlayingView::nextRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->next(false);
    });
    connect(m_nowPlaying, &NowPlayingView::seekRequested, this, [this](qint64 ms) {
        if (m_ctx.playback) m_ctx.playback->seekMs(ms);
    });
    connect(m_nowPlaying, &NowPlayingView::volumeChanged, this, [this](int pct) {
        if (m_ctx.playback) m_ctx.playback->setVolume(pct);
        m_miniTray->setVolume(pct);
    });
    connect(m_nowPlaying, &NowPlayingView::cycleModeRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->cycleQueueMode();
    });
    connect(m_nowPlaying, &NowPlayingView::qualitySelected, this, [this](const QString& level) {
        if (m_ctx.playback) m_ctx.playback->setQuality(level);
    });
    connect(m_nowPlaying, &NowPlayingView::equalizerRequested, this, &MainWindow::openEqualizerDialog);
    connect(m_nowPlaying, &NowPlayingView::likeToggleRequested, m_miniTray, &MiniPlayerTray::likeToggleRequested);

    // Lyrics canvas
    auto* lrc = m_nowPlaying->lyricsCanvas();
    connect(lrc, &LyricsCanvasWidget::seekRequested, this, [this](qint64 ms) {
        if (m_ctx.playback) m_ctx.playback->seekMs(ms);
    });
    connect(lrc, &LyricsCanvasWidget::fontScaleChanged, this, [this](double scale) {
        if (m_ctx.settings) {
            auto s = m_ctx.settings->settings();
            s.lyricFontScale = scale;
            m_ctx.settings->setSettings(s, false);
        }
    });
    connect(lrc, &LyricsCanvasWidget::translationToggled, this, [this](bool enabled) {
        if (m_ctx.settings) {
            auto s = m_ctx.settings->settings();
            s.showTranslation = enabled;
            m_ctx.settings->setSettings(s);
        }
    });
    connect(lrc, &LyricsCanvasWidget::romanizationToggled, this, [this](bool enabled) {
        if (m_ctx.settings) {
            auto s = m_ctx.settings->settings();
            s.showRomanization = enabled;
            m_ctx.settings->setSettings(s);
        }
    });

    // Queue panel (virtualized SongListView)
    auto* qp = m_nowPlaying->queuePanel();
    qp->setArtworkCache(m_ctx.artwork);
    connect(qp, &QueuePanel::playIndexRequested, this, [this](int idx) {
        if (m_ctx.playback) m_ctx.playback->playIndex(idx);
    });
    connect(qp, &QueuePanel::removeIndexRequested, this, [this](int idx) {
        if (m_ctx.playback) m_ctx.playback->removeFromQueue(idx);
    });
    connect(qp, &QueuePanel::moveRequested, this, [this](int from, int to) {
        if (m_ctx.playback) m_ctx.playback->moveInQueue(from, to);
    });
    connect(qp, &QueuePanel::cycleModeRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->cycleQueueMode();
    });
    connect(qp, &QueuePanel::clearRequested, this, [this]() {
        if (m_ctx.playback) m_ctx.playback->clearQueue();
    });
    connect(qp, &QueuePanel::saveAsPlaylistRequested, this, [this]() {
        if (!m_ctx.playback || !m_ctx.localPlaylists || m_ctx.playback->queue().empty()) return;
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("另存为本地歌单"),
                                                   QStringLiteral("歌单名称："), QLineEdit::Normal,
                                                   QStringLiteral("当前队列"), &ok);
        if (ok && !name.trimmed().isEmpty()) {
            const auto pl = m_ctx.localPlaylists->createPlaylist(name.trimmed().toStdString());
            m_ctx.localPlaylists->addTracks(pl.key, m_ctx.playback->queue().songs());
            m_libraryPage->refresh();
            showToast(QStringLiteral("已保存队列为歌单：%1").arg(name.trimmed()));
        }
    });

    // PlaybackController -> UI
    if (m_ctx.playback) {
        connect(m_ctx.playback, &PlaybackController::currentSongChanged, this, [this](const std::optional<SongItem>& song) {
            m_miniTray->setSong(song);
            m_nowPlaying->setSong(song);
            if (m_desktopLyrics) m_desktopLyrics->setSong(song);
            updateActiveCover(song);
            updateLikeButtons(song);
            const std::optional<TrackKey> key = song ? std::optional<TrackKey>(song->trackKey()) : std::nullopt;
            if (key) {
                m_libraryPage->setActiveSong(*key);
                m_localPlaylistDetail->setActiveSong(*key);
            }
            m_searchPage->setCurrentSong(key);
            m_playlistDetail->setCurrentSong(key);
            m_albumDetail->setCurrentSong(key);
            m_artistDetail->setCurrentSong(key);
        });
        connect(m_ctx.playback, &PlaybackController::queueChanged, this, [this]() {
            const auto& q = m_ctx.playback->queue();
            m_nowPlaying->setQueueMode(q.mode());
            m_nowPlaying->queuePanel()->setQueue(q.songs(), q.currentIndex(), q.mode());
        });
        connect(m_ctx.playback, &PlaybackController::currentIndexChanged, this, [this](int index) {
            m_nowPlaying->queuePanel()->setCurrentIndex(index);
        });
        connect(m_ctx.playback, &PlaybackController::queueModeChanged, this, [this](QueueMode mode) {
            m_nowPlaying->setQueueMode(mode);
            m_nowPlaying->queuePanel()->setQueueMode(mode);
        });
        connect(m_ctx.playback, &PlaybackController::lyricsChanged, this, [this](const LyricBundle& b) {
            m_nowPlaying->lyricsCanvas()->setLyricBundle(b);
            if (m_desktopLyrics) m_desktopLyrics->setLyricBundle(b);
        });
        connect(m_ctx.playback, &PlaybackController::activeLyricLineChanged, m_miniTray, &MiniPlayerTray::setLyricLine);
        connect(m_ctx.playback, &PlaybackController::playbackStateChanged, this, [this](PlaybackState st) {
            m_miniTray->setPlaybackState(st);
            m_nowPlaying->setPlaybackState(st);
            if (m_desktopLyrics) m_desktopLyrics->setPlaybackState(st);
            if (m_trayPlayPauseAction) {
                m_trayPlayPauseAction->setText(st == PlaybackState::Playing ? QStringLiteral("暂停")
                                                                            : QStringLiteral("播放"));
            }
        });
        connect(m_ctx.playback, &PlaybackController::positionChanged, this, [this](qint64 pos, qint64 dur) {
            m_miniTray->setPosition(pos, dur);
            m_nowPlaying->setPosition(pos, dur);
            m_nowPlaying->lyricsCanvas()->setPositionMs(pos);
            if (m_desktopLyrics) m_desktopLyrics->setPositionMs(pos);
        });
        connect(m_ctx.playback, &PlaybackController::urlInfoChanged, m_nowPlaying, &NowPlayingView::setUrlInfo);
        connect(m_ctx.playback, &PlaybackController::statusMessage, this, &MainWindow::showToast);
        connect(m_ctx.playback, &PlaybackController::togetherNextUpChanged, m_togetherPage, &TogetherPage::setNextUp);
        connect(m_ctx.playback, &PlaybackController::togetherStatusChanged, m_togetherPage, &TogetherPage::setSessionFeedback);
    }

    // Desktop window actions
    if (m_ctx.mediaControls) {
        connect(m_ctx.mediaControls, &MediaControls::raiseRequested, this, &MainWindow::bringToFront);
        connect(m_ctx.mediaControls, &MediaControls::quitRequested, this, &MainWindow::quitApplication);
    }
}

void MainWindow::setupShortcuts() {
    auto addSc = [this](const QKeySequence& seq, const std::function<void()>& fn) {
        auto* sc = new QShortcut(seq, this);
        connect(sc, &QShortcut::activated, this, fn);
    };

    addSc(QKeySequence(Qt::Key_Space), [this]() {
        auto* fw = QApplication::focusWidget();
        if (qobject_cast<QLineEdit*>(fw) ||
            qobject_cast<QTextEdit*>(fw) ||
            qobject_cast<QPlainTextEdit*>(fw) ||
            qobject_cast<QAbstractButton*>(fw) ||
            qobject_cast<QComboBox*>(fw) ||
            qobject_cast<QSlider*>(fw)) {
            return;
        }
        if (m_ctx.playback) m_ctx.playback->togglePlayPause();
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+K")), [this]() {
        closeNowPlaying();
        switchTab(2);
        m_searchPage->focusSearchField();
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+F")), [this]() {
        closeNowPlaying();
        switchTab(2);
        m_searchPage->focusSearchField();
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+Left")), [this]() { if (m_ctx.playback) m_ctx.playback->previous(); });
    addSc(QKeySequence(QStringLiteral("Ctrl+Right")), [this]() { if (m_ctx.playback) m_ctx.playback->next(false); });
    addSc(QKeySequence(QStringLiteral("Ctrl+Up")), [this]() {
        if (m_ctx.playback && m_ctx.settings) {
            const int v = std::min(100, m_ctx.settings->settings().volume + 5);
            m_ctx.playback->setVolume(v);
            m_miniTray->setVolume(v);
            m_nowPlaying->setVolume(v);
        }
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+Down")), [this]() {
        if (m_ctx.playback && m_ctx.settings) {
            const int v = std::max(0, m_ctx.settings->settings().volume - 5);
            m_ctx.playback->setVolume(v);
            m_miniTray->setVolume(v);
            m_nowPlaying->setVolume(v);
        }
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+L")), [this]() {
        if (m_nowPlayingOpen) closeNowPlaying();
        else openNowPlaying(true);
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+Q")), [this]() { toggleNowPlayingQueue(); });
    addSc(QKeySequence(QStringLiteral("Ctrl+Shift+Q")), [this]() { quitApplication(); });
    for (int i = 0; i < 6; ++i) {
        addSc(QKeySequence(QStringLiteral("Alt+%1").arg(i + 1)), [this, i]() {
            closeNowPlaying();
            switchTab(i);
        });
    }
    addSc(QKeySequence(Qt::Key_Escape), [this]() {
        if (m_nowPlayingOpen) closeNowPlaying();
        else if (!m_detailStack.empty()) popDetailPage();
        else if (m_activeTabIndex == 5 && m_settingsPage && m_settingsPage->isInSubPage()) m_settingsPage->goBack();
    });
}

void MainWindow::setupTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
    m_tray = new QSystemTrayIcon(QIcon(QStringLiteral(":/icons/tux-launcher.svg")), this);
    m_tray->setToolTip(QStringLiteral("Arris"));

    auto* menu = new QMenu(this);
    m_trayPlayPauseAction = menu->addAction(QStringLiteral("播放"), this, [this]() {
        if (m_ctx.playback) m_ctx.playback->togglePlayPause();
    });
    menu->addAction(QStringLiteral("上一首"), this, [this]() { if (m_ctx.playback) m_ctx.playback->previous(); });
    menu->addAction(QStringLiteral("下一首"), this, [this]() { if (m_ctx.playback) m_ctx.playback->next(false); });
    menu->addSeparator();
    m_trayDesktopLyricsAction = menu->addAction(QStringLiteral("显示桌面歌词"), this, [this]() {
        if (!m_ctx.settings) return;
        auto s = m_ctx.settings->settings();
        s.desktopLyricsEnabled = !s.desktopLyricsEnabled;
        m_ctx.settings->setSettings(s);
    });
    m_trayLockLyricsAction = menu->addAction(QStringLiteral("锁定桌面歌词"), this, [this]() {
        if (!m_ctx.settings) return;
        auto s = m_ctx.settings->settings();
        s.desktopLyricsLocked = !s.desktopLyricsLocked;
        m_ctx.settings->setSettings(s);
    });
#ifndef Q_OS_MACOS
    menu->addAction(QStringLiteral("听歌识曲"), this, &MainWindow::openRecognizeDialog);
#endif
    menu->addSeparator();
    menu->addAction(QStringLiteral("显示 Arris"), this, &MainWindow::bringToFront);
    QAction* quitAct = menu->addAction(QStringLiteral("退出"));
    connect(quitAct, &QAction::triggered, this, &MainWindow::quitApplication, Qt::QueuedConnection);

    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) {
            if (isVisible() && !isMinimized()) hide();
            else bringToFront();
        }
    });
    m_tray->show();
    syncDesktopLyricsFromSettings();
}

void MainWindow::bringToFront() {
    if (isMinimized()) {
        setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    }
    if (!isVisible()) {
        show();
    }
    raise();
    activateWindow();
}

void MainWindow::quitApplication() {
    if (m_quitting) return;
    m_quitting = true;

    if (m_scanCancelFlag) m_scanCancelFlag->store(true, std::memory_order_relaxed);
    cancelQrLogin();
    m_toastTimer.stop();
    if (m_resizeSaveTimer.isActive()) {
        m_resizeSaveTimer.stop();
        if (m_ctx.settings && !m_capturingScreenshots) {
            auto s = m_ctx.settings->settings();
            s.windowWidth = width();
            s.windowHeight = height();
            m_ctx.settings->setSettings(s, true);
        }
    }

    if (m_updater) {
        m_updater->cancelDownload();
    }
    if (m_updateDialog) {
        m_updateDialog->close();
    }
    if (m_recognizeDialog) {
        m_recognizeDialog->close();
    }
    if (m_desktopLyrics) {
        if (m_desktopLyrics->isVisible()) {
            m_desktopLyrics->persistGeometryNow();
        }
        m_desktopLyrics->hide();
        m_desktopLyrics->close();
    }
    for (QWidget* w : QApplication::topLevelWidgets()) {
        if (w && w != this) {
            w->close();
        }
    }
    if (m_ctx.together && m_ctx.together->isInRoom()) {
        m_ctx.together->leaveRoom();
    }
    if (m_ctx.playback) {
        m_ctx.playback->saveAndStopForExit();
    }
    if (m_ctx.settings) {
        m_ctx.settings->save();
    }
    if (m_ctx.stats) {
        m_ctx.stats->closeCurrentSession();
        m_ctx.stats->save();
    }
    if (m_ctx.audio) m_ctx.audio->shutdown();
    if (m_tray) {
        m_tray->hide();
    }
    QGuiApplication::setQuitOnLastWindowClosed(true);
    hide();
    QCoreApplication::quit();
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

void MainWindow::applySettingsToServices() {
    if (!m_ctx.settings) return;
    const auto& s = m_ctx.settings->settings();

    if (m_ctx.providers) {
        m_ctx.providers->setBilibiliEnabled(s.bilibiliEnabled);
        m_ctx.providers->setTtmlEnabled(s.ttmlEnabled);
        m_ctx.providers->setTtmlFirst(s.ttmlFirst);
        m_ctx.providers->setDirectCnConnection(s.bypassProxyForCnMusic);
        m_ctx.providers->setCrossSourceUnblock(s.crossSourceUnblock);
    }
    if (m_ctx.artwork) {
        m_ctx.artwork->setDirectCnConnection(s.bypassProxyForCnMusic);
    }
    if (auto* audio = m_ctx.audio) {
        audio->setGaplessEnabled(s.gaplessEnabled);
        audio->setDirectCnConnection(s.bypassProxyForCnMusic);
    }
    if (m_searchPage) m_searchPage->setBilibiliEnabled(s.bilibiliEnabled);
    if (m_miniTray) m_miniTray->setVolume(s.volume);
    if (m_nowPlaying) {
        m_nowPlaying->setVolume(s.volume);
        m_nowPlaying->setPreferredQuality(s.quality);
        auto* lrc = m_nowPlaying->lyricsCanvas();
        lrc->setShowTranslation(s.showTranslation);
        lrc->setShowRomanization(s.showRomanization);
        lrc->setFontScale(s.lyricFontScale);
        lrc->setWordAnimMode(s.lyricWordAnimMode);
    }
    if (m_ctx.offline) m_ctx.offline->setLimitMb(s.offlineCacheLimitMb);
    if (m_ctx.together && !s.relayBaseUrl.isEmpty()) m_ctx.together->setRelayBaseUrl(s.relayBaseUrl);
    syncDesktopLyricsFromSettings();
}

void MainWindow::syncDesktopLyricsFromSettings() {
    if (!m_ctx.settings) return;
    const auto& s = m_ctx.settings->settings();
    if (m_miniTray) m_miniTray->setDesktopLyricsActive(s.desktopLyricsEnabled);
    if (m_trayDesktopLyricsAction) {
        m_trayDesktopLyricsAction->setText(s.desktopLyricsEnabled ? QStringLiteral("隐藏桌面歌词")
                                                                  : QStringLiteral("显示桌面歌词"));
    }
    if (m_trayLockLyricsAction) {
        m_trayLockLyricsAction->setText(s.desktopLyricsLocked ? QStringLiteral("解锁桌面歌词")
                                                              : QStringLiteral("锁定桌面歌词"));
        m_trayLockLyricsAction->setEnabled(s.desktopLyricsEnabled);
    }
    if (m_desktopLyrics && !m_capturingScreenshots) {
        m_desktopLyrics->setFontSizePx(s.desktopLyricsFontSize);
        m_desktopLyrics->setShowTranslation(s.desktopLyricsShowTranslation);
        m_desktopLyrics->setLocked(s.desktopLyricsLocked);
        if (s.desktopLyricsEnabled && !m_quitting) {
            if (!m_desktopLyrics->isVisible()) {
                m_desktopLyrics->restorePlacementOrDefault(s.desktopLyricsRatioX,
                                                           s.desktopLyricsRatioY,
                                                           s.desktopLyricsX,
                                                           s.desktopLyricsY,
                                                           s.desktopLyricsWidth,
                                                           s.desktopLyricsScreen);
                m_desktopLyrics->show();
                m_desktopLyrics->raise();
            }
        } else {
            if (m_desktopLyrics->isVisible()) {
                m_desktopLyrics->persistGeometryNow();
                m_desktopLyrics->hide();
            }
        }
    }
}

void MainWindow::switchTab(int index) {
    m_detailStack.clear();
    m_activeTabIndex = std::clamp(index, 0, 5);
    m_sidebar->setCurrentIndex(m_activeTabIndex, false, !m_capturingScreenshots);
    m_pageStack->setCurrentIndex(m_activeTabIndex);

    if (m_activeTabIndex == 1) m_libraryPage->refresh();
    else if (m_activeTabIndex == 3) m_statsPage->refresh();
    else if (m_activeTabIndex == 4) m_togetherPage->refresh();
    else if (m_activeTabIndex == 5) {
        m_settingsPage->openGroup(SettingsGroup::Hub);
        m_settingsPage->refresh();
    }
}

void MainWindow::pushDetailPage(QWidget* page) {
    if (!page) return;
    if (m_detailStack.empty() || m_detailStack.back() != page) {
        m_detailStack.push_back(page);
    }
    m_pageStack->setCurrentWidget(page);
}

void MainWindow::popDetailPage() {
    if (!m_detailStack.empty()) m_detailStack.pop_back();
    if (!m_detailStack.empty()) m_pageStack->setCurrentWidget(m_detailStack.back());
    else m_pageStack->setCurrentIndex(m_activeTabIndex);
}

void MainWindow::openNowPlaying(bool showLyrics) {
    if (m_nowPlayingAnim) {
        m_nowPlayingAnim->stop();
        m_nowPlayingAnim->deleteLater();
        m_nowPlayingAnim = nullptr;
    }
    m_nowPlayingOpen = true;
    const QRect target = m_backdrop->rect();
    if (showLyrics) m_nowPlaying->showLyricsTab();
    if (m_capturingScreenshots || !isVisible()) {
        m_nowPlaying->setGeometry(target);
        m_nowPlaying->show();
        m_nowPlaying->raise();
        m_nowPlaying->setFocus();
        return;
    }
    const QRect start = target.translated(0, std::min(72, target.height() / 8));
    m_nowPlaying->setGeometry(start);
    m_nowPlaying->show();
    m_nowPlaying->raise();
    m_nowPlaying->setFocus();

    auto* anim = new QPropertyAnimation(m_nowPlaying, "geometry", this);
    anim->setDuration(220);
    anim->setEasingCurve(QEasingCurve::OutCubic);
    anim->setStartValue(start);
    anim->setEndValue(target);
    connect(anim, &QPropertyAnimation::finished, this, [this, anim]() {
        if (m_nowPlayingAnim == anim) m_nowPlayingAnim = nullptr;
        anim->deleteLater();
    });
    m_nowPlayingAnim = anim;
    anim->start();
}

void MainWindow::closeNowPlaying() {
    if (m_nowPlayingAnim) {
        m_nowPlayingAnim->stop();
        m_nowPlayingAnim->deleteLater();
        m_nowPlayingAnim = nullptr;
    }
    if (!m_nowPlayingOpen && !m_nowPlaying->isVisible()) return;
    m_nowPlayingOpen = false;
    if (m_capturingScreenshots || !isVisible()) {
        m_nowPlaying->hide();
        return;
    }
    const QRect start = m_backdrop->rect();
    const QRect end = start.translated(0, std::min(64, start.height() / 9));
    auto* anim = new QPropertyAnimation(m_nowPlaying, "geometry", this);
    anim->setDuration(180);
    anim->setEasingCurve(QEasingCurve::InCubic);
    anim->setStartValue(start);
    anim->setEndValue(end);
    connect(anim, &QPropertyAnimation::finished, this, [this, anim]() {
        if (m_nowPlayingAnim == anim) m_nowPlayingAnim = nullptr;
        if (!m_nowPlayingOpen) {
            m_nowPlaying->hide();
            m_nowPlaying->setGeometry(m_backdrop->rect());
        }
        anim->deleteLater();
    });
    m_nowPlayingAnim = anim;
    anim->start();
}

void MainWindow::toggleNowPlayingQueue() {
    if (m_nowPlayingOpen) {
        m_nowPlaying->showQueueTab();
    } else {
        openNowPlaying(false);
        m_nowPlaying->showQueueTab();
    }
}

void MainWindow::loadInitialData() {
    m_libraryPage->refresh();
    m_statsPage->refresh();
    m_settingsPage->refresh();
    if (m_ctx.netease && m_ctx.netease->isLoggedIn()) {
        // Wait for NetEase session verification before fetching HomeFeed so daily/FM load immediately.
        verifyAccounts(/*refreshHomeOnComplete=*/true);
    } else {
        verifyAccounts(false);
        refreshHome();
    }
    if (m_updater && !m_capturingScreenshots) {
        QPointer<MainWindow> self(this);
        QTimer::singleShot(3500, this, [self]() {
            if (self && self->m_updater) {
                self->m_updater->checkForUpdates(false);
            }
        });
    }
}

void MainWindow::showUpdateDialog(const DesktopUpdateInfo& info) {
    if (m_updateDialog) {
        m_updateDialog->raise();
        m_updateDialog->activateWindow();
        return;
    }
    auto* dlg = new UpdateDialog(m_updater.get(), info, m_ctx.theme, std::nullopt, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    m_updateDialog = dlg;
    connect(dlg, &UpdateDialog::dismissRequested, this, [this](const QString& ver) {
        if (m_updater) m_updater->dismissVersion(ver);
    });
    connect(dlg, &UpdateDialog::quitForUpdateRequested, this, [this]() {
        quitApplication();
    });
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void MainWindow::refreshHome() {
    if (!m_ctx.providers) return;
    const uint64_t gen = ++m_homeGen;
    m_homePage->setLoading(true);
    QPointer<MainWindow> self(this);
    m_ctx.providers->fetchHomeFeed([self, gen](const HomeFeed& feed) {
        if (!self || gen != self->m_homeGen) return;
        self->m_cachedHomeFeed = feed;
        self->m_homePage->setLoading(false);
        if (feed.degraded && feed.dailySongs.empty() && feed.recommendedPlaylists.empty() && feed.newSongs.empty()) {
            self->m_homePage->setError(feed.errorMessage.isEmpty() ? QStringLiteral("暂时无法连接音源服务器") : feed.errorMessage);
        } else {
            self->m_homePage->setHomeFeed(feed);
        }
    });
}

void MainWindow::refreshRemotePlaylists() {
    if (!m_ctx.providers) return;
    QPointer<MainWindow> self(this);
    if (m_ncmUid > 0) {
        m_ctx.providers->fetchUserPlaylists(MusicSource::Netease, m_ncmUid,
            [self](const std::vector<Playlist>& pls, const QString&) {
                if (!self) return;
                self->m_libraryPage->setRemotePlaylists(MusicSource::Netease, pls);
            });
    }
    if (m_ctx.qq && m_ctx.qq->isLoggedIn()) {
        m_ctx.providers->fetchUserPlaylists(MusicSource::QqMusic, 0,
            [self](const std::vector<Playlist>& pls, const QString&) {
                if (!self) return;
                self->m_libraryPage->setRemotePlaylists(MusicSource::QqMusic, pls);
            });
    }
}

void MainWindow::verifyAccounts(bool refreshHomeOnComplete) {
    QPointer<MainWindow> self(this);
    if (m_ctx.netease && m_ctx.netease->isLoggedIn()) {
        m_ctx.netease->fetchAccountProfile([self, refreshHomeOnComplete](const AccountProfile& p) {
            if (!self) return;
            self->m_settingsPage->setAccountProfile(p);
            self->m_ncmUid = p.userId.toLongLong();
            if (self->m_ctx.providers) {
                self->m_ctx.providers->setNeteaseSessionValid(p.loggedIn);
                self->m_ctx.providers->clearUrlCache();
            }
            if (p.loggedIn) self->refreshRemotePlaylists();
            if (refreshHomeOnComplete) self->refreshHome();
        });
    } else if (refreshHomeOnComplete) {
        refreshHome();
    }
    if (m_ctx.qq && m_ctx.qq->isLoggedIn()) {
        m_ctx.qq->fetchAccountProfile([self](const AccountProfile& p) {
            if (!self) return;
            self->m_settingsPage->setAccountProfile(p);
            if (p.loggedIn) self->refreshRemotePlaylists();
        });
    }
    if (m_ctx.bili && m_ctx.bili->hasSession()) {
        m_ctx.bili->fetchAccountProfile([self](const AccountProfile& p, const QString&) {
            if (!self) return;
            self->m_settingsPage->setAccountProfile(p);
        });
    }
}

void MainWindow::performSearch(const QString& query, SearchType type) {
    if (!m_ctx.providers || query.trimmed().isEmpty()) return;
    const uint64_t gen = ++m_searchGen;
    const QString trimmed = query.trimmed();
    m_searchPage->setLoading(true);
    QPointer<MainWindow> self(this);
    m_ctx.providers->searchAllProgressive(trimmed, type, 1, 30, [self, gen, trimmed, type](const SearchResult& res) {
        if (!self || gen != self->m_searchGen) return;
        bool anyPending = false;
        for (const auto& st : res.statuses) {
            if (st.pending) { anyPending = true; break; }
        }
        self->m_searchPage->setSearchResult(trimmed, type, res, anyPending);
    });
}

void MainWindow::requestSearchSuggestions(const QString& query) {
    if (!m_ctx.providers || query.trimmed().isEmpty()) return;
    const uint64_t gen = ++m_suggestGen;
    const QString trimmed = query.trimmed();
    QPointer<MainWindow> self(this);
    m_ctx.providers->fetchSearchSuggest(trimmed, [self, gen](const SearchSuggestResult& sug, const QString&) {
        if (!self || gen != self->m_suggestGen) return;
        self->m_searchPage->setSearchSuggestions(sug);
    });
}

void MainWindow::openRecognizeDialog() {
#ifdef Q_OS_MACOS
    return; // The desktop recorder relies on WASAPI or PulseAudio.
#endif
    if (m_recognizeDialog) {
        m_recognizeDialog->raise();
        m_recognizeDialog->activateWindow();
        return;
    }
    auto* dlg = new RecognizeDialog(m_ctx.theme, m_ctx.providers, m_ctx.artwork, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    connect(dlg, &RecognizeDialog::playSongRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->playSong(s);
    });
    connect(dlg, &RecognizeDialog::insertNextRequested, this, [this](const SongItem& s) {
        if (m_ctx.playback) m_ctx.playback->insertNext(s);
    });
    connect(dlg, &RecognizeDialog::searchQueryRequested, this, [this](const QString& q) {
        closeNowPlaying();
        switchTab(2);
        performSearch(q, SearchType::Songs);
    });
    m_recognizeDialog = dlg;
    dlg->show();
}

void MainWindow::openPlaylist(const Playlist& playlist) {
    if (playlist.key.isLocalOnly()) {
        m_localPlaylistDetail->openPlaylist(playlist);
        pushDetailPage(m_localPlaylistDetail);
        return;
    }
    const uint64_t gen = ++m_playlistGen;
    m_lastOpenedPlaylist = playlist;
    m_playlistDetail->setPlaylist(playlist, {});
    m_playlistDetail->setLoading(true);
    pushDetailPage(m_playlistDetail);

    if (!m_ctx.providers) return;
    QPointer<MainWindow> self(this);
    m_ctx.providers->fetchPlaylistDetail(playlist.key.source,
                                         QString::fromStdString(playlist.key.id),
                                         playlist.dirId,
                                         [self, gen, playlist](const std::optional<Playlist>& pl, const std::vector<SongItem>& songs, const QString& err) {
                                             if (!self || gen != self->m_playlistGen) return;
                                             self->m_playlistDetail->setLoading(false);
                                             if (!err.isEmpty() && songs.empty()) {
                                                 self->m_playlistDetail->setError(err);
                                             } else {
                                                 self->m_playlistDetail->setPlaylist(pl.value_or(playlist), songs);
                                             }
                                         });
}

void MainWindow::playPlaylist(const Playlist& playlist) {
    if (playlist.key.isLocalOnly() && m_ctx.localPlaylists) {
        const auto tracks = m_ctx.localPlaylists->visibleTracks(playlist.key);
        std::vector<SongItem> songs;
        songs.reserve(tracks.size());
        for (const auto& t : tracks) {
            if (t.song) songs.push_back(*t.song);
        }
        if (!songs.empty() && m_ctx.playback) m_ctx.playback->playList(songs, 0);
        else showToast(QStringLiteral("歌单为空"));
        return;
    }
    if (!m_ctx.providers) return;
    QPointer<MainWindow> self(this);
    m_ctx.providers->fetchPlaylistDetail(playlist.key.source,
                                         QString::fromStdString(playlist.key.id),
                                         playlist.dirId,
                                         [self](const std::optional<Playlist>&, const std::vector<SongItem>& songs, const QString& err) {
                                             if (!self) return;
                                             if (!songs.empty() && self->m_ctx.playback) {
                                                 self->m_ctx.playback->playList(songs, 0);
                                             } else {
                                                 self->showToast(err.isEmpty() ? QStringLiteral("歌单为空") : err, true);
                                             }
                                         });
}

void MainWindow::openAlbum(const AlbumDetail& album) {
    const uint64_t gen = ++m_albumGen;
    m_lastOpenedAlbum = album;
    m_albumDetail->setAlbum(album);
    m_albumDetail->setLoading(true);
    pushDetailPage(m_albumDetail);

    if (!m_ctx.providers) return;
    QPointer<MainWindow> self(this);
    const QString mid = album.mid ? QString::fromStdString(*album.mid) : QString{};
    m_ctx.providers->fetchAlbumDetail(album.source, album.id, mid, [self, gen](const std::optional<AlbumDetail>& res, const QString& err) {
        if (!self || gen != self->m_albumGen) return;
        self->m_albumDetail->setLoading(false);
        if (res) self->m_albumDetail->setAlbum(*res);
        else self->m_albumDetail->setError(err.isEmpty() ? QStringLiteral("专辑加载失败") : err);
    });
}

void MainWindow::openArtist(const ArtistDetail& artist) {
    const uint64_t gen = ++m_artistGen;
    m_lastOpenedArtist = artist;
    m_artistDetail->setArtist(artist);
    m_artistDetail->setLoading(true);
    pushDetailPage(m_artistDetail);

    if (!m_ctx.providers) return;
    QPointer<MainWindow> self(this);
    const QString mid = artist.mid ? QString::fromStdString(*artist.mid) : QString{};
    m_ctx.providers->fetchArtistDetail(artist.source, artist.id, mid, [self, gen](const std::optional<ArtistDetail>& res, const QString& err) {
        if (!self || gen != self->m_artistGen) return;
        self->m_artistDetail->setLoading(false);
        if (res) self->m_artistDetail->setArtist(*res);
        else self->m_artistDetail->setError(err.isEmpty() ? QStringLiteral("歌手加载失败") : err);
    });
}

void MainWindow::openSongContextMenu(const SongItem& song, const QPoint& globalPos) {
    SongContextMenuActions actions;
    actions.playNow = [this, song]() { if (m_ctx.playback) m_ctx.playback->playSong(song); };
    actions.playNext = [this, song]() { if (m_ctx.playback) m_ctx.playback->insertNext(song); };
    actions.addToQueue = [this, song]() { if (m_ctx.playback) m_ctx.playback->appendToQueue(song); };
    actions.toggleLike = [this, song](bool) {
        if (!m_ctx.savedSongs) return;
        const bool liked = m_ctx.savedSongs->toggleLike(song);
        updateLikeButtons(m_ctx.playback ? m_ctx.playback->currentSong() : std::nullopt);
        m_libraryPage->refresh();
        showToast(liked ? QStringLiteral("已加入喜欢") : QStringLiteral("已取消喜欢"));
    };
    actions.addToPlaylist = [this, song](const PlaylistKey& key) {
        if (!m_ctx.localPlaylists) return;
        m_ctx.localPlaylists->addTrack(key, song);
        m_libraryPage->refresh();
        showToast(QStringLiteral("已添加到本地歌单"));
    };
    actions.createPlaylistAndAdd = [this, song](const QString& name) {
        if (!m_ctx.localPlaylists) return;
        const auto pl = m_ctx.localPlaylists->createPlaylist(name.toStdString());
        m_ctx.localPlaylists->addTrack(pl.key, song);
        m_libraryPage->refresh();
        showToast(QStringLiteral("已创建歌单并添加：%1").arg(name));
    };
    actions.cacheOffline = [this, song]() {
        if (!m_ctx.providers || !m_ctx.offline) return;
        const QString q = m_ctx.settings ? m_ctx.settings->settings().quality : QStringLiteral("lossless");
        showToast(QStringLiteral("正在解析并缓存：%1").arg(song.nameQ()));
        QPointer<MainWindow> self(this);
        m_ctx.providers->resolvePlayUrl(song, q, [self, song](const SongUrlResult& res) {
            if (!self || !self->m_ctx.offline) return;
            if (!res.ok) {
                self->showToast(QStringLiteral("缓存失败：%1").arg(QString::fromStdString(res.errorMessage)), true);
                return;
            }
            self->m_ctx.offline->downloadTrack(song, res, nullptr, [self, song](bool ok, const QString&, const QString& err) {
                if (!self) return;
                self->showToast(ok ? QStringLiteral("已缓存到本地：%1").arg(song.nameQ())
                                   : QStringLiteral("缓存失败：%1").arg(err), !ok);
            });
        });
    };
    if (song.album && (song.album->id || (song.album->mid && !song.album->mid->empty()))) {
        actions.openAlbum = [this, song]() {
            AlbumDetail ad;
            ad.source = song.resolvedSource();
            ad.id = song.album->id.value_or(0);
            ad.mid = song.album->mid;
            ad.name = song.album->name.value_or("");
            ad.picUrl = song.album->picUrl;
            openAlbum(ad);
        };
    }
    if (!song.artists.empty() && (song.artists.front().id || (song.artists.front().mid && !song.artists.front().mid->empty()))) {
        actions.openArtist = [this, song]() {
            const auto& ar = song.artists.front();
            ArtistDetail art;
            art.source = song.resolvedSource();
            art.id = ar.id.value_or(0);
            art.mid = ar.mid;
            art.name = ar.name;
            openArtist(art);
        };
    }
    showSongContextMenu(this, globalPos, song, m_ctx.theme, m_ctx.savedSongs, m_ctx.localPlaylists, actions);
}

void MainWindow::resolvePlaylistTracks(const Playlist& playlist,
                                         std::function<void(std::vector<SongItem>, QString)> callback) {
    if (playlist.key.isLocalOnly()) {
        std::vector<SongItem> songs;
        if (m_ctx.localPlaylists) {
            const auto tracks = m_ctx.localPlaylists->visibleTracks(playlist.key);
            songs.reserve(tracks.size());
            for (const auto& t : tracks) {
                if (t.song) songs.push_back(*t.song);
            }
        }
        if (callback) callback(std::move(songs), {});
        return;
    }
    if (!m_ctx.providers) {
        if (callback) callback({}, QStringLiteral("音源服务未就绪"));
        return;
    }
    QPointer<MainWindow> self(this);
    m_ctx.providers->fetchPlaylistDetail(
        playlist.key.source,
        QString::fromStdString(playlist.key.id),
        playlist.dirId,
        [self, callback = std::move(callback)](const std::optional<Playlist>&,
                                               const std::vector<SongItem>& songs,
                                               const QString& err) {
            if (!self) return;
            if (callback) callback(songs, err);
        });
}

void MainWindow::openPlaylistContextMenu(const Playlist& playlist, const QPoint& globalPos) {
    PlaylistContextMenuActions actions;
    actions.playNow = [this, playlist]() { playPlaylist(playlist); };
    actions.openDetail = [this, playlist]() { openPlaylist(playlist); };
    const bool isLocal = playlist.key.isLocalOnly();
    actions.addToQueue = [this, playlist, isLocal]() {
        if (!isLocal) {
            showToast(QStringLiteral("正在获取歌单曲目…"));
        }
        resolvePlaylistTracks(playlist, [this](std::vector<SongItem> songs, QString err) {
            if (!m_ctx.playback) return;
            if (songs.empty()) {
                showToast(err.isEmpty() ? QStringLiteral("歌单为空") : err, !err.isEmpty());
                return;
            }
            const int added = m_ctx.playback->appendAllToQueue(songs);
            if (added > 0) {
                showToast(QStringLiteral("已将 %1 首歌曲加入播放队列").arg(added));
            } else {
                showToast(QStringLiteral("歌单内歌曲均已在播放队列中"));
            }
        });
    };
    if (!isLocal) {
        actions.importToLibrary = [this, playlist]() {
            if (!m_ctx.localPlaylists) return;
            showToast(QStringLiteral("正在导入歌单：%1…").arg(playlist.nameQ()));
            resolvePlaylistTracks(playlist, [this, playlist](std::vector<SongItem> songs, QString err) {
                if (!m_ctx.localPlaylists) return;
                if (songs.empty() && !err.isEmpty()) {
                    showToast(QStringLiteral("导入失败：%1").arg(err), true);
                    return;
                }
                const auto created = m_ctx.localPlaylists->createPlaylist(playlist.name);
                if (!songs.empty()) {
                    m_ctx.localPlaylists->addTracks(created.key, songs);
                }
                m_ctx.localPlaylists->save();
                m_libraryPage->refresh();
                showToast(QStringLiteral("已导入到本地音乐库：%1（%2 首）")
                              .arg(playlist.nameQ())
                              .arg(songs.size()));
            });
        };
    } else {
        actions.duplicatePlaylist = [this, playlist]() {
            if (!m_ctx.localPlaylists) return;
            const auto tracks = m_ctx.localPlaylists->visibleTracks(playlist.key);
            std::vector<SongItem> songs;
            songs.reserve(tracks.size());
            for (const auto& t : tracks) {
                if (t.song) songs.push_back(*t.song);
            }
            const QString copyName = playlist.nameQ() + QStringLiteral(" (副本)");
            const auto created = m_ctx.localPlaylists->createPlaylist(copyName.toStdString());
            if (!songs.empty()) {
                m_ctx.localPlaylists->addTracks(created.key, songs);
            }
            m_ctx.localPlaylists->save();
            m_libraryPage->refresh();
            showToast(QStringLiteral("已复制歌单：%1").arg(copyName));
        };
        actions.renamePlaylist = [this, playlist]() {
            if (!m_ctx.localPlaylists) return;
            bool ok = false;
            const QString name = QInputDialog::getText(
                this,
                QStringLiteral("重命名歌单"),
                QStringLiteral("请输入新的歌单名称："),
                QLineEdit::Normal,
                playlist.nameQ(),
                &ok).trimmed();
            if (!ok || name.isEmpty()) return;
            m_ctx.localPlaylists->renamePlaylist(playlist.key, name.toStdString());
            m_ctx.localPlaylists->save();
            m_libraryPage->refresh();
            if (m_localPlaylistDetail && m_localPlaylistDetail->currentPlaylistKey() == playlist.key) {
                m_localPlaylistDetail->refresh();
            }
            showToast(QStringLiteral("已重命名歌单：%1").arg(name));
        };
        actions.deletePlaylist = [this, playlist]() {
            if (!m_ctx.localPlaylists) return;
            const auto ans = QMessageBox::question(
                this,
                QStringLiteral("删除歌单"),
                QStringLiteral("确定要删除本地歌单「%1」吗？此操作无法撤销。").arg(playlist.nameQ()),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
            m_ctx.localPlaylists->deletePlaylist(playlist.key);
            m_ctx.localPlaylists->save();
            m_libraryPage->refresh();
            if (m_localPlaylistDetail &&
                m_localPlaylistDetail->currentPlaylistKey() == playlist.key &&
                !m_detailStack.empty() &&
                m_detailStack.back() == m_localPlaylistDetail) {
                popDetailPage();
            }
            showToast(QStringLiteral("已删除歌单：%1").arg(playlist.nameQ()));
        };
    }

    actions.saveAllSongs = [this, playlist, isLocal]() {
        if (!m_ctx.savedSongs) return;
        if (!isLocal) {
            showToast(QStringLiteral("正在收藏歌单「%1」到「喜欢」…").arg(playlist.nameQ()));
        }
        resolvePlaylistTracks(playlist, [this](std::vector<SongItem> songs, QString err) {
            if (!m_ctx.savedSongs) return;
            if (songs.empty()) {
                showToast(err.isEmpty() ? QStringLiteral("歌单为空") : err, !err.isEmpty());
                return;
            }
            const int newlyAdded = m_ctx.savedSongs->addSongs(songs);
            m_libraryPage->refresh();
            if (m_ctx.playback) {
                if (const auto cur = m_ctx.playback->currentSong()) {
                    const bool liked = m_ctx.savedSongs->isLiked(cur->trackKey());
                    if (m_miniTray) m_miniTray->setLiked(liked);
                    if (m_nowPlaying) m_nowPlaying->setLiked(liked);
                }
            }
            if (newlyAdded > 0) {
                showToast(QStringLiteral("已收藏 %1 首新歌曲到「喜欢」（歌单共 %2 首）")
                              .arg(newlyAdded)
                              .arg(songs.size()));
            } else {
                showToast(QStringLiteral("歌单内 %1 首歌曲均已在「喜欢」中").arg(songs.size()));
            }
        });
    };

    showPlaylistContextMenu(this, globalPos, playlist, m_ctx.theme, actions);
}

void MainWindow::openAddSongsToPlaylistDialog(const PlaylistKey& key) {
    if (!m_ctx.localPlaylists) return;
    std::vector<SongItem> pool;
    std::unordered_set<TrackKey, TrackKeyHash> seen;
    auto addPool = [&](const std::vector<SongItem>& src) {
        for (const auto& s : src) {
            if (seen.insert(s.trackKey()).second) pool.push_back(s);
        }
    };
    if (m_ctx.savedSongs) addPool(m_ctx.savedSongs->visibleSongs());
    if (m_ctx.localLibrary) addPool(m_ctx.localLibrary->songs());
    if (m_ctx.playback) addPool(m_ctx.playback->queue().songs());

    if (pool.empty()) {
        showToast(QStringLiteral("暂无可添加的收藏或本地曲目，可在搜索页右键加入歌单"));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("添加歌曲到歌单"));
    dlg.resize(480, 540);
    const ArrisPalette pal = m_ctx.theme ? m_ctx.theme->palette() : ArrisPalette{};
    dlg.setStyleSheet(QStringLiteral("QDialog { background: %1; color: %2; }").arg(pal.surface.name(), pal.onSurface.name()));

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(20, 18, 20, 18);
    lay->setSpacing(12);

    auto* titleLbl = new QLabel(QStringLiteral("选择要加入歌单的歌曲"), &dlg);
    titleLbl->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: %1; background: transparent;").arg(pal.onSurface.name()));
    lay->addWidget(titleLbl);

    auto* filterField = new ArrisSearchField(m_ctx.theme, QStringLiteral("筛选曲名或歌手…"), &dlg);
    lay->addWidget(filterField);

    auto* list = new QListWidget(&dlg);
    list->setSelectionMode(QAbstractItemView::MultiSelection);
    list->setStyleSheet(
        QStringLiteral(
            "QListWidget { background: %1; color: %2; border: 1px solid %3; border-radius: 12px; padding: 6px; font-size: 13px; }"
            "QListWidget::item { padding: 8px 12px; border-radius: 8px; }"
            "QListWidget::item:hover { background: %4; }"
            "QListWidget::item:selected { background: %5; color: %6; }")
            .arg(pal.surfaceContainerLowest.name(),
                 pal.onSurface.name(),
                 pal.outlineVariant.name(),
                 ThemeManager::withAlpha(pal.onSurface, 0.06).name(QColor::HexArgb),
                 ThemeManager::withAlpha(pal.primary, 0.22).name(QColor::HexArgb),
                 pal.accentInk.name()));
    for (size_t i = 0; i < pool.size(); ++i) {
        const QString text = pool[i].artistDisplay().isEmpty()
                                 ? pool[i].nameQ()
                                 : (pool[i].nameQ() + QStringLiteral(" — ") + pool[i].artistDisplay());
        auto* item = new QListWidgetItem(text, list);
        item->setData(Qt::UserRole, static_cast<qulonglong>(i));
    }
    lay->addWidget(list, 1);

    connect(filterField, &ArrisSearchField::textChanged, &dlg, [list](const QString& q) {
        const QString needle = q.trimmed();
        for (int i = 0; i < list->count(); ++i) {
            auto* item = list->item(i);
            item->setHidden(!needle.isEmpty() && !item->text().contains(needle, Qt::CaseInsensitive));
        }
    });

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto* cancelBtn = new ArrisButton(QStringLiteral("取消"), m_ctx.theme, ArrisButton::Style::Ghost, &dlg);
    auto* okBtn = new ArrisButton(QStringLiteral("确认添加"), m_ctx.theme, ArrisButton::Style::Primary, &dlg);
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(okBtn);
    lay->addLayout(btnRow);

    if (dlg.exec() == QDialog::Accepted) {
        std::vector<SongItem> picked;
        for (auto* item : list->selectedItems()) {
            const size_t idx = static_cast<size_t>(item->data(Qt::UserRole).toULongLong());
            if (idx < pool.size()) picked.push_back(pool[idx]);
        }
        if (!picked.empty()) {
            m_ctx.localPlaylists->addTracks(key, picked);
            m_localPlaylistDetail->refresh();
            m_libraryPage->refresh();
            showToast(QStringLiteral("已添加 %1 首歌曲到歌单").arg(picked.size()));
        }
    }
}

void MainWindow::scanLocalDirectories(const QStringList& dirs) {
    if (dirs.isEmpty() || !m_ctx.localLibrary) return;
    if (m_scanInFlight) {
        showToast(QStringLiteral("本地扫描正在进行中…"));
        return;
    }
    m_scanInFlight = true;
    m_scanCancelFlag->store(false, std::memory_order_relaxed);
    showToast(QStringLiteral("正在扫描本地音乐文件夹…"));
    const QString coverDir = localCoversDir();
    const auto cancelFlag = m_scanCancelFlag;
    QPointer<MainWindow> self(this);
    auto future = QtConcurrent::run([dirs, coverDir, cancelFlag]() {
        return LocalScanner::scanDirectories(dirs, coverDir, cancelFlag.get());
    });
    auto* watcher = new QFutureWatcher<std::vector<SongItem>>(this);
    connect(watcher, &QFutureWatcher<std::vector<SongItem>>::finished, this, [self, watcher, cancelFlag]() {
        const auto scanned = watcher->result();
        watcher->deleteLater();
        if (!self) return;
        self->m_scanInFlight = false;
        if (cancelFlag->load(std::memory_order_relaxed) || !self->m_ctx.localLibrary) return;
        self->m_ctx.localLibrary->mergeScanned(scanned);
        self->m_libraryPage->refresh();
        self->showToast(QStringLiteral("本地扫描完成，共发现 %1 首歌曲").arg(scanned.size()));
    });
    watcher->setFuture(future);
}

void MainWindow::openEqualizerDialog() {
    if (!m_ctx.settings) return;
    const auto& s = m_ctx.settings->settings();
    EqualizerDialog dlg(m_ctx.theme, s.eqEnabled, s.eqPresetName, s.eqGainsMb, s.customEqPresets, this);
    connect(&dlg, &EqualizerDialog::equalizerChanged, this,
            [this](bool enabled, const QString& preset, const EqualizerModel::GainsArray& gains, const QJsonArray& custom) {
                if (m_ctx.playback) m_ctx.playback->applyEqualizer(enabled, preset, gains);
                if (m_ctx.settings) {
                    auto ns = m_ctx.settings->settings();
                    ns.customEqPresets = custom;
                    m_ctx.settings->setSettings(ns, false);
                }
            });
    dlg.exec();
}

void MainWindow::updateActiveCover(const std::optional<SongItem>& song) {
    const uint64_t gen = ++m_coverGen;
    if (!song || song->coverUrl().isEmpty() || !m_ctx.artwork) {
        m_miniTray->setCoverPixmap(QPixmap());
        m_nowPlaying->setCoverPixmap(QPixmap());
        return;
    }
    QPointer<MainWindow> self(this);
    m_ctx.artwork->loadImage(song->coverUrl(), 512, [self, gen](const QPixmap& pix) {
        if (!self || gen != self->m_coverGen) return;
        self->m_miniTray->setCoverPixmap(pix);
        // Single setCoverPixmap call avoids redundant double-blur in NowPlayingView.
        self->m_nowPlaying->setCoverPixmap(pix);
        if (self->m_ctx.theme) self->m_ctx.theme->setCoverImage(pix.toImage());
    });
}

void MainWindow::updateLikeButtons(const std::optional<SongItem>& song) {
    const bool liked = song && m_ctx.savedSongs && m_ctx.savedSongs->isLiked(song->trackKey());
    m_miniTray->setLiked(liked);
    m_nowPlaying->setLiked(liked);
}

void MainWindow::repositionToast() {
    if (!m_toastLabel || !m_backdrop || !m_toastLabel->isVisible()) return;
    m_toastLabel->setMaximumWidth(std::max(200, m_backdrop->width() - 48));
    m_toastLabel->adjustSize();
    const int x = (m_backdrop->width() - m_toastLabel->width()) / 2;
    const int y = m_backdrop->height() - 102 - m_toastLabel->height();
    m_toastLabel->move(std::max(16, x), std::max(16, y));
}

void MainWindow::showToast(const QString& message, bool isError) {
    if (!m_toastLabel || !m_ctx.theme || message.isEmpty()) return;
    m_toastIsError = isError;
    const auto& pal = m_ctx.theme->palette();
    m_toastLabel->setText(message);
    const QColor bg = isError ? QColor(0x8B, 0x26, 0x26) : pal.surfaceContainerHighest;
    const QColor fg = isError ? Qt::white : pal.onSurface;
    m_toastLabel->setStyleSheet(QStringLiteral(
        "QLabel { background: %1; color: %2; border: 1px solid %3; border-radius: 16px;"
        " padding: 8px 18px; font-size: 13px; font-weight: 500; }")
        .arg(bg.name(), fg.name(), isError ? QStringLiteral("#EF4444") : pal.outlineVariant.name()));
    m_toastLabel->show();
    repositionToast();
    m_toastLabel->raise();
    m_toastTimer.start();
}

QString MainWindow::credentialsPath() const {
    if (!m_ctx.credentialsPath.isEmpty()) return m_ctx.credentialsPath;
    return CredentialStore::filePath(SettingsStore::configDir());
}

QString MainWindow::localCoversDir() const {
    if (!m_ctx.localCoversDir.isEmpty()) return m_ctx.localCoversDir;
    return SettingsStore::cacheDir() + QStringLiteral("/covers");
}

void MainWindow::loadCredentials() {
    const auto obj = CredentialStore::load(credentialsPath());
    if (obj.isEmpty()) return;
    if (m_ctx.netease) m_ctx.netease->setCookie(obj.value(QStringLiteral("neteaseCookie")).toString());
    if (m_ctx.qq) m_ctx.qq->setCookie(obj.value(QStringLiteral("qqCookie")).toString());
    if (m_ctx.bili) m_ctx.bili->setCookie(obj.value(QStringLiteral("biliCookie")).toString());
}

bool MainWindow::saveCredentials() const {
    QJsonObject obj;
    if (m_ctx.netease) obj[QStringLiteral("neteaseCookie")] = m_ctx.netease->cookie();
    if (m_ctx.qq) obj[QStringLiteral("qqCookie")] = m_ctx.qq->cookie();
    if (m_ctx.bili) obj[QStringLiteral("biliCookie")] = m_ctx.bili->cookie();
    return CredentialStore::save(credentialsPath(), obj);
}

void MainWindow::startQrLogin(MusicSource source) {
    cancelQrLogin();
    m_qrSource = source;
    m_qrPollCount = 0;
    const uint64_t gen = ++m_qrGen;
    QPointer<MainWindow> self(this);

    if (source == MusicSource::Netease && m_ctx.netease) {
        m_ctx.netease->startQrLogin([self, gen](const QrSession& s) {
            if (!self || gen != self->m_qrGen) return;
            self->m_settingsPage->updateQrSession(s);
            if (!s.key.isEmpty()) {
                self->m_qrKey = s.key;
                self->m_qrPollTimer.start();
            }
        });
    } else if (source == MusicSource::QqMusic && m_ctx.qq) {
        m_ctx.qq->startAppQrLogin([self, gen](const QrSession& s) {
            if (!self || gen != self->m_qrGen) return;
            self->m_settingsPage->updateQrSession(s);
            if (!s.key.isEmpty()) {
                self->m_qrKey = s.key;
                self->m_ctx.qq->listenAppQrMqtt(s.key, [self, gen](const QrSession& ev, const QString& cookie) {
                    if (!self || gen != self->m_qrGen) return;
                    self->m_settingsPage->updateQrSession(ev);
                    if (ev.state == QrLoginState::Success && !cookie.isEmpty()) {
                        self->cancelQrLogin();
                        self->m_ctx.qq->setCookie(cookie);
                        if (self->m_ctx.providers) self->m_ctx.providers->clearUrlCache();
                        const bool saved = self->saveCredentials();
                        self->verifyAccounts(false);
                        self->m_settingsPage->closeQrDialog();
                        self->showToast(saved ? QStringLiteral("QQ 音乐登录成功")
                                              : QStringLiteral("登录成功，但登录信息未能保存到本机"), !saved);
                    } else if (ev.state == QrLoginState::Expired || ev.state == QrLoginState::Failed) {
                        self->cancelQrLogin();
                    }
                });
            }
        });
    } else if (source == MusicSource::Bilibili && m_ctx.bili) {
        m_ctx.bili->startQrLogin([self, gen](const QrSession& s) {
            if (!self || gen != self->m_qrGen) return;
            self->m_settingsPage->updateQrSession(s);
            if (!s.key.isEmpty()) {
                self->m_qrKey = s.key;
                self->m_qrPollTimer.start();
            }
        });
    }
}

void MainWindow::cancelQrLogin() {
    ++m_qrGen;
    m_qrPollTimer.stop();
    m_qrKey.clear();
    m_qrPollCount = 0;
    m_qrPollInFlight = false;
    if (m_ctx.qq) m_ctx.qq->cancelAppQrMqtt();
}

void MainWindow::pollActiveQr() {
    if (m_qrKey.isEmpty()) { cancelQrLogin(); return; }
    if (m_qrPollInFlight) return;
    if (++m_qrPollCount > 90) {
        cancelQrLogin();
        QrSession exp;
        exp.source = m_qrSource;
        exp.state = QrLoginState::Expired;
        exp.message = QStringLiteral("二维码已过期，请点击刷新");
        m_settingsPage->updateQrSession(exp);
        return;
    }

    m_qrPollInFlight = true;
    const uint64_t gen = m_qrGen;
    QPointer<MainWindow> self(this);
    if (m_qrSource == MusicSource::Netease && m_ctx.netease) {
        m_ctx.netease->pollQrLogin(m_qrKey, [self, gen](const QrSession& s, const QString& cookie) {
            if (!self || gen != self->m_qrGen) return;
            self->m_qrPollInFlight = false;
            self->m_settingsPage->updateQrSession(s);
            if (s.state == QrLoginState::Success && !cookie.isEmpty()) {
                self->cancelQrLogin();
                self->m_ctx.netease->setCookie(cookie);
                if (self->m_ctx.providers) self->m_ctx.providers->clearUrlCache();
                const bool saved = self->saveCredentials();
                self->verifyAccounts(/*refreshHomeOnComplete=*/true);
                self->m_settingsPage->closeQrDialog();
                self->showToast(saved ? QStringLiteral("网易云音乐登录成功")
                                      : QStringLiteral("登录成功，但登录信息未能保存到本机"), !saved);
            } else if (s.state == QrLoginState::Expired || s.state == QrLoginState::Failed) {
                self->cancelQrLogin();
            }
        });
    } else if (m_qrSource == MusicSource::Bilibili && m_ctx.bili) {
        m_ctx.bili->pollQrLogin(m_qrKey, [self, gen](const BiliQrPollResult& r) {
            if (!self || gen != self->m_qrGen) return;
            self->m_qrPollInFlight = false;
            QrSession s;
            s.source = MusicSource::Bilibili;
            s.state = r.state;
            s.message = r.message;
            self->m_settingsPage->updateQrSession(s);
            if (r.state == QrLoginState::Success && !r.cookieHeader.isEmpty()) {
                self->cancelQrLogin();
                self->m_ctx.bili->setCookie(r.cookieHeader);
                const bool saved = self->saveCredentials();
                self->verifyAccounts(false);
                self->m_settingsPage->closeQrDialog();
                self->showToast(saved ? QStringLiteral("B 站账号登录成功")
                                      : QStringLiteral("登录成功，但登录信息未能保存到本机"), !saved);
            } else if (r.state == QrLoginState::Expired || r.state == QrLoginState::Failed) {
                self->cancelQrLogin();
            }
        });
    } else {
        m_qrPollInFlight = false;
    }
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (m_nowPlaying && m_backdrop) {
        if (m_nowPlayingAnim && m_nowPlayingAnim->state() == QAbstractAnimation::Running) {
            m_nowPlayingAnim->stop();
            m_nowPlayingAnim->deleteLater();
            m_nowPlayingAnim = nullptr;
            if (!m_nowPlayingOpen) {
                m_nowPlaying->hide();
            }
        }
        m_nowPlaying->setGeometry(m_backdrop->rect());
    }
    repositionToast();
    if (!m_capturingScreenshots) {
        m_resizeSaveTimer.start();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    const bool sessionEnding = qApp && qApp->isSavingSession();
    if (!m_quitting && !sessionEnding && m_tray && m_tray->isVisible()) {
        cancelQrLogin();
        hide();
        event->ignore();
        return;
    }
    event->accept();
    if (!m_quitting) {
        quitApplication();
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const auto& u : event->mimeData()->urls()) {
        if (u.isLocalFile()) paths.push_back(u.toLocalFile());
    }
    if (!paths.isEmpty()) handleOpenLocalPaths(paths);
}

void MainWindow::openLocalPaths(const QStringList& paths) {
    handleOpenLocalPaths(paths);
}

void MainWindow::handleOpenLocalPaths(const QStringList& rawPaths) {
    QStringList localPaths;
    QSet<QString> seen;
    for (const QString& raw : rawPaths) {
        QString p = raw.trimmed();
        if (p.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) {
            p = QUrl(p).toLocalFile();
        }
        if (p.isEmpty()) continue;
        const QString canon = QFileInfo(p).absoluteFilePath();
        if (!seen.contains(canon)) {
            seen.insert(canon);
            localPaths.push_back(canon);
        }
    }
    if (localPaths.isEmpty()) return;

    const QString coverDir = localCoversDir();
    const auto cancelFlag = m_scanCancelFlag;
    cancelFlag->store(false, std::memory_order_relaxed);
    QPointer<MainWindow> self(this);
    auto future = QtConcurrent::run([localPaths, coverDir, cancelFlag]() {
        std::vector<SongItem> found;
        std::unordered_set<TrackKey, TrackKeyHash> dedup;
        for (const auto& p : localPaths) {
            if (cancelFlag->load(std::memory_order_relaxed)) break;
            QFileInfo fi(p);
            if (fi.isDir()) {
                auto list = LocalScanner::scanDirectory(p, coverDir, cancelFlag.get());
                for (auto& s : list) {
                    if (dedup.insert(s.trackKey()).second) found.push_back(std::move(s));
                }
            } else if (fi.isFile()) {
                if (auto s = LocalScanner::scanFile(p, coverDir)) {
                    if (dedup.insert(s->trackKey()).second) found.push_back(std::move(*s));
                }
            }
        }
        return found;
    });
    auto* watcher = new QFutureWatcher<std::vector<SongItem>>(this);
    connect(watcher, &QFutureWatcher<std::vector<SongItem>>::finished, this, [self, watcher, cancelFlag]() {
        const auto found = watcher->result();
        watcher->deleteLater();
        if (!self || cancelFlag->load(std::memory_order_relaxed) || found.empty()) return;
        if (self->m_ctx.localLibrary) {
            self->m_ctx.localLibrary->mergeScanned(found);
            self->m_libraryPage->refresh();
        }
        if (self->m_ctx.playback) self->m_ctx.playback->playList(found, 0);
        self->showToast(QStringLiteral("已导入并播放 %1 首本地曲目").arg(found.size()));
    });
    watcher->setFuture(future);
}

void MainWindow::captureScreenshots(const QString& outDir) {
    m_capturingScreenshots = true;
    struct ResetCaptureFlag {
        bool& flag;
        ~ResetCaptureFlag() { flag = false; }
    } resetGuard{m_capturingScreenshots};

    QDir().mkpath(outDir);
    const QString demoCoversDir = outDir + QStringLiteral("/_covers");
    const QString cPine   = generateDemoCoverFile(demoCoversDir, QStringLiteral("pine.png"),   QColor(0x0E, 0x3D, 0x33), QColor(0x16, 0x26, 0x35), QColor(0x8D, 0xE2, 0xBF), QStringLiteral("pine"));
    const QString cAmber  = generateDemoCoverFile(demoCoversDir, QStringLiteral("amber.png"),  QColor(0x5B, 0x2C, 0x1A), QColor(0x1E, 0x19, 0x24), QColor(0xF6, 0xBD, 0x64), QStringLiteral("amber"));
    const QString cViolet = generateDemoCoverFile(demoCoversDir, QStringLiteral("violet.png"), QColor(0x2A, 0x1F, 0x56), QColor(0x12, 0x1A, 0x2E), QColor(0xC4, 0xB0, 0xEF), QStringLiteral("violet"));
    const QString cBlue   = generateDemoCoverFile(demoCoversDir, QStringLiteral("blue.png"),   QColor(0x12, 0x3A, 0x5B), QColor(0x0E, 0x1D, 0x28), QColor(0x9F, 0xCF, 0xE6), QStringLiteral("blue"));

    auto makeDemoSong = [](int64_t id, const char* name, const char* artist, const char* album,
                           const QString& cover, const char* src, int64_t durMs, bool vip = false) {
        SongItem s;
        s.id = id;
        s.name = name;
        s.artists.push_back(ArtistItem{id * 10, artist, std::nullopt});
        AlbumItem al;
        al.id = id * 100;
        al.name = album;
        al.picUrl = cover.toStdString();
        s.album = al;
        s.durationMs = durMs;
        s.source = src;
        if (vip) s.fee = 1;
        return s;
    };

    const std::vector<SongItem> demoSongs = {
        makeDemoSong(101, "晴天 (Acoustic Live)", "林屿", "松风与回声", cPine, "netease", 269'000, false),
        makeDemoSong(102, "暮色回响", "陈栖 / 沈南", "晚风邮局", cAmber, "qqmusic", 242'000, true),
        makeDemoSong(103, "星潮漫游指南", "Kaze", "Orbit Notes", cViolet, "netease", 218'000, false),
        makeDemoSong(104, "深海玻璃灯塔", "北川", "潮汐档案", cBlue, "local", 301'000, false),
        makeDemoSong(105, "云端留声机", "夏目遥", "午后唱片", cPine, "bilibili", 196'000, false),
    };

    auto makePl = [](MusicSource src, const char* id, const char* name, const QString& cover, int count) {
        Playlist pl;
        pl.key = PlaylistKey{src, id, "demo"};
        pl.name = name;
        pl.coverUrl = cover.toStdString();
        pl.trackCount = count;
        pl.isOwned = (src == MusicSource::Local);
        return pl;
    };

    HomeFeed feed;
    feed.dailySongs = demoSongs;
    feed.newSongs = demoSongs;
    feed.recommendedPlaylists = {
        makePl(MusicSource::Netease, "p1", "深夜写代码 · 低保真松绿氛围", cPine, 42),
        makePl(MusicSource::Netease, "p2", "暮色通勤 · 温暖独立民谣精选", cAmber, 28),
        makePl(MusicSource::QqMusic, "p3", "星际漫游 · 电子与后摇实验", cViolet, 35),
        makePl(MusicSource::Netease, "p4", "海岸线公路 · 澄澈器乐合集", cBlue, 19),
    };
    feed.toplists = {
        makePl(MusicSource::Netease, "t1", "飙升榜", cAmber, 100),
        makePl(MusicSource::Netease, "t2", "新歌榜", cPine, 100),
        makePl(MusicSource::Netease, "t3", "原创榜", cViolet, 100),
        makePl(MusicSource::Netease, "t4", "热歌榜", cBlue, 200),
    };
    m_homePage->setHomeFeed(feed);

    // Library demo
    m_libraryPage->setLocalSongs({demoSongs[3], demoSongs[0]});
    m_libraryPage->setSavedSongs(demoSongs);
    m_libraryPage->setRemotePlaylists(MusicSource::Netease, {feed.recommendedPlaylists[0], feed.recommendedPlaylists[1]});
    m_libraryPage->setRemotePlaylists(MusicSource::QqMusic, {feed.recommendedPlaylists[2]});

    // Stats demo
    if (m_ctx.stats) {
        static constexpr int kTicks[14] = {6, 12, 8, 18, 14, 24, 16, 10, 20, 15, 22, 11, 26, 19};
        const int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
        for (int day = 13; day >= 0; --day) {
            const int64_t t = nowMs - int64_t{day} * 86'400'000LL;
            const auto& song = demoSongs[static_cast<size_t>(day) % demoSongs.size()];
            const int ticks = kTicks[13 - day];
            m_ctx.stats->recordSample(song, false, 0, *song.durationMs, t);
            for (int k = 1; k <= ticks; ++k) {
                m_ctx.stats->recordSample(song, true, k * 9000, *song.durationMs, t + k * 9000);
            }
            m_ctx.stats->closeCurrentSession(t + ticks * 9000 + 2000);
        }
        m_statsPage->refresh();
    }

    // Lyrics demo
    const QString demoLrc = QStringLiteral(
        "[00:05.00]松针拂过微凉的屋檐\n"
        "[00:11.00]晚风把旧唱片轻轻吹转\n"
        "[00:17.50]我们在屏幕荧光之间\n"
        "[00:24.00]听见远方海岸线的回响\n"
        "[00:31.00]Slow down the neon city lights\n"
        "[00:38.00]Keep every quiet chord alive\n");
    const QString demoTrans = QStringLiteral(
        "[00:05.00]Pine needles brush across the cool eaves\n"
        "[00:11.00]Evening breeze gently spins the old vinyl\n"
        "[00:17.50]Between the soft glow of our screens\n"
        "[00:24.00]We hear echoes from a distant shoreline\n"
        "[00:31.00]放慢霓虹城市的灯火\n"
        "[00:38.00]让每一段安静和弦常在\n");
    const auto bundle = buildBundle(demoLrc, demoTrans, {}, {}, {}, false);
    if (m_ctx.playback) {
        m_ctx.playback->setDemoState(demoSongs, 0, bundle, 18'600, 269'000);
    }
    m_miniTray->setLyricLine(QStringLiteral("我们在屏幕荧光之间"));
    if (m_desktopLyrics) {
        m_desktopLyrics->setSong(demoSongs[0]);
        m_desktopLyrics->setLyricBundle(bundle);
        m_desktopLyrics->setPositionMs(18'600);
        m_desktopLyrics->setPlaybackState(PlaybackState::Playing);
    }

    // Preload cover synchronously
    const QString pinePath = QUrl(cPine).toLocalFile();
    QImage pineImg(pinePath);
    if (!pineImg.isNull()) {
        const QPixmap pinePix = QPixmap::fromImage(pineImg);
        m_miniTray->setCoverPixmap(pinePix);
        m_nowPlaying->setCoverPixmap(pinePix);
    }

    auto pump = []() {
        for (int i = 0; i < 6; ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    };

    SearchResult sr;
    sr.songs = demoSongs;
    SourceSearchStatus st1; st1.source = MusicSource::Netease; st1.ok = true; st1.totalCount = 128;
    SourceSearchStatus st2; st2.source = MusicSource::QqMusic; st2.ok = true; st2.totalCount = 86;
    SourceSearchStatus st3; st3.source = MusicSource::Bilibili; st3.ok = true; st3.totalCount = 24;
    sr.statuses = {st1, st2, st3};

    // Build a 2,500-song virtualized playlist to prove zero-freeze rendering
    std::vector<SongItem> longDemoSongs;
    longDemoSongs.reserve(2500);
    for (int i = 0; i < 2500; ++i) {
        SongItem s = demoSongs[static_cast<size_t>(i) % demoSongs.size()];
        if (i >= 5) {
            s.id = 10000 + i;
            s.name = s.name + " #" + std::to_string(i + 1);
        }
        longDemoSongs.push_back(std::move(s));
    }

    auto captureMode = [&](const QString& prefix, ThemeMode mode) {
        if (m_ctx.theme) m_ctx.theme->setThemeMode(mode);
        resize(1280, 820);
        show();
        pump();

        auto snap = [&](const QString& name) {
            pump();
            grab().save(outDir + QLatin1Char('/') + prefix + QLatin1Char('_') + name + QStringLiteral(".png"));
        };

        closeNowPlaying();
        switchTab(0); snap(QStringLiteral("home"));
        switchTab(1); m_libraryPage->setCurrentTab(0); snap(QStringLiteral("library_songs"));
        switchTab(1); m_libraryPage->setCurrentTab(1); snap(QStringLiteral("library_playlists"));

        // Capture empty SearchPage (verify vertical subtitle clipping is completely gone!)
        switchTab(2);
        m_searchPage->setBilibiliEnabled(true);
        m_searchPage->refreshHistory();
        snap(QStringLiteral("search_empty"));

        // Capture SearchPage with results
        m_searchPage->setSearchResult(QStringLiteral("松风"), SearchType::Songs, sr, false);
        snap(QStringLiteral("search"));

        switchTab(3); snap(QStringLiteral("stats"));
        switchTab(4); snap(QStringLiteral("together"));
        switchTab(5); snap(QStringLiteral("settings"));
        m_settingsPage->openGroup(SettingsGroup::Playback);
        snap(QStringLiteral("settings_playback"));
        m_settingsPage->openGroup(SettingsGroup::About);
        snap(QStringLiteral("settings_about"));
        m_settingsPage->openGroup(SettingsGroup::Hub);

        switchTab(0);
        Playlist longPl = feed.recommendedPlaylists[0];
        longPl.trackCount = 2500;
        m_playlistDetail->setPlaylist(longPl, longDemoSongs);
        pushDetailPage(m_playlistDetail);
        snap(QStringLiteral("playlist_detail"));
        popDetailPage();

        openNowPlaying(true);
        snap(QStringLiteral("nowplaying_lyrics"));
        m_nowPlaying->showQueueTab();
        snap(QStringLiteral("nowplaying_queue"));

        // Narrow 820x560 NowPlaying check
        if (mode == ThemeMode::Dark) {
            m_nowPlaying->showLyricsTab();
            resize(820, 560);
            snap(QStringLiteral("nowplaying_narrow"));
            resize(1280, 820);
            pump();
        }
        closeNowPlaying();

        EqualizerDialog eq(m_ctx.theme, true, QStringLiteral("流行"),
                           EqualizerModel::findBuiltInPreset(QStringLiteral("流行"))->gainsMb, {}, this);
        eq.resize(780, 620);
        eq.show();
        pump();
        eq.grab().save(outDir + QLatin1Char('/') + prefix + QStringLiteral("_equalizer.png"));
        eq.close();

        if (mode == ThemeMode::Dark) {
            if (m_desktopLyrics) {
                m_desktopLyrics->resize(700, 128);
                m_desktopLyrics->show();
                pump();
                m_desktopLyrics->grab().save(outDir + QStringLiteral("/dark_desktop_lyrics.png"));
                m_desktopLyrics->hide();
            }
            RecognizeDialog rec(m_ctx.theme, m_ctx.providers, m_ctx.artwork, this);
            rec.resize(520, 560);
            rec.show();
            pump();
            rec.grab().save(outDir + QStringLiteral("/dark_recognize.png"));
            rec.close();
        }
    };

    captureMode(QStringLiteral("dark"), ThemeMode::Dark);
    captureMode(QStringLiteral("light"), ThemeMode::Light);
}

} // namespace arris
