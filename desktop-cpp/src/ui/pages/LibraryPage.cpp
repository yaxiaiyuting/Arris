#include "ui/pages/LibraryPage.hpp"

#include "core/QualityLadder.hpp"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLinearGradient>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QResizeEvent>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <unordered_set>

namespace arris {

namespace {

constexpr int kMaxInnerWidth = 1120;

QString transparentScrollStyle(ThemeManager* theme) {
    const auto pal = theme ? theme->palette() : ArrisPalette{};
    const QString handle = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.30).name(QColor::HexArgb);
    return QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollArea > QWidget > QWidget { background: transparent; }"
        "QScrollBar:vertical { width: 8px; background: transparent; margin: 2px; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 28px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
        .arg(handle);
}

QScrollArea* createTabScrollArea(ThemeManager* theme, QWidget* parent, QWidget** outContent) {
    auto* scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setStyleSheet(transparentScrollStyle(theme));

    auto* content = new QWidget(scroll);
    content->setAttribute(Qt::WA_TranslucentBackground, true);
    content->setStyleSheet(QStringLiteral("background: transparent;"));
    scroll->setWidget(content);
    if (outContent) *outContent = content;
    return scroll;
}

class ElidedLabel final : public QLabel {
public:
    explicit ElidedLabel(const QString& text, QWidget* parent = nullptr)
        : QLabel(text, parent) {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setFont(font());
        p.setPen(palette().color(foregroundRole()));
        const QFontMetrics fm(font());
        const QString elided = fm.elidedText(text(), Qt::ElideRight, std::max(0, width()));
        p.drawText(rect(), alignment() ? alignment() : (Qt::AlignLeft | Qt::AlignVCenter), elided);
    }
};

class TintedShortcutCard final : public QWidget {
public:
    enum class Tone : uint8_t { WarmPlum, DeepSpruce };

    TintedShortcutCard(ThemeManager* theme,
                       Tone tone,
                       std::function<void()> onClick,
                       QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme), m_tone(tone), m_onClick(std::move(onClick)) {
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(64);
        setMaximumHeight(74);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; m_pressed = false; update(); }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            m_pressed = true;
            update();
        } else {
            QWidget::mousePressEvent(e);
        }
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            const bool fire = m_pressed && rect().contains(e->position().toPoint());
            m_pressed = false;
            update();
            if (fire && m_onClick) m_onClick();
        } else {
            QWidget::mouseReleaseEvent(e);
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool dark = !m_theme || m_theme->isDark();
        QColor c0;
        QColor c1;
        if (m_tone == Tone::WarmPlum) {
            c0 = dark ? QColor(0x49, 0x39, 0x48) : QColor(0xF7, 0xE9, 0xDB);
            c1 = dark ? QColor(0x25, 0x24, 0x3B) : QColor(0xE9, 0xDF, 0xDF);
        } else {
            c0 = dark ? QColor(0x10, 0x49, 0x3C) : QColor(0xE4, 0xF0, 0xEA);
            c1 = dark ? QColor(0x13, 0x2C, 0x3C) : QColor(0xD6, 0xE8, 0xDF);
        }

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(r, AppShapes::Large, AppShapes::Large);

        QLinearGradient grad(r.topLeft(), r.bottomRight());
        grad.setColorAt(0.0, c0);
        grad.setColorAt(1.0, c1);
        p.fillPath(path, grad);

        if (m_hovered || m_pressed) {
            const QColor overlay = dark ? Qt::white : QColor(0x10, 0x24, 0x1D);
            p.fillPath(path, ThemeManager::withAlpha(overlay, m_pressed ? 0.10 : 0.05));
        }

        const QColor border = dark
            ? ThemeManager::withAlpha(Qt::white, 0.10)
            : ThemeManager::withAlpha(QColor(0x16, 0x30, 0x26), 0.10);
        p.setPen(QPen(border, 0.8));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }

private:
    ThemeManager* m_theme = nullptr;
    Tone m_tone = Tone::WarmPlum;
    std::function<void()> m_onClick;
    bool m_hovered = false;
    bool m_pressed = false;
};

class LibIconTextButton final : public QPushButton {
public:
    LibIconTextButton(ArrisIcon icon,
                      const QString& text,
                      ThemeManager* theme,
                      QWidget* parent = nullptr)
        : QPushButton(text, parent), m_icon(icon), m_theme(theme) {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setMinimumHeight(40);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

    QSize sizeHint() const override {
        const QFontMetrics fm(font());
        const int contentW = 16 + 7 + fm.horizontalAdvance(text());
        return {contentW + 34, std::max(40, fm.height() + 18)};
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
        QColor bg = pal.primary;
        QColor fg = pal.onPrimary;
        if (!isEnabled()) {
            bg = ThemeManager::withAlpha(pal.surfaceVariant, 0.85);
            fg = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.55);
        } else if (isDown()) {
            bg = ThemeManager::lerpColor(bg, fg, 0.14);
        } else if (m_hovered) {
            bg = ThemeManager::lerpColor(bg, fg, 0.08);
        }

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setBrush(bg);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(r, r.height() * 0.5, r.height() * 0.5);

        QFont f = font();
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        const QFontMetrics fm(f);
        const int iconPx = 15;
        const int gap = 6;
        const int textW = fm.horizontalAdvance(text());
        const double startX = (width() - (iconPx + gap + textW)) * 0.5;
        ArrisIcons::draw(p, m_icon, QRectF(startX, (height() - iconPx) * 0.5, iconPx, iconPx), fg, 1.9);
        p.setPen(fg);
        p.drawText(QRectF(startX + iconPx + gap, 0, textW + 2, height()),
                   Qt::AlignLeft | Qt::AlignVCenter, text());
    }

private:
    ArrisIcon m_icon = ArrisIcon::None;
    ThemeManager* m_theme = nullptr;
    bool m_hovered = false;
};

} // namespace

LibraryPage::LibraryPage(ThemeManager* theme,
                         LocalPlaylistStore* localPlaylistStore,
                         LocalLibraryStore* localLibraryStore,
                         SavedSongsStore* savedSongsStore,
                         OfflineAudioCache* offlineCache,
                         ArtworkCache* artworkCache,
                         SettingsStore* settingsStore,
                         QWidget* parent)
    : QWidget(parent),
      m_theme(theme),
      m_localPlaylistStore(localPlaylistStore),
      m_localLibraryStore(localLibraryStore),
      m_savedSongsStore(savedSongsStore),
      m_offlineCache(offlineCache),
      m_artworkCache(artworkCache),
      m_settingsStore(settingsStore) {
    if (m_settingsStore) {
        m_playlistListMode = m_settingsStore->settings().playlistListMode;
        for (const auto& sec : m_settingsStore->settings().collapsedPlaylistSections) {
            m_localCollapsed[sec.toStdString()] = true;
        }
    }

    m_songFilterTimer.setSingleShot(true);
    m_songFilterTimer.setInterval(120);
    connect(&m_songFilterTimer, &QTimer::timeout, this, &LibraryPage::applySongFilter);

    buildUi();
    updateThemeStyles();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this] {
            updateThemeStyles();
            markTabDirty(1, false);
            markTabDirty(2, false);
            markTabDirty(3, false);
            const int cur = m_stack ? m_stack->currentIndex() : 0;
            if (cur >= 1 && cur <= 3) {
                ensureTabBuilt(cur);
            }
        });
    }
    if (m_offlineCache) {
        connect(m_offlineCache, &OfflineAudioCache::cacheChanged, this, [this] {
            markTabDirty(3, true);
        }, Qt::QueuedConnection);
    }

    refresh();
}

void LibraryPage::buildUi() {
    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(28, 16, 28, 0);
    root->setSpacing(0);

    m_inner = new QWidget(this);
    m_inner->setMaximumWidth(kMaxInnerWidth);
    m_inner->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_inner->setStyleSheet(QStringLiteral("background: transparent;"));

    auto* contentLayout = new QVBoxLayout(m_inner);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(14);

    // Masthead
    m_masthead = new ArrisMasthead(QStringLiteral("音乐库"), m_theme, true, m_inner);
    contentLayout->addWidget(m_masthead);

    // Two compact side-by-side tinted shortcut cards (PC design: no redundant 一起听 card)
    auto* shortcutRow = new QHBoxLayout();
    shortcutRow->setSpacing(14);

    auto* importCard = new TintedShortcutCard(
        m_theme,
        TintedShortcutCard::Tone::DeepSpruce,
        [this] { onImportFolderClicked(); },
        m_inner);
    {
        auto* hl = new QHBoxLayout(importCard);
        hl->setContentsMargins(16, 12, 16, 12);
        hl->setSpacing(12);
        m_importIcon = new ArrisVectorIcon(ArrisIcon::FolderMusic, m_theme, 28, false, importCard);
        m_importIcon->setStrokeWidth(1.65);
        auto* vl = new QVBoxLayout();
        vl->setSpacing(2);
        m_importTitle = new ElidedLabel(QStringLiteral("导入本地音乐"), importCard);
        m_importTitle->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700; background: transparent;"));
        m_importSub = new ElidedLabel(QStringLiteral("选择文件夹并扫描 FLAC / MP3 / M4A"), importCard);
        m_importSub->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));
        vl->addWidget(m_importTitle);
        vl->addWidget(m_importSub);
        m_importChevron = new ArrisVectorIcon(ArrisIcon::ChevronRight, m_theme, 18, false, importCard);
        hl->addWidget(m_importIcon);
        hl->addLayout(vl, 1);
        hl->addWidget(m_importChevron);
    }

    shortcutRow->addWidget(importCard, 1);
#ifndef Q_OS_MACOS
    auto* recognizeCard = new TintedShortcutCard(
        m_theme,
        TintedShortcutCard::Tone::WarmPlum,
        [this] { emit openRecognizeRequested(); },
        m_inner);
    {
        auto* hl = new QHBoxLayout(recognizeCard);
        hl->setContentsMargins(16, 12, 16, 12);
        hl->setSpacing(12);
        m_recognizeIcon = new ArrisVectorIcon(ArrisIcon::Mic, m_theme, 26, false, recognizeCard);
        m_recognizeIcon->setStrokeWidth(1.75);
        auto* vl = new QVBoxLayout();
        vl->setSpacing(2);
        m_recognizeTitle = new ElidedLabel(QStringLiteral("听歌识曲"), recognizeCard);
        m_recognizeTitle->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700; background: transparent;"));
        m_recognizeSub = new ElidedLabel(QStringLiteral("采集麦克风或系统音频，快速识别歌曲"), recognizeCard);
        m_recognizeSub->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));
        vl->addWidget(m_recognizeTitle);
        vl->addWidget(m_recognizeSub);
        m_recognizeWaves = new ArrisSoundWavesWidget(m_theme, 72, 26, recognizeCard);
        m_recognizeChevron = new ArrisVectorIcon(ArrisIcon::ChevronRight, m_theme, 18, false, recognizeCard);
        hl->addWidget(m_recognizeIcon);
        hl->addLayout(vl, 1);
        hl->addWidget(m_recognizeWaves);
        hl->addWidget(m_recognizeChevron);
    }

    shortcutRow->addWidget(recognizeCard, 1);
#endif
    contentLayout->addLayout(shortcutRow);

    // Segmented Tabs (exact Arris order)
    m_tabs = new ArrisSegmentedTabs(
        {QStringLiteral("单曲"), QStringLiteral("歌单"), QStringLiteral("专辑"), QStringLiteral("离线")},
        m_theme, 0, m_inner);
    contentLayout->addWidget(m_tabs);

    // Stack (fills remaining viewport height — zero outer QScrollArea void!)
    m_stack = new QStackedWidget(m_inner);
    m_stack->setStyleSheet(QStringLiteral("background: transparent;"));
    connect(m_tabs, &ArrisSegmentedTabs::currentChanged, this, [this](int idx) {
        if (m_stack) m_stack->setCurrentIndex(idx);
        ensureTabBuilt(idx);
    });

    // ---- Tab 0: 单曲 (Virtualized SongListView) ----
    {
        auto* songsPage = new QWidget(m_stack);
        auto* songsPageLayout = new QVBoxLayout(songsPage);
        songsPageLayout->setContentsMargins(0, 2, 0, 12);
        songsPageLayout->setSpacing(10);

        auto* songToolbar = new QHBoxLayout();
        songToolbar->setSpacing(10);
        m_songFilter = new ArrisSearchField(m_theme, QStringLiteral("筛选已收藏与本地单曲…"), songsPage);
        m_songFilter->setMaximumWidth(360);
        // Only connect textChanged (clear() already emits textChanged(""))
        connect(m_songFilter, &ArrisSearchField::textChanged, this, [this](const QString&) {
            m_songFilterTimer.start();
        });

        auto* playAllBtn = new LibIconTextButton(ArrisIcon::Play, QStringLiteral("播放全部"), m_theme, songsPage);
        connect(playAllBtn, &QPushButton::clicked, this, [this] {
            if (!m_songListView) return;
            const auto visible = m_songListView->songModel()->visibleSongs();
            if (!visible.empty()) {
                emit playSongRequested(visible.front(), visible);
            }
        });

        auto* scanBtn = new ArrisButton(QStringLiteral("扫描本地"), m_theme, ArrisButton::Style::Secondary, songsPage);
        connect(scanBtn, &QPushButton::clicked, this, &LibraryPage::scanLocalRequested);

        m_songCountLabel = new QLabel(songsPage);
        m_songCountLabel->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));

        songToolbar->addWidget(m_songFilter, 1);
        songToolbar->addStretch();
        songToolbar->addWidget(m_songCountLabel);
        songToolbar->addWidget(scanBtn);
        songToolbar->addWidget(playAllBtn);
        songsPageLayout->addLayout(songToolbar);

        m_songsViewStack = new QStackedWidget(songsPage);
        m_songsViewStack->setStyleSheet(QStringLiteral("background: transparent;"));

        // Empty state page
        auto* emptyHost = new QWidget(m_songsViewStack);
        auto* emptyHostLayout = new QVBoxLayout(emptyHost);
        emptyHostLayout->setContentsMargins(0, 0, 0, 0);
        auto* emptyCard = new ArrisSurface(m_theme, AppShapes::Large, false, emptyHost);
        auto* emptyVl = new QVBoxLayout(emptyCard);
        emptyVl->setContentsMargins(28, 36, 28, 36);
        emptyVl->setSpacing(10);
        auto* emptyArt = new ArrisRecordSleeveWidget(m_theme, 108, emptyCard);
        m_songsEmptyTitle = new QLabel(QStringLiteral("还没有可播放的单曲"), emptyCard);
        m_songsEmptyTitle->setAlignment(Qt::AlignCenter);
        m_songsEmptyDesc = new QLabel(QStringLiteral("收藏在线歌曲，或点击上方「导入本地音乐」扫描本地音频文件夹。"), emptyCard);
        m_songsEmptyDesc->setAlignment(Qt::AlignCenter);
        m_songsEmptyDesc->setWordWrap(true);
        emptyVl->addWidget(emptyArt, 0, Qt::AlignHCenter);
        emptyVl->addWidget(m_songsEmptyTitle);
        emptyVl->addWidget(m_songsEmptyDesc);
        emptyHostLayout->addWidget(emptyCard);
        emptyHostLayout->addStretch(1);
        m_songsViewStack->addWidget(emptyHost);

        // Virtualized list page
        m_songListView = new SongListView(m_theme, SongRowDelegate::Style::List, m_songsViewStack);
        m_songListView->setArtworkCache(m_artworkCache);
        m_songListView->viewport()->setAutoFillBackground(false);
        connect(m_songListView, &SongListView::songActivated, this, [this](const SongItem& s, int) {
            if (!m_songListView) return;
            emit playSongRequested(s, m_songListView->songModel()->visibleSongs());
        });
        connect(m_songListView, &SongListView::playNextClicked, this, &LibraryPage::playNextRequested);
        connect(m_songListView, &SongListView::moreClicked, this, &LibraryPage::songMoreRequested);
        m_songsViewStack->addWidget(m_songListView);

        songsPageLayout->addWidget(m_songsViewStack, 1);
        m_stack->addWidget(songsPage);
    }

    // ---- Tab 1: 歌单 ----
    {
        auto* playlistsPage = new QWidget(m_stack);
        auto* playlistsPageLayout = new QVBoxLayout(playlistsPage);
        playlistsPageLayout->setContentsMargins(0, 2, 0, 0);
        playlistsPageLayout->setSpacing(12);

        auto* plToolbar = new QHBoxLayout();
        plToolbar->setSpacing(10);
        m_playlistSummaryLabel = new QLabel(playlistsPage);
        m_playlistSummaryLabel->setStyleSheet(QStringLiteral("font-size: 13px; background: transparent;"));

        auto* newPlBtn = new ArrisButton(QStringLiteral("+ 新建歌单"), m_theme, ArrisButton::Style::Primary, playlistsPage);
        connect(newPlBtn, &QPushButton::clicked, this, &LibraryPage::onCreatePlaylistClicked);

        m_listModeBtn = new ArrisIconButton(ArrisIcon::ListView, m_theme, 36, false, playlistsPage);
        m_listModeBtn->setToolTip(QStringLiteral("列表视图"));
        m_listModeBtn->setActive(m_playlistListMode);

        m_cardModeBtn = new ArrisIconButton(ArrisIcon::GridView, m_theme, 36, false, playlistsPage);
        m_cardModeBtn->setToolTip(QStringLiteral("网格视图"));
        m_cardModeBtn->setActive(!m_playlistListMode);

        connect(m_listModeBtn, &QPushButton::clicked, this, [this] {
            if (m_playlistListMode) return;
            m_playlistListMode = true;
            m_listModeBtn->setActive(true);
            m_cardModeBtn->setActive(false);
            if (m_settingsStore) {
                m_settingsStore->update([](AppSettings& s) { s.playlistListMode = true; });
            }
            markTabDirty(1, true);
        });
        connect(m_cardModeBtn, &QPushButton::clicked, this, [this] {
            if (!m_playlistListMode) return;
            m_playlistListMode = false;
            m_listModeBtn->setActive(false);
            m_cardModeBtn->setActive(true);
            if (m_settingsStore) {
                m_settingsStore->update([](AppSettings& s) { s.playlistListMode = false; });
            }
            markTabDirty(1, true);
        });

        plToolbar->addWidget(m_playlistSummaryLabel);
        plToolbar->addStretch();
        plToolbar->addWidget(m_listModeBtn);
        plToolbar->addWidget(m_cardModeBtn);
        plToolbar->addWidget(newPlBtn);
        playlistsPageLayout->addLayout(plToolbar);

        m_playlistsScroll = createTabScrollArea(m_theme, playlistsPage, &m_playlistsContent);
        auto* plScrollLayout = new QVBoxLayout(m_playlistsContent);
        plScrollLayout->setContentsMargins(0, 0, 4, 24);
        plScrollLayout->setSpacing(16);

        m_playlistsSectionsLayout = new QVBoxLayout();
        m_playlistsSectionsLayout->setContentsMargins(0, 0, 0, 0);
        m_playlistsSectionsLayout->setSpacing(16);
        plScrollLayout->addLayout(m_playlistsSectionsLayout);
        plScrollLayout->addStretch(1);

        playlistsPageLayout->addWidget(m_playlistsScroll, 1);
        m_stack->addWidget(playlistsPage);
    }

    // ---- Tab 2: 专辑 ----
    {
        auto* albumsPage = new QWidget(m_stack);
        auto* albumsPageLayout = new QVBoxLayout(albumsPage);
        albumsPageLayout->setContentsMargins(0, 2, 0, 0);
        albumsPageLayout->setSpacing(12);

        auto* filterRow = new QHBoxLayout();
        filterRow->setSpacing(8);
        const std::vector<std::pair<int, QString>> filters = {
            {-1, QStringLiteral("全部")},
            {static_cast<int>(MusicSource::Netease), sourceFriendlyName(MusicSource::Netease)},
            {static_cast<int>(MusicSource::QqMusic), sourceFriendlyName(MusicSource::QqMusic)},
            {static_cast<int>(MusicSource::Local), sourceFriendlyName(MusicSource::Local)},
        };
        for (const auto& [code, label] : filters) {
            auto* chip = new ArrisChip(label, m_theme, code == m_albumFilterSource, albumsPage);
            connect(chip, &QPushButton::clicked, this, [this, code] {
                m_albumFilterSource = code;
                for (const auto& [c, ch] : m_albumFilterChips) {
                    ch->setSelected(c == m_albumFilterSource);
                }
                markTabDirty(2, true);
            });
            m_albumFilterChips.emplace_back(code, chip);
            filterRow->addWidget(chip);
        }
        filterRow->addStretch();
        albumsPageLayout->addLayout(filterRow);

        QWidget* albumsScrollContent = nullptr;
        m_albumsScroll = createTabScrollArea(m_theme, albumsPage, &albumsScrollContent);
        auto* albumsScrollLayout = new QVBoxLayout(albumsScrollContent);
        albumsScrollLayout->setContentsMargins(0, 0, 4, 24);
        albumsScrollLayout->setSpacing(0);

        m_albumsContainer = new QWidget(albumsScrollContent);
        m_albumsContainer->setStyleSheet(QStringLiteral("background: transparent;"));
        albumsScrollLayout->addWidget(m_albumsContainer);
        albumsScrollLayout->addStretch(1);

        albumsPageLayout->addWidget(m_albumsScroll, 1);
        m_stack->addWidget(albumsPage);
    }

    // ---- Tab 3: 离线 ----
    {
        auto* offlinePage = new QWidget(m_stack);
        auto* offlinePageLayout = new QVBoxLayout(offlinePage);
        offlinePageLayout->setContentsMargins(0, 2, 0, 0);
        offlinePageLayout->setSpacing(12);

        auto* usageCard = new ArrisSurface(m_theme, AppShapes::Large, false, offlinePage);
        auto* usageLayout = new QVBoxLayout(usageCard);
        usageLayout->setContentsMargins(18, 14, 18, 14);
        usageLayout->setSpacing(10);

        auto* usageTop = new QHBoxLayout();
        auto* usageTextCol = new QVBoxLayout();
        usageTextCol->setSpacing(2);
        m_offlineUsageLabel = new QLabel(QStringLiteral("离线缓存占用"), usageCard);
        m_offlineUsageLabel->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 600; background: transparent;"));
        m_offlineLimitLabel = new QLabel(usageCard);
        m_offlineLimitLabel->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));
        usageTextCol->addWidget(m_offlineUsageLabel);
        usageTextCol->addWidget(m_offlineLimitLabel);

        m_offlineClearBtn = new ArrisButton(QStringLiteral("清空缓存"), m_theme, ArrisButton::Style::Secondary, usageCard);
        connect(m_offlineClearBtn, &QPushButton::clicked, this, &LibraryPage::onClearOfflineClicked);

        usageTop->addLayout(usageTextCol, 1);
        usageTop->addWidget(m_offlineClearBtn);
        usageLayout->addLayout(usageTop);

        m_offlineProgress = new QProgressBar(usageCard);
        m_offlineProgress->setTextVisible(false);
        m_offlineProgress->setFixedHeight(8);
        m_offlineProgress->setRange(0, 1000);
        usageLayout->addWidget(m_offlineProgress);

        offlinePageLayout->addWidget(usageCard);

        m_offlineScroll = createTabScrollArea(m_theme, offlinePage, &m_offlineContent);
        auto* offScrollLayout = new QVBoxLayout(m_offlineContent);
        offScrollLayout->setContentsMargins(0, 0, 4, 24);
        offScrollLayout->setSpacing(6);

        m_offlineListLayout = new QVBoxLayout();
        m_offlineListLayout->setContentsMargins(0, 0, 0, 0);
        m_offlineListLayout->setSpacing(6);
        offScrollLayout->addLayout(m_offlineListLayout);
        offScrollLayout->addStretch(1);

        offlinePageLayout->addWidget(m_offlineScroll, 1);
        m_stack->addWidget(offlinePage);
    }

    contentLayout->addWidget(m_stack, 1);

    root->addStretch(0);
    root->addWidget(m_inner, 1);
    root->addStretch(0);
}

void LibraryPage::updateThemeStyles() {
    if (!m_theme) return;
    const auto& p = m_theme->palette();
    const bool dark = p.isDark;
    const QString primaryColor = p.onSurface.name();
    const QString mutedColor = p.onSurfaceVariant.name();
    const QColor barAccent = dark ? p.primary : p.accentInk;

    const QColor plumTitle = dark ? QColor(0xFF, 0xFF, 0xFF) : QColor(0x1E, 0x28, 0x22);
    const QColor plumSub = dark ? QColor(255, 255, 255, 198) : QColor(0x1E, 0x28, 0x22, 180);
    const QColor spruceTitle = dark ? QColor(0xFF, 0xFF, 0xFF) : QColor(0x16, 0x30, 0x26);
    const QColor spruceSub = dark ? QColor(255, 255, 255, 198) : QColor(0x16, 0x30, 0x26, 180);

    if (m_importTitle) m_importTitle->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700; color: %1; background: transparent;").arg(spruceTitle.name()));
    if (m_importSub) m_importSub->setStyleSheet(QStringLiteral("font-size: 12px; color: rgba(%1,%2,%3,%4); background: transparent;")
        .arg(spruceSub.red()).arg(spruceSub.green()).arg(spruceSub.blue()).arg(spruceSub.alphaF(), 0, 'f', 2));
    if (m_importIcon) m_importIcon->setColor(dark ? QColor(0xA3, 0xF6, 0xD4) : QColor(0x16, 0x30, 0x26));
    if (m_importChevron) m_importChevron->setColor(ThemeManager::withAlpha(spruceTitle, 0.72));

    if (m_recognizeTitle) m_recognizeTitle->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700; color: %1; background: transparent;").arg(plumTitle.name()));
    if (m_recognizeSub) m_recognizeSub->setStyleSheet(QStringLiteral("font-size: 12px; color: rgba(%1,%2,%3,%4); background: transparent;")
        .arg(plumSub.red()).arg(plumSub.green()).arg(plumSub.blue()).arg(plumSub.alphaF(), 0, 'f', 2));
    if (m_recognizeIcon) m_recognizeIcon->setColor(dark ? QColor(0xE8, 0xD5, 0xFF) : QColor(0x3B, 0x23, 0x45));
    if (m_recognizeWaves) m_recognizeWaves->setColor(dark ? QColor(0xE8, 0xD5, 0xFF) : QColor(0x3B, 0x23, 0x45));
    if (m_recognizeChevron) m_recognizeChevron->setColor(ThemeManager::withAlpha(plumTitle, 0.72));

    if (m_songCountLabel) m_songCountLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;").arg(mutedColor));
    if (m_songsEmptyTitle) m_songsEmptyTitle->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600; color: %1; background: transparent;").arg(primaryColor));
    if (m_songsEmptyDesc) m_songsEmptyDesc->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;").arg(mutedColor));
    if (m_playlistSummaryLabel) m_playlistSummaryLabel->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;").arg(mutedColor));
    if (m_offlineUsageLabel) m_offlineUsageLabel->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 600; color: %1; background: transparent;").arg(primaryColor));
    if (m_offlineLimitLabel) m_offlineLimitLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;").arg(mutedColor));
    if (m_offlineProgress) {
        m_offlineProgress->setStyleSheet(
            QStringLiteral("QProgressBar { background: %1; border-radius: 4px; border: none; }"
                           "QProgressBar::chunk { background: %2; border-radius: 4px; }")
                .arg(p.surfaceContainerHighest.name(), barAccent.name()));
    }

    const QString scrollStyle = transparentScrollStyle(m_theme);
    if (m_playlistsScroll) m_playlistsScroll->setStyleSheet(scrollStyle);
    if (m_albumsScroll) m_albumsScroll->setStyleSheet(scrollStyle);
    if (m_offlineScroll) m_offlineScroll->setStyleSheet(scrollStyle);
}

void LibraryPage::ensureTabBuilt(int index) {
    if (index < 0 || index >= 4) return;
    if (!m_dirtyTabs[static_cast<size_t>(index)]) return;
    m_dirtyTabs[static_cast<size_t>(index)] = false;

    switch (index) {
        case 0: rebuildSongsList(); break;
        case 1: rebuildPlaylistsTab(); break;
        case 2: rebuildAlbumsTab(); break;
        case 3: rebuildOfflineTab(); break;
        default: break;
    }
}

void LibraryPage::markTabDirty(int index, bool rebuildIfActive) {
    if (index < 0 || index >= 4) return;
    m_dirtyTabs[static_cast<size_t>(index)] = true;
    const int cur = m_stack ? m_stack->currentIndex() : 0;
    if (rebuildIfActive && cur == index) {
        ensureTabBuilt(index);
    }
}

void LibraryPage::refresh() {
    m_dirtyTabs.fill(true);
    const int cur = m_stack ? m_stack->currentIndex() : 0;
    ensureTabBuilt(cur);
}

void LibraryPage::setCurrentTab(int index) {
    if (index < 0 || index >= 4) return;
    if (m_tabs) m_tabs->setCurrentIndex(index, false);
    if (m_stack) m_stack->setCurrentIndex(index);
    ensureTabBuilt(index);
}

void LibraryPage::setRemotePlaylists(MusicSource source, const std::vector<Playlist>& playlists) {
    if (source == MusicSource::Netease) {
        m_ncmPlaylists = playlists;
    } else if (source == MusicSource::QqMusic) {
        m_qmPlaylists = playlists;
    }
    markTabDirty(1, true);
}

void LibraryPage::setSavedSongs(const std::vector<SongItem>& songs) {
    m_savedSongs = songs;
    m_hasExplicitSavedSongs = true;
    markTabDirty(0, true);
    markTabDirty(2, true);
}

void LibraryPage::setLocalSongs(const std::vector<SongItem>& songs) {
    m_localSongs = songs;
    m_hasExplicitLocalSongs = true;
    markTabDirty(0, true);
    markTabDirty(2, true);
}

void LibraryPage::setSavedAlbums(const std::vector<AlbumDetail>& albums) {
    m_savedAlbums = albums;
    markTabDirty(2, true);
}

void LibraryPage::setActiveSong(const TrackKey& key) {
    m_activeKey = key;
    if (m_songListView) {
        m_songListView->setActiveSong(key.isValid() ? std::optional<TrackKey>(key) : std::nullopt);
    }
    markTabDirty(3, true);
}

void LibraryPage::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int refWidth = m_inner && m_inner->width() > 0 ? m_inner->width() : std::max(320, width() - 56);
    const int cols = cardColumnsForWidth(refWidth);
    if (!m_playlistListMode && cols != m_lastPlaylistColumns) {
        markTabDirty(1, true);
    }
    if (cols != m_lastAlbumColumns) {
        markTabDirty(2, true);
    }
}

int LibraryPage::cardColumnsForWidth(int width) const {
    const int avail = std::max(320, width);
    return std::clamp(avail / 184, 2, 6);
}

void LibraryPage::clearLayout(QLayout* layout) {
    if (!layout) return;
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        } else if (QLayout* sub = item->layout()) {
            clearLayout(sub);
        }
        delete item;
    }
}

QString LibraryPage::formatBytes(int64_t bytes) {
    if (bytes < 0) bytes = 0;
    const double kb = 1024.0;
    const double mb = kb * 1024.0;
    const double gb = mb * 1024.0;
    if (bytes >= static_cast<int64_t>(gb)) {
        return QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / gb, 0, 'f', 2);
    }
    if (bytes >= static_cast<int64_t>(mb)) {
        return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / mb, 0, 'f', 1);
    }
    if (bytes >= static_cast<int64_t>(kb)) {
        return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / kb, 0, 'f', 0);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

std::vector<SongItem> LibraryPage::mergedSongs() const {
    std::vector<SongItem> out;
    std::unordered_set<TrackKey, TrackKeyHash> seen;

    auto appendUnique = [&](const std::vector<SongItem>& src) {
        for (const auto& s : src) {
            const TrackKey tk = s.trackKey();
            if (seen.insert(tk).second) {
                out.push_back(s);
            }
        }
    };

    if (m_hasExplicitSavedSongs) {
        appendUnique(m_savedSongs);
    } else if (m_savedSongsStore) {
        appendUnique(m_savedSongsStore->visibleSongs());
    }

    if (m_hasExplicitLocalSongs) {
        appendUnique(m_localSongs);
    } else if (m_localLibraryStore) {
        appendUnique(m_localLibraryStore->songs());
    }

    return out;
}

void LibraryPage::rebuildSongsList() {
    if (!m_songListView) return;
    const auto all = mergedSongs();
    m_songListView->setSongs(all, true);
    m_songListView->setFilterText(m_songFilter ? m_songFilter->text() : QString{});
    m_songListView->setActiveSong(m_activeKey.isValid() ? std::optional<TrackKey>(m_activeKey) : std::nullopt);
    updateSongsEmptyState();
}

void LibraryPage::applySongFilter() {
    if (!m_songListView) return;
    if (m_dirtyTabs[0]) {
        ensureTabBuilt(0);
        return;
    }
    m_songListView->setFilterText(m_songFilter ? m_songFilter->text() : QString{});
    updateSongsEmptyState();
}

void LibraryPage::updateSongsEmptyState() {
    if (!m_songListView) return;
    const auto* model = m_songListView->songModel();
    const int visibleCount = model ? model->visibleSongCount() : 0;
    const int totalCount = model ? static_cast<int>(model->allSongs().size()) : 0;

    if (m_songCountLabel) {
        if (totalCount > 0 && visibleCount != totalCount) {
            m_songCountLabel->setText(QStringLiteral("%1 / %2 首歌曲").arg(visibleCount).arg(totalCount));
        } else {
            m_songCountLabel->setText(QStringLiteral("%1 首歌曲").arg(visibleCount));
        }
    }

    if (visibleCount == 0) {
        if (m_songsEmptyTitle) {
            m_songsEmptyTitle->setText(
                totalCount == 0 ? QStringLiteral("还没有可播放的单曲") : QStringLiteral("没有匹配的歌曲"));
        }
        if (m_songsEmptyDesc) {
            m_songsEmptyDesc->setText(
                totalCount == 0
                    ? QStringLiteral("收藏在线歌曲，或点击上方「导入本地音乐」扫描本地音频文件夹。")
                    : QStringLiteral("请尝试其他筛选关键词。"));
        }
        if (m_songsViewStack) m_songsViewStack->setCurrentIndex(0);
    } else {
        if (m_songsViewStack) m_songsViewStack->setCurrentIndex(1);
    }
}

bool LibraryPage::isSectionCollapsed(const QString& sectionKey) const {
    const auto it = m_localCollapsed.find(sectionKey.toStdString());
    return it != m_localCollapsed.end() && it->second;
}

void LibraryPage::toggleSectionCollapsed(const QString& sectionKey) {
    const std::string stdKey = sectionKey.toStdString();
    m_localCollapsed[stdKey] = !isSectionCollapsed(sectionKey);

    if (m_settingsStore) {
        QStringList collapsed;
        for (const auto& [k, v] : m_localCollapsed) {
            if (v) collapsed.push_back(QString::fromStdString(k));
        }
        m_settingsStore->update([collapsed](AppSettings& s) {
            s.collapsedPlaylistSections = collapsed;
        });
    }
    markTabDirty(1, true);
}

void LibraryPage::onCreatePlaylistClicked() {
    QPointer<LibraryPage> self(this);
    bool ok = false;
    const QString name = QInputDialog::getText(
        this,
        QStringLiteral("新建本地歌单"),
        QStringLiteral("请输入歌单名称："),
        QLineEdit::Normal,
        QString(),
        &ok).trimmed();
    if (!self || !ok || name.isEmpty()) return;

    // Emit signal only — MainWindow owns creating & saving the playlist once
    emit playlistCreateRequested(name);
}

void LibraryPage::rebuildPlaylistsTab() {
    clearLayout(m_playlistsSectionsLayout);

    std::vector<Playlist> localLists;
    if (m_localPlaylistStore) {
        const auto& lps = m_localPlaylistStore->playlists();
        localLists.reserve(lps.size());
        for (const auto& lp : lps) {
            Playlist pl;
            pl.key = lp.key;
            pl.name = lp.name;
            pl.trackCount = m_localPlaylistStore->visibleTrackCount(lp.key);
            pl.isOwned = true;
            pl.updatedAt = lp.updatedAt;
            pl.dirId = lp.dirId;
            const QString cover = m_localPlaylistStore->firstCoverUrl(lp.key);
            if (!cover.isEmpty()) pl.coverUrl = cover.toStdString();
            localLists.push_back(std::move(pl));
        }
    }

    const int totalCount = static_cast<int>(localLists.size() + m_ncmPlaylists.size() + m_qmPlaylists.size());
    if (m_playlistSummaryLabel) {
        m_playlistSummaryLabel->setText(QStringLiteral("共 %1 个歌单").arg(totalCount));
    }

    const int refWidth = m_inner && m_inner->width() > 0 ? m_inner->width() : std::max(320, width() - 56);
    const int cols = cardColumnsForWidth(refWidth);
    m_lastPlaylistColumns = cols;

    struct SectionSpec {
        QString key;
        QString title;
        std::vector<Playlist> items;
        bool isLocal = false;
    };

    const std::vector<SectionSpec> sections = {
        {QStringLiteral("local"), QStringLiteral("本地歌单"), localLists, true},
        {QStringLiteral("netease"), QStringLiteral("网易云歌单"), m_ncmPlaylists, false},
        {QStringLiteral("qqmusic"), QStringLiteral("QQ 音乐歌单"), m_qmPlaylists, false},
    };

    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};

    for (const auto& sec : sections) {
        auto* sectionWidget = new QWidget(m_playlistsContent);
        auto* secLayout = new QVBoxLayout(sectionWidget);
        secLayout->setContentsMargins(0, 0, 0, 0);
        secLayout->setSpacing(10);

        const bool collapsed = isSectionCollapsed(sec.key);

        auto* headerRow = new QHBoxLayout();
        headerRow->setSpacing(10);

        auto* secTitle = new QLabel(sec.title, sectionWidget);
        secTitle->setStyleSheet(
            QStringLiteral("font-size: 15px; font-weight: 700; color: %1; background: transparent;")
                .arg(palette.onSurface.name()));
        headerRow->addWidget(secTitle);

        auto* countLabel = new QLabel(QString::number(sec.items.size()), sectionWidget);
        countLabel->setStyleSheet(
            QStringLiteral("font-size: 12px; font-weight: 600; color: %1; background: transparent;")
                .arg(palette.onSurfaceVariant.name()));
        headerRow->addWidget(countLabel);

        headerRow->addStretch();

        const QString foldLabel = collapsed
            ? QStringLiteral("展开全部 %1 个").arg(sec.items.size())
            : QStringLiteral("收起");
        auto* foldBtn = new QPushButton(foldLabel, sectionWidget);
        foldBtn->setCursor(Qt::PointingHandCursor);
        foldBtn->setFocusPolicy(Qt::NoFocus);
        foldBtn->setFlat(true);
        foldBtn->setStyleSheet(
            QStringLiteral("QPushButton { border: none; background: transparent; "
                           "font-size: 12px; font-weight: 600; color: %1; padding: 4px 6px; }"
                           "QPushButton:hover { text-decoration: underline; }")
                .arg(palette.accentInk.name()));
        connect(foldBtn, &QPushButton::clicked, this, [this, k = sec.key] {
            toggleSectionCollapsed(k);
        });
        headerRow->addWidget(foldBtn);
        secLayout->addLayout(headerRow);

        if (!collapsed) {
            if (sec.items.empty()) {
                auto* empty = new QLabel(
                    sec.isLocal ? QStringLiteral("暂无本地歌单，点击「+ 新建歌单」创建。")
                                : QStringLiteral("暂无可显示的歌单。"),
                    sectionWidget);
                empty->setStyleSheet(
                    QStringLiteral("font-size: 13px; color: %1; padding: 6px 4px; background: transparent;")
                        .arg(palette.onSurfaceVariant.name()));
                secLayout->addWidget(empty);
            } else if (m_playlistListMode) {
                auto* listLayout = new QVBoxLayout();
                listLayout->setSpacing(6);
                for (const auto& pl : sec.items) {
                    auto* card = new PlaylistCardWidget(pl, m_theme, PlaylistCardWidget::Mode::List, 56, sectionWidget);
                    if (m_artworkCache) {
                        const QString cover = pl.coverUrlQ();
                        if (!cover.isEmpty()) {
                            QPointer<PlaylistCardWidget> safeCard(card);
                            m_artworkCache->loadImage(cover, 112, [safeCard](const QPixmap& pm) {
                                if (safeCard && !pm.isNull()) safeCard->setCoverPixmap(pm);
                            });
                        }
                    }
                    connect(card, &PlaylistCardWidget::opened, this, &LibraryPage::playlistOpened);
                    connect(card, &PlaylistCardWidget::playClicked, this, &LibraryPage::playlistPlayRequested);
                    connect(card, &PlaylistCardWidget::contextMenuRequested, this, &LibraryPage::playlistMoreRequested);
                    listLayout->addWidget(card);
                }
                secLayout->addLayout(listLayout);
            } else {
                auto* grid = new QGridLayout();
                grid->setSpacing(14);
                grid->setContentsMargins(0, 0, 0, 0);
                for (size_t i = 0; i < sec.items.size(); ++i) {
                    const auto& pl = sec.items[i];
                    auto* card = new PlaylistCardWidget(pl, m_theme, PlaylistCardWidget::Mode::Card, 152, sectionWidget);
                    if (m_artworkCache) {
                        const QString cover = pl.coverUrlQ();
                        if (!cover.isEmpty()) {
                            QPointer<PlaylistCardWidget> safeCard(card);
                            m_artworkCache->loadImage(cover, 304, [safeCard](const QPixmap& pm) {
                                if (safeCard && !pm.isNull()) safeCard->setCoverPixmap(pm);
                            });
                        }
                    }
                    connect(card, &PlaylistCardWidget::opened, this, &LibraryPage::playlistOpened);
                    connect(card, &PlaylistCardWidget::playClicked, this, &LibraryPage::playlistPlayRequested);
                    connect(card, &PlaylistCardWidget::contextMenuRequested, this, &LibraryPage::playlistMoreRequested);
                    grid->addWidget(card, static_cast<int>(i) / cols, static_cast<int>(i) % cols);
                }
                for (int c = 0; c < cols; ++c) {
                    grid->setColumnStretch(c, 1);
                }
                secLayout->addLayout(grid);
            }
        }

        m_playlistsSectionsLayout->addWidget(sectionWidget);
    }
}

std::vector<AlbumDetail> LibraryPage::effectiveAlbums() const {
    if (!m_savedAlbums.empty()) return m_savedAlbums;

    std::vector<AlbumDetail> derived;
    QSet<QString> seen;
    for (const auto& s : mergedSongs()) {
        if (!s.album || !s.album->name || s.album->name->empty()) continue;
        const MusicSource src = s.resolvedSource();
        const QString key = sourceKeyQ(src) + QLatin1Char(':') + QString::fromStdString(*s.album->name);
        if (seen.contains(key)) continue;
        seen.insert(key);
        AlbumDetail ad;
        ad.source = src;
        ad.id = s.album->id.value_or(0);
        ad.name = *s.album->name;
        ad.mid = s.album->mid;
        ad.picUrl = s.album->picUrl;
        if (!s.artists.empty()) ad.artist = s.artists.front();
        derived.push_back(std::move(ad));
    }
    return derived;
}

void LibraryPage::rebuildAlbumsTab() {
    if (!m_albumsContainer) return;
    if (QLayout* old = m_albumsContainer->layout()) {
        clearLayout(old);
        delete old;
    }

    auto* outer = new QVBoxLayout(m_albumsContainer);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(10);

    std::vector<AlbumDetail> filtered;
    for (const auto& al : effectiveAlbums()) {
        if (m_albumFilterSource >= 0 && static_cast<int>(al.source) != m_albumFilterSource) continue;
        filtered.push_back(al);
    }

    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};

    if (filtered.empty()) {
        auto* empty = new ArrisSurface(m_theme, AppShapes::Large, false, m_albumsContainer);
        auto* vl = new QVBoxLayout(empty);
        vl->setContentsMargins(28, 36, 28, 36);
        vl->setSpacing(10);
        auto* emptyArt = new ArrisRecordSleeveWidget(m_theme, 108, empty);
        auto* title = new QLabel(QStringLiteral("暂无收藏专辑"), empty);
        title->setAlignment(Qt::AlignCenter);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600; color: %1; background: transparent;").arg(palette.onSurface.name()));
        auto* desc = new QLabel(QStringLiteral("在搜索或歌曲详情中浏览专辑，或扫描本地音乐后自动聚合。"), empty);
        desc->setAlignment(Qt::AlignCenter);
        desc->setWordWrap(true);
        desc->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));
        vl->addWidget(emptyArt, 0, Qt::AlignHCenter);
        vl->addWidget(title);
        vl->addWidget(desc);
        outer->addWidget(empty);
        return;
    }

    const int refWidth = m_inner && m_inner->width() > 0 ? m_inner->width() : std::max(320, width() - 56);
    const int cols = cardColumnsForWidth(refWidth);
    m_lastAlbumColumns = cols;

    auto* grid = new QGridLayout();
    grid->setSpacing(14);
    for (size_t i = 0; i < filtered.size(); ++i) {
        const auto& album = filtered[i];
        auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, m_albumsContainer);
        card->setClickable(true);
        auto* vl = new QVBoxLayout(card);
        vl->setContentsMargins(12, 12, 12, 12);
        vl->setSpacing(8);

        auto* cover = new RoundedCoverWidget(m_theme, 136, false, card);
        cover->setFallbackTitle(QString::fromStdString(album.name));
        if (m_artworkCache && album.picUrl && !album.picUrl->empty()) {
            QPointer<RoundedCoverWidget> safeCover(cover);
            m_artworkCache->loadImage(QString::fromStdString(*album.picUrl), 272, [safeCover](const QPixmap& pm) {
                if (safeCover && !pm.isNull()) safeCover->setPixmap(pm);
            });
        }
        auto* nameLabel = new ElidedLabel(QString::fromStdString(album.name), card);
        nameLabel->setToolTip(QString::fromStdString(album.name));
        nameLabel->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;").arg(palette.onSurface.name()));
        const QString artistText = album.artist ? album.artist->nameQ() : sourceShortLabel(album.source);
        const QString subText = artistText + QStringLiteral(" · ") + sourceShortLabel(album.source);
        auto* subLabel = new ElidedLabel(subText, card);
        subLabel->setToolTip(subText);
        subLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));

        vl->addWidget(cover, 0, Qt::AlignHCenter);
        vl->addWidget(nameLabel);
        vl->addWidget(subLabel);

        connect(card, &ArrisSurface::clicked, this, [this, album] {
            emit albumOpened(album);
        });
        grid->addWidget(card, static_cast<int>(i) / cols, static_cast<int>(i) % cols);
    }
    for (int c = 0; c < cols; ++c) {
        grid->setColumnStretch(c, 1);
    }
    outer->addLayout(grid);
}

void LibraryPage::rebuildOfflineTab() {
    clearLayout(m_offlineListLayout);

    int64_t usedBytes = 0;
    int64_t limitBytes = int64_t{AppSettings::kMinOfflineCacheMb} * 1024 * 1024;
    std::vector<CachedAudioEntry> entries;

    if (m_offlineCache) {
        usedBytes = m_offlineCache->totalBytes();
        limitBytes = std::max<int64_t>(1, m_offlineCache->limitBytes());
        entries = m_offlineCache->cachedTracks();
    } else if (m_settingsStore) {
        limitBytes = int64_t{m_settingsStore->settings().offlineCacheLimitMb} * 1024 * 1024;
    }

    const int permille = static_cast<int>(std::clamp<int64_t>((usedBytes * 1000) / limitBytes, 0, 1000));
    if (m_offlineProgress) m_offlineProgress->setValue(permille);
    if (m_offlineUsageLabel) {
        m_offlineUsageLabel->setText(
            QStringLiteral("离线缓存：%1 / %2").arg(formatBytes(usedBytes), formatBytes(limitBytes)));
    }
    if (m_offlineLimitLabel) {
        m_offlineLimitLabel->setText(
            QStringLiteral("共 %1 首已缓存曲目 · 超过上限将按最近最少使用自动清理").arg(entries.size()));
    }
    if (m_offlineClearBtn) {
        m_offlineClearBtn->setEnabled(!entries.empty());
    }

    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};

    if (entries.empty()) {
        auto* empty = new ArrisSurface(m_theme, AppShapes::Large, false, m_offlineContent);
        auto* vl = new QVBoxLayout(empty);
        vl->setContentsMargins(28, 36, 28, 36);
        vl->setSpacing(10);
        auto* emptyArt = new ArrisRecordSleeveWidget(m_theme, 108, empty);
        auto* title = new QLabel(QStringLiteral("暂无离线缓存歌曲"), empty);
        title->setAlignment(Qt::AlignCenter);
        title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600; color: %1; background: transparent;").arg(palette.onSurface.name()));
        auto* desc = new QLabel(QStringLiteral("在线播放过的完整曲目会自动缓存在本地，方便离线重放。"), empty);
        desc->setAlignment(Qt::AlignCenter);
        desc->setWordWrap(true);
        desc->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));
        vl->addWidget(emptyArt, 0, Qt::AlignHCenter);
        vl->addWidget(title);
        vl->addWidget(desc);
        m_offlineListLayout->addWidget(empty);
        return;
    }

    for (const auto& entry : entries) {
        const bool isActive = m_activeKey.isValid() && (entry.song.trackKey() == m_activeKey);
        const QString localPath = m_offlineCache
            ? QDir(m_offlineCache->cacheDir()).filePath(entry.fileName)
            : entry.fileName;

        auto* card = new ArrisSurface(m_theme, AppShapes::Medium, isActive, m_offlineContent);
        card->setClickable(true);
        connect(card, &ArrisSurface::clicked, this, [this, song = entry.song, localPath] {
            emit offlineTrackPlayRequested(song, localPath);
        });

        auto* hl = new QHBoxLayout(card);
        hl->setContentsMargins(12, 10, 12, 10);
        hl->setSpacing(12);

        auto* cover = new RoundedCoverWidget(m_theme, 52, false, card);
        cover->setFallbackTitle(entry.song.nameQ());
        if (m_artworkCache && !entry.song.coverUrl().isEmpty()) {
            QPointer<RoundedCoverWidget> safeCover(cover);
            m_artworkCache->loadImage(entry.song.coverUrl(), 104, [safeCover](const QPixmap& pm) {
                if (safeCover && !pm.isNull()) safeCover->setPixmap(pm);
            });
        }

        auto* info = new QVBoxLayout();
        info->setSpacing(3);
        auto* title = new ElidedLabel(entry.song.nameQ(), card);
        title->setToolTip(entry.song.nameQ());
        title->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: %1; color: %2; background: transparent;")
            .arg(isActive ? 700 : 600)
            .arg((isActive ? palette.accentInk : palette.onSurface).name()));
        const QString qLabel = QualityLadder::displayLabel(entry.level.toStdString());
        QString subText = entry.song.artistDisplay();
        if (!qLabel.isEmpty()) subText += QStringLiteral(" · ") + qLabel;
        if (entry.isTrial) subText += QStringLiteral(" · 试听");
        subText += QStringLiteral(" · ") + formatBytes(entry.sizeBytes);
        if (isActive) subText += QStringLiteral(" · 正在播放 · 不可删除");
        auto* sub = new ElidedLabel(subText, card);
        sub->setToolTip(subText);
        sub->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));
        info->addWidget(title);
        info->addWidget(sub);

        hl->addWidget(cover);
        hl->addLayout(info, 1);

        if (isActive) {
            auto* bars = new PlayingBarsIndicator(m_theme, 18, card);
            hl->addWidget(bars, 0, Qt::AlignVCenter);
        } else {
            auto* delBtn = new ArrisIconButton(ArrisIcon::Trash, m_theme, 34, false, card);
            delBtn->setToolTip(QStringLiteral("删除离线缓存"));
            connect(delBtn, &QPushButton::clicked, this, [this, key = entry.song.trackKey()] {
                // Emit signal only — MainWindow owns removing from OfflineAudioCache once
                emit offlineTrackDeleteRequested(key);
            });
            hl->addWidget(delBtn, 0, Qt::AlignVCenter);
        }
        m_offlineListLayout->addWidget(card);
    }
}

void LibraryPage::onImportFolderClicked() {
    QPointer<LibraryPage> self(this);
    const QString dir = QFileDialog::getExistingDirectory(
        this,
        QStringLiteral("选择本地音乐文件夹"),
        QDir::homePath(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!self || dir.isEmpty()) return;
    emit importFolderRequested(dir);
}

void LibraryPage::onClearOfflineClicked() {
    QPointer<LibraryPage> self(this);
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("清空离线缓存"),
        QStringLiteral("确定要删除所有已缓存的离线音频文件吗？此操作无法撤销。"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (!self || ans != QMessageBox::Yes) return;

    // Emit signal only — MainWindow owns clearing OfflineAudioCache once
    emit offlineClearRequested();
}

} // namespace arris
