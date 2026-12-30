#include "ui/pages/HomePage.hpp"

#include "providers/ArtworkCache.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisIcons.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QContextMenuEvent>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace arris {

namespace {

constexpr int kMaxInnerWidth = 1080;
constexpr int kHeroWideThreshold = 680;
constexpr int kHeroMinHeight = 156;
constexpr int kDailyVinylSize = 98;
constexpr int kPlaylistCoverSize = 124;
constexpr int kChartCoverSize = 46;

QString transparentScrollStyle(ThemeManager* theme) {
    const auto& pal = theme->palette();
    const QString handle = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.30).name(QColor::HexArgb);
    return QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollArea > QWidget > QWidget { background: transparent; }"
        "QScrollBar:vertical { width: 8px; background: transparent; margin: 2px; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 28px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
        "QScrollBar:horizontal { height: 6px; background: transparent; margin: 2px; }"
        "QScrollBar::handle:horizontal { background: %1; border-radius: 3px; min-width: 28px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }")
        .arg(handle);
}

class VectorArrisButton final : public ArrisButton {
public:
    VectorArrisButton(const QString& text,
                      ArrisIcon icon,
                      ThemeManager* theme,
                      Style style = Style::Primary,
                      QWidget* parent = nullptr)
        : ArrisButton(text, theme, style, parent)
        , m_btnTheme(theme)
        , m_btnStyle(style)
        , m_icon(icon) {
        setFocusPolicy(Qt::NoFocus);
        setMinimumHeight(36);
    }

    QSize sizeHint() const override {
        const QFontMetrics fm(font());
        const int iconSpace = (m_icon != ArrisIcon::None) ? (14 + 6) : 0;
        const int h = std::max(36, fm.height() + 16);
        return {fm.horizontalAdvance(text()) + iconSpace + 34, h};
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_btnTheme->palette();

        QColor bg, fg, border;
        switch (m_btnStyle) {
            case Style::Primary:
                bg = pal.primary;
                fg = pal.onPrimary;
                border = Qt::transparent;
                break;
            case Style::Secondary:
                bg = pal.surfaceVariant;
                fg = pal.onSurface;
                border = pal.outlineVariant;
                break;
            case Style::Ghost:
                bg = Qt::transparent;
                fg = pal.accentInk;
                border = pal.outlineVariant;
                break;
            case Style::HeroCream:
                bg = QColor(0xE2, 0xF2, 0xC8);
                fg = pal.pine;
                border = Qt::transparent;
                break;
        }

        if (!isEnabled()) {
            bg = ThemeManager::withAlpha(pal.surfaceVariant, 0.85);
            fg = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.55);
            border = ThemeManager::withAlpha(pal.outlineVariant, 0.5);
        } else if (isDown()) {
            bg = ThemeManager::lerpColor(bg, fg, 0.14);
        } else if (underMouse()) {
            bg = (m_btnStyle == Style::Ghost)
                     ? ThemeManager::withAlpha(pal.accentInk, 0.10)
                     : ThemeManager::lerpColor(bg, fg, 0.08);
        }

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const double rad = r.height() * 0.5;
        p.setBrush(bg);
        p.setPen(border.alpha() > 0 ? QPen(border, 1.0) : Qt::NoPen);
        p.drawRoundedRect(r, rad, rad);

        QFont f = font();
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(fg);

        const QFontMetrics fm(f);
        const int textW = fm.horizontalAdvance(text());
        const double iconSize = 13.0;
        const double gap = (m_icon != ArrisIcon::None && !text().isEmpty()) ? 6.0 : 0.0;
        const double totalW = (m_icon != ArrisIcon::None ? iconSize : 0.0) + gap + textW;
        double x = r.center().x() - totalW * 0.5;

        if (m_icon != ArrisIcon::None) {
            const QRectF iconRect(x, r.center().y() - iconSize * 0.5, iconSize, iconSize);
            ArrisIcons::draw(p, m_icon, iconRect, fg, 1.85);
            x += iconSize + gap;
        }
        p.drawText(QRectF(x, r.top(), textW + 2.0, r.height()),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   text());
    }

private:
    ThemeManager* m_btnTheme = nullptr;
    Style m_btnStyle = Style::Primary;
    ArrisIcon m_icon = ArrisIcon::None;
};

class ChartHairlineDivider final : public QWidget {
public:
    explicit ChartHairlineDivider(ThemeManager* theme, QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme) {
        setFixedHeight(1);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor line = ThemeManager::withAlpha(m_theme->palette().onBackground, 0.08);
        p.setPen(QPen(line, 0.7));
        p.drawLine(QPointF(10.0, 0.5), QPointF(width() - 10.0, 0.5));
    }

private:
    ThemeManager* m_theme = nullptr;
};

class ChartRowWidget final : public QWidget {
public:
    ChartRowWidget(const Playlist& playlist,
                   ThemeManager* theme,
                   std::function<void()> onOpen,
                   std::function<void()> onPlay,
                   std::function<void(const QPoint&)> onMore = {},
                   QWidget* parent = nullptr)
        : QWidget(parent)
        , m_theme(theme)
        , m_onOpen(std::move(onOpen))
        , m_onMore(std::move(onMore)) {
        setFixedHeight(58);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto* lay = new QHBoxLayout(this);
        lay->setContentsMargins(8, 6, 8, 6);
        lay->setSpacing(12);

        m_cover = new RoundedCoverWidget(m_theme, kChartCoverSize, false, this);
        m_cover->setFallbackTitle(playlist.nameQ());
        lay->addWidget(m_cover);

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        auto* title = new QLabel(playlist.nameQ(), this);
        title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        title->setStyleSheet(QStringLiteral(
            "font-size: 14px; font-weight: 600; color: %1; background: transparent;")
            .arg(m_theme->palette().onSurface.name()));

        const QString subText = (playlist.trackCount > 0)
                                    ? QStringLiteral("%1 首").arg(playlist.trackCount)
                                    : QStringLiteral("热度榜");
        auto* sub = new QLabel(subText, this);
        sub->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        sub->setStyleSheet(QStringLiteral(
            "font-size: 12px; color: %1; background: transparent;")
            .arg(m_theme->palette().onSurfaceVariant.name()));

        textCol->addWidget(title);
        textCol->addWidget(sub);
        lay->addLayout(textCol, 1);

        auto* playBtn = new ArrisIconButton(ArrisIcon::Play, m_theme, 34, true, this);
        playBtn->setFocusPolicy(Qt::NoFocus);
        playBtn->setToolTip(QStringLiteral("播放榜单"));
        QObject::connect(playBtn, &QPushButton::clicked, this, [fn = std::move(onPlay)]() {
            if (fn) fn();
        });
        lay->addWidget(playBtn);
    }

    RoundedCoverWidget* cover() const noexcept { return m_cover; }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint()) && m_onOpen) {
            m_onOpen();
        }
    }
    void contextMenuEvent(QContextMenuEvent* e) override {
        if (m_onMore) {
            m_onMore(e->globalPos());
            e->accept();
        } else {
            QWidget::contextMenuEvent(e);
        }
    }
    void paintEvent(QPaintEvent*) override {
        if (!m_hovered) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(ThemeManager::withAlpha(m_theme->palette().onBackground, 0.05));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                          AppShapes::Small, AppShapes::Small);
    }

private:
    ThemeManager* m_theme = nullptr;
    RoundedCoverWidget* m_cover = nullptr;
    std::function<void()> m_onOpen;
    std::function<void(const QPoint&)> m_onMore;
    bool m_hovered = false;
};

} // namespace

HomePage::HomePage(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    buildUi();
    applyTheme();
    rebuildContent();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            applyTheme();
            rebuildContent();
        });
    }
}

void HomePage::setArtworkCache(ArtworkCache* cache) {
    m_artwork = cache;
    if (m_hasFeed) rebuildContent();
}

void HomePage::setHomeFeed(const HomeFeed& feed) {
    m_feed = feed;
    m_hasFeed = true;
    m_loading = false;
    if (!feed.degraded) {
        m_error.clear();
    } else {
        m_error = feed.errorMessage;
    }
    rebuildContent();
}

void HomePage::setLoading(bool loading) {
    m_loading = loading;
    rebuildContent();
}

void HomePage::setError(const QString& message) {
    m_error = message;
    m_loading = false;
    rebuildContent();
}

void HomePage::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateHeroDirection();
    if (m_hasFeed) {
        const int avail = availableInnerWidth();
        if (dailyColumnsForWidth(avail) != m_lastDailyCols) {
            rebuildDailyStrip();
        }
        if (playlistColumnsForWidth(avail) != m_lastPlaylistCols) {
            rebuildPlaylistsSection();
        }
    }
}

int HomePage::availableInnerWidth() const {
    const int vp = (m_scroll && m_scroll->viewport()) ? m_scroll->viewport()->width() : 0;
    const int base = (isVisible() && vp > 100) ? vp : width();
    return std::min(kMaxInnerWidth, std::max(320, base - 56));
}

int HomePage::dailyColumnsForWidth(int width) const {
    if (width < 500) return 1;
    return std::clamp(width / 250, 2, 4);
}

int HomePage::playlistColumnsForWidth(int width) const {
    return std::clamp((width + 12) / 148, 2, 6);
}

void HomePage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    root->addWidget(m_scroll);

    auto* wrapper = new QWidget(m_scroll);
    wrapper->setAttribute(Qt::WA_TranslucentBackground, true);
    auto* wrapperLay = new QHBoxLayout(wrapper);
    wrapperLay->setContentsMargins(28, 16, 28, 32);
    wrapperLay->setSpacing(0);

    m_inner = new QWidget(wrapper);
    m_inner->setMaximumWidth(kMaxInnerWidth);
    m_inner->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_innerLayout = new QVBoxLayout(m_inner);
    m_innerLayout->setContentsMargins(0, 0, 0, 0);
    m_innerLayout->setSpacing(16);

    wrapperLay->addStretch(1);
    wrapperLay->addWidget(m_inner, 100);
    wrapperLay->addStretch(1);
    m_scroll->setWidget(wrapper);

    // Clean masthead (no subtitle clutter)
    m_masthead = new ArrisMasthead(QStringLiteral("发现音乐"), m_theme, true, m_inner);
    m_innerLayout->addWidget(m_masthead);

    // Degraded / loading inline banner
    m_bannerCard = new ArrisSurface(m_theme, AppShapes::Medium, false, m_inner);
    auto* bannerLay = new QHBoxLayout(m_bannerCard);
    bannerLay->setContentsMargins(16, 10, 14, 10);
    bannerLay->setSpacing(12);
    m_bannerLabel = new QLabel(m_bannerCard);
    m_bannerLabel->setWordWrap(true);
    bannerLay->addWidget(m_bannerLabel, 1);
    m_bannerRetryBtn = new ArrisButton(QStringLiteral("重试"), m_theme, ArrisButton::Style::Secondary, m_bannerCard);
    m_bannerRetryBtn->setFocusPolicy(Qt::NoFocus);
    connect(m_bannerRetryBtn, &QPushButton::clicked, this, &HomePage::refreshRequested);
    bannerLay->addWidget(m_bannerRetryBtn);
    m_bannerCard->hide();
    m_innerLayout->addWidget(m_bannerCard);

    // Offline / degraded empty state card
    m_emptyCard = new ArrisSurface(m_theme, AppShapes::ExtraLarge, false, m_inner);
    auto* emptyLay = new QVBoxLayout(m_emptyCard);
    emptyLay->setContentsMargins(40, 48, 40, 48);
    emptyLay->setSpacing(14);

    m_emptyVinyl = new ArrisRecordSleeveWidget(m_theme, 128, m_emptyCard);
    emptyLay->addWidget(m_emptyVinyl, 0, Qt::AlignHCenter);

    m_emptyTitle = new QLabel(QStringLiteral("暂时无法连接音乐服务"), m_emptyCard);
    m_emptyTitle->setAlignment(Qt::AlignCenter);
    m_emptyTitle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    emptyLay->addWidget(m_emptyTitle);

    m_emptySubtitle = new QLabel(QStringLiteral("请检查网络连接或稍后重试，本地音乐与已缓存曲目仍可正常播放。"), m_emptyCard);
    m_emptySubtitle->setAlignment(Qt::AlignCenter);
    m_emptySubtitle->setWordWrap(true);
    m_emptySubtitle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    emptyLay->addWidget(m_emptySubtitle);

    m_emptyRetryBtn = new ArrisButton(QStringLiteral("重新加载"), m_theme, ArrisButton::Style::Primary, m_emptyCard);
    m_emptyRetryBtn->setFocusPolicy(Qt::NoFocus);
    connect(m_emptyRetryBtn, &QPushButton::clicked, this, &HomePage::refreshRequested);
    emptyLay->addWidget(m_emptyRetryBtn, 0, Qt::AlignHCenter);
    m_emptyCard->hide();
    m_innerLayout->addWidget(m_emptyCard);

    // Main sections host
    m_sectionsHost = new QWidget(m_inner);
    m_sectionsLayout = new QVBoxLayout(m_sectionsHost);
    m_sectionsLayout->setContentsMargins(0, 0, 0, 0);
    m_sectionsLayout->setSpacing(20);
    m_innerLayout->addWidget(m_sectionsHost);

    // Hero row: Daily Mix (2) + FM Radio Strip (1)
    auto* heroHost = new QWidget(m_sectionsHost);
    m_heroLayout = new QBoxLayout(QBoxLayout::LeftToRight, heroHost);
    m_heroLayout->setContentsMargins(0, 0, 0, 0);
    m_heroLayout->setSpacing(14);

    // Daily Mix hero card
    m_dailyHero = new CoverLightCard(m_theme, AppShapes::ExtraLarge, heroHost);
    m_dailyHero->setClickable(true);
    m_dailyHero->setMinimumHeight(kHeroMinHeight);
    connect(m_dailyHero, &CoverLightCard::clicked, this, &HomePage::openDailyRequested);

    auto* dailyLay = new QHBoxLayout(m_dailyHero);
    dailyLay->setContentsMargins(24, 18, 24, 18);
    dailyLay->setSpacing(16);

    auto* dailyText = new QVBoxLayout();
    dailyText->setContentsMargins(0, 0, 0, 0);
    dailyText->setSpacing(4);

    m_dailyEyebrow = new QLabel(QStringLiteral("今日精选"), m_dailyHero);
    m_dailyTitle = new QLabel(QStringLiteral("每日推荐"), m_dailyHero);
    m_dailyMeta = new QLabel(QStringLiteral("根据你的听歌口味生成"), m_dailyHero);
    m_dailyMeta->setWordWrap(true);

    auto* btnRow = new QHBoxLayout();
    btnRow->setContentsMargins(0, 4, 0, 0);
    btnRow->setSpacing(10);
    m_dailyPlayBtn = new VectorArrisButton(QStringLiteral("播放全部"),
                                           ArrisIcon::Play,
                                           m_theme,
                                           ArrisButton::Style::HeroCream,
                                           m_dailyHero);
    connect(m_dailyPlayBtn, &QPushButton::clicked, this, [this]() {
        if (!m_feed.dailySongs.empty()) {
            emit playListRequested(m_feed.dailySongs, 0);
        } else {
            emit openDailyRequested();
        }
    });
    btnRow->addWidget(m_dailyPlayBtn);
    btnRow->addStretch(1);

    dailyText->addWidget(m_dailyEyebrow);
    dailyText->addWidget(m_dailyTitle);
    dailyText->addWidget(m_dailyMeta);
    dailyText->addStretch(1);
    dailyText->addLayout(btnRow);
    dailyLay->addLayout(dailyText, 1);

    m_dailyVinyl = new RoundedCoverWidget(m_theme, kDailyVinylSize, false, m_dailyHero);
    m_dailyVinyl->setProtrudingVinyl(true);
    m_dailyVinyl->setFallbackTitle(QStringLiteral("每日推荐"));
    dailyLay->addWidget(m_dailyVinyl, 0, Qt::AlignVCenter);

    // FM Radio Strip
    m_fmStrip = new ArrisSurface(m_theme, AppShapes::ExtraLarge, true, heroHost);
    m_fmStrip->setClickable(true);
    m_fmStrip->setMinimumHeight(kHeroMinHeight);
    connect(m_fmStrip, &ArrisSurface::clicked, this, &HomePage::startFmRequested);

    auto* fmLay = new QVBoxLayout(m_fmStrip);
    fmLay->setContentsMargins(20, 18, 20, 18);
    fmLay->setSpacing(10);

    auto* fmTop = new QHBoxLayout();
    fmTop->setContentsMargins(0, 0, 0, 0);
    fmTop->setSpacing(12);

    auto* fmBadge = new ArrisFmWaveBadge(m_theme, 44, m_fmStrip);
    fmTop->addWidget(fmBadge, 0, Qt::AlignTop);

    auto* fmTextCol = new QVBoxLayout();
    fmTextCol->setContentsMargins(0, 0, 0, 0);
    fmTextCol->setSpacing(3);
    m_fmTitle = new QLabel(QStringLiteral("私人 FM"), m_fmStrip);
    m_fmSubtitle = new QLabel(QStringLiteral("随心漫游，持续发现合拍的旋律"), m_fmStrip);
    m_fmSubtitle->setWordWrap(true);
    fmTextCol->addWidget(m_fmTitle);
    fmTextCol->addWidget(m_fmSubtitle);
    fmTop->addLayout(fmTextCol, 1);

    auto* fmBottom = new QHBoxLayout();
    fmBottom->setContentsMargins(0, 0, 0, 0);
    fmBottom->addStretch(1);
    m_fmPlayBtn = new ArrisIconButton(ArrisIcon::Play, m_theme, 40, true, m_fmStrip);
    m_fmPlayBtn->setFocusPolicy(Qt::NoFocus);
    m_fmPlayBtn->setToolTip(QStringLiteral("开启私人 FM"));
    connect(m_fmPlayBtn, &QPushButton::clicked, this, &HomePage::startFmRequested);
    fmBottom->addWidget(m_fmPlayBtn);

    fmLay->addLayout(fmTop);
    fmLay->addStretch(1);
    fmLay->addLayout(fmBottom);

    m_heroLayout->addWidget(m_dailyHero, 2);
    m_heroLayout->addWidget(m_fmStrip, 1);
    m_sectionsLayout->addWidget(heroHost);

    // Daily Tracks fixed responsive grid (no nested horizontal scroller)
    m_dailyStripSection = new QWidget(m_sectionsHost);
    auto* dailyStripSecLay = new QVBoxLayout(m_dailyStripSection);
    dailyStripSecLay->setContentsMargins(0, 0, 0, 0);
    dailyStripSecLay->setSpacing(8);
    dailyStripSecLay->addWidget(makeSectionHeader(
        QStringLiteral("今日必听"),
        QStringLiteral("查看全部"),
        [this]() { emit openDailyRequested(); }));
    auto* dailyHost = new QWidget(m_dailyStripSection);
    m_dailyGridLayout = new QGridLayout(dailyHost);
    m_dailyGridLayout->setContentsMargins(0, 0, 0, 0);
    m_dailyGridLayout->setHorizontalSpacing(10);
    m_dailyGridLayout->setVerticalSpacing(10);
    dailyStripSecLay->addWidget(dailyHost);
    m_sectionsLayout->addWidget(m_dailyStripSection);

    // Charts section (榜单) — full-width balanced 2-column paired cards
    m_chartsSection = new QWidget(m_sectionsHost);
    auto* chartsSecLay = new QVBoxLayout(m_chartsSection);
    chartsSecLay->setContentsMargins(0, 0, 0, 0);
    chartsSecLay->setSpacing(8);
    chartsSecLay->addWidget(makeSectionHeader(QStringLiteral("榜单")));
    auto* chartsHost = new QWidget(m_chartsSection);
    m_chartsLayout = new QGridLayout(chartsHost);
    m_chartsLayout->setContentsMargins(0, 0, 0, 0);
    m_chartsLayout->setHorizontalSpacing(14);
    m_chartsLayout->setVerticalSpacing(14);
    m_chartsLayout->setColumnStretch(0, 1);
    m_chartsLayout->setColumnStretch(1, 1);
    chartsSecLay->addWidget(chartsHost);
    m_sectionsLayout->addWidget(m_chartsSection);

    // Recommended playlists section (推荐歌单) — fixed responsive grid with expand/collapse
    m_playlistsSection = new QWidget(m_sectionsHost);
    auto* plSecLay = new QVBoxLayout(m_playlistsSection);
    plSecLay->setContentsMargins(0, 0, 0, 0);
    plSecLay->setSpacing(8);
    auto* plHeaderRow = new QWidget(m_playlistsSection);
    auto* plHeaderLay = new QHBoxLayout(plHeaderRow);
    plHeaderLay->setContentsMargins(2, 0, 2, 0);
    plHeaderLay->setSpacing(10);
    auto* plTitleLbl = new QLabel(QStringLiteral("推荐歌单"), plHeaderRow);
    auto stylePlTitle = [plTitleLbl, this]() {
        plTitleLbl->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: 700; color: %1; background: transparent;")
                                      .arg(m_theme->palette().onBackground.name()));
    };
    stylePlTitle();
    connect(m_theme, &ThemeManager::themeChanged, plTitleLbl, stylePlTitle);
    plHeaderLay->addWidget(plTitleLbl);
    plHeaderLay->addStretch(1);
    m_playlistsToggleBtn = new ArrisButton(QStringLiteral("展开全部"), m_theme, ArrisButton::Style::Ghost, plHeaderRow);
    m_playlistsToggleBtn->setFocusPolicy(Qt::NoFocus);
    m_playlistsToggleBtn->setMinimumHeight(30);
    m_playlistsToggleBtn->setFixedHeight(30);
    m_playlistsToggleBtn->hide();
    connect(m_playlistsToggleBtn, &QPushButton::clicked, this, [this]() {
        m_playlistsExpanded = !m_playlistsExpanded;
        rebuildPlaylistsSection();
    });
    plHeaderLay->addWidget(m_playlistsToggleBtn);
    plSecLay->addWidget(plHeaderRow);

    auto* plHost = new QWidget(m_playlistsSection);
    m_playlistsGridLayout = new QGridLayout(plHost);
    m_playlistsGridLayout->setContentsMargins(0, 0, 0, 0);
    m_playlistsGridLayout->setHorizontalSpacing(12);
    m_playlistsGridLayout->setVerticalSpacing(12);
    plSecLay->addWidget(plHost);
    m_sectionsLayout->addWidget(m_playlistsSection);

    // New songs section (新歌速递)
    m_newSongsSection = new QWidget(m_sectionsHost);
    auto* newSecLay = new QVBoxLayout(m_newSongsSection);
    newSecLay->setContentsMargins(0, 0, 0, 0);
    newSecLay->setSpacing(8);
    newSecLay->addWidget(makeSectionHeader(
        QStringLiteral("新歌速递"),
        QStringLiteral("播放全部"),
        [this]() {
            if (!m_feed.newSongs.empty()) emit playListRequested(m_feed.newSongs, 0);
        }));
    auto* newCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_newSongsSection);
    m_newSongsLayout = new QVBoxLayout(newCard);
    m_newSongsLayout->setContentsMargins(8, 8, 8, 8);
    m_newSongsLayout->setSpacing(2);
    newSecLay->addWidget(newCard);
    m_sectionsLayout->addWidget(m_newSongsSection);

    m_innerLayout->addStretch(1);
}

QWidget* HomePage::makeSectionHeader(const QString& title,
                                     const QString& actionText,
                                     const std::function<void()>& onAction) {
    auto* row = new QWidget(m_sectionsHost);
    auto* lay = new QHBoxLayout(row);
    lay->setContentsMargins(2, 0, 2, 0);
    lay->setSpacing(10);

    auto* lbl = new QLabel(title, row);
    auto styleLbl = [lbl, this]() {
        lbl->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: 700; color: %1; background: transparent;")
                               .arg(m_theme->palette().onBackground.name()));
    };
    styleLbl();
    connect(m_theme, &ThemeManager::themeChanged, lbl, styleLbl);
    lay->addWidget(lbl);
    lay->addStretch(1);

    if (!actionText.isEmpty() && onAction) {
        auto* btn = new ArrisButton(actionText, m_theme, ArrisButton::Style::Ghost, row);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setMinimumHeight(30);
        btn->setFixedHeight(30);
        connect(btn, &QPushButton::clicked, this, onAction);
        lay->addWidget(btn);
    }
    return row;
}

void HomePage::applyTheme() {
    const auto& pal = m_theme->palette();
    m_scroll->setStyleSheet(transparentScrollStyle(m_theme));

    m_dailyEyebrow->setStyleSheet(QStringLiteral(
        "font-size: 12px; font-weight: 600; color: rgba(255,255,255,0.78); background: transparent;"));
    m_dailyTitle->setStyleSheet(QStringLiteral(
        "font-size: 26px; font-weight: 700; color: #FFFFFF; background: transparent;"));
    m_dailyMeta->setStyleSheet(QStringLiteral(
        "font-size: 13px; color: rgba(255,255,255,0.78); background: transparent;"));

    m_fmTitle->setStyleSheet(QStringLiteral(
        "font-size: 20px; font-weight: 700; color: %1; background: transparent;")
        .arg(pal.onSurface.name()));
    m_fmSubtitle->setStyleSheet(QStringLiteral(
        "font-size: 12px; color: %1; background: transparent;")
        .arg(pal.onSurfaceVariant.name()));

    m_bannerLabel->setStyleSheet(QStringLiteral(
        "font-size: 13px; color: %1; background: transparent;")
        .arg(pal.onSurfaceVariant.name()));
    m_emptyTitle->setStyleSheet(QStringLiteral(
        "font-size: 20px; font-weight: 700; color: %1; background: transparent;")
        .arg(pal.onSurface.name()));
    m_emptySubtitle->setStyleSheet(QStringLiteral(
        "font-size: 13px; color: %1; background: transparent;")
        .arg(pal.onSurfaceVariant.name()));

    const auto scrollers = findChildren<QScrollArea*>();
    const QString css = transparentScrollStyle(m_theme);
    for (auto* s : scrollers) {
        s->setStyleSheet(css);
    }
}

void HomePage::updateHeroDirection() {
    if (!m_heroLayout) return;
    const bool wide = width() >= kHeroWideThreshold;
    m_heroLayout->setDirection(wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
}

void HomePage::rebuildContent() {
    const bool hasAnyData = !m_feed.dailySongs.empty()
                            || !m_feed.recommendedPlaylists.empty()
                            || !m_feed.toplists.empty()
                            || !m_feed.newSongs.empty()
                            || !m_feed.fmSongs.empty();

    if (m_loading && hasAnyData) {
        m_bannerLabel->setText(QStringLiteral("正在刷新首页推荐…"));
        m_bannerRetryBtn->hide();
        m_bannerCard->show();
    } else if (hasAnyData && (m_feed.degraded || !m_error.isEmpty())) {
        const QString msg = !m_error.isEmpty() ? m_error : m_feed.errorMessage;
        m_bannerLabel->setText(msg.isEmpty()
                                   ? QStringLiteral("部分内容加载失败，当前显示可用推荐。")
                                   : QStringLiteral("部分内容加载失败：%1").arg(msg));
        m_bannerRetryBtn->show();
        m_bannerCard->show();
    } else {
        m_bannerCard->hide();
    }

    if (!hasAnyData) {
        m_sectionsHost->hide();
        m_emptyCard->show();
        if (m_loading) {
            m_emptyTitle->setText(QStringLiteral("正在为你挑选今日旋律…"));
            m_emptySubtitle->setText(QStringLiteral("请稍候，正在同步每日推荐、榜单与新歌速递。"));
            m_emptyRetryBtn->hide();
        } else {
            m_emptyTitle->setText(QStringLiteral("暂时无法加载首页推荐"));
            const QString msg = !m_error.isEmpty() ? m_error : m_feed.errorMessage;
            m_emptySubtitle->setText(msg.isEmpty()
                                         ? QStringLiteral("请检查网络连接或稍后重试，本地音乐仍可正常播放。")
                                         : msg);
            m_emptyRetryBtn->show();
        }
        return;
    }

    m_emptyCard->hide();
    m_sectionsHost->show();
    rebuildHeroSection();
    rebuildDailyStrip();
    rebuildChartsSection();
    rebuildPlaylistsSection();
    rebuildNewSongsSection();
}

void HomePage::rebuildHeroSection() {
    if (!m_feed.dailySongs.empty()) {
        const auto& first = m_feed.dailySongs.front();
        m_dailyMeta->setText(QStringLiteral("共 %1 首精选 · 首曲《%2》")
                                 .arg(m_feed.dailySongs.size())
                                 .arg(first.nameQ()));
        m_dailyVinyl->setFallbackTitle(first.nameQ());
        loadCover(m_dailyVinyl, first.coverUrl(), kDailyVinylSize);
    } else {
        m_dailyMeta->setText(QStringLiteral("根据你的听歌口味每日更新"));
        m_dailyVinyl->clearImage();
        m_dailyVinyl->setFallbackTitle(QStringLiteral("每日推荐"));
    }

    if (!m_feed.fmSongs.empty()) {
        const auto& fm = m_feed.fmSongs.front();
        const QString artist = fm.artistDisplay();
        m_fmSubtitle->setText(artist.isEmpty()
                                  ? QStringLiteral("即将播放：%1").arg(fm.nameQ())
                                  : QStringLiteral("即将播放：%1 — %2").arg(fm.nameQ(), artist));
    } else {
        m_fmSubtitle->setText(QStringLiteral("随心漫游，持续发现合拍的旋律"));
    }
}

void HomePage::rebuildDailyStrip() {
    clearLayout(m_dailyGridLayout);
    if (m_feed.dailySongs.empty()) {
        m_dailyStripSection->hide();
        m_lastDailyCols = 0;
        return;
    }
    m_dailyStripSection->show();

    const int cols = dailyColumnsForWidth(availableInnerWidth());
    m_lastDailyCols = cols;
    const int count = static_cast<int>(std::min<size_t>(m_feed.dailySongs.size(), static_cast<size_t>(cols * 2)));
    for (int i = 0; i < count; ++i) {
        const auto& song = m_feed.dailySongs[static_cast<size_t>(i)];
        auto* miniCard = new ArrisSurface(m_theme, AppShapes::Medium, false);
        miniCard->setFixedHeight(62);
        miniCard->setMinimumWidth(0);
        miniCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        miniCard->setCursor(Qt::PointingHandCursor);

        auto* cardLay = new QVBoxLayout(miniCard);
        cardLay->setContentsMargins(1, 1, 1, 1);
        cardLay->setSpacing(0);

        auto* row = new SongRowWidget(song, m_theme, SongRowWidget::Style::Compact, false, miniCard);
        connect(row, &SongRowWidget::clicked, this, [this, i](const SongItem&) {
            emit playListRequested(m_feed.dailySongs, i);
        });
        connect(row, &SongRowWidget::moreClicked, this, &HomePage::songMoreRequested);
        cardLay->addWidget(row);
        m_dailyGridLayout->addWidget(miniCard, i / cols, i % cols);

        if (auto* cover = row->findChild<RoundedCoverWidget*>()) {
            loadCover(cover, song.coverUrl(), 42);
        }
    }
    for (int c = 0; c < 4; ++c) {
        m_dailyGridLayout->setColumnStretch(c, c < cols ? 1 : 0);
    }
}

void HomePage::rebuildChartsSection() {
    clearLayout(m_chartsLayout);
    if (m_feed.toplists.empty()) {
        m_chartsSection->hide();
        return;
    }
    m_chartsSection->show();

    // Keep home overview focused: up to 4 charts as 2 full-width paired cards (1:1 stretch)
    const size_t total = std::min<size_t>(m_feed.toplists.size(), 4);
    const size_t pairCount = (total + 1) / 2;

    for (size_t pair = 0; pair < pairCount; ++pair) {
        const size_t start = pair * 2;
        auto* card = new ArrisSurface(m_theme, AppShapes::Large, false);
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto* cardLay = new QVBoxLayout(card);
        cardLay->setContentsMargins(8, 6, 8, 6);
        cardLay->setSpacing(0);

        for (size_t j = 0; j < 2 && (start + j) < total; ++j) {
            if (j > 0) {
                cardLay->addWidget(new ChartHairlineDivider(m_theme, card));
            }
            const Playlist pl = m_feed.toplists[start + j];
            auto* row = new ChartRowWidget(
                pl,
                m_theme,
                [this, pl]() { emit openPlaylistRequested(pl); },
                [this, pl]() { emit playPlaylistRequested(pl); },
                [this, pl](const QPoint& pos) { emit playlistMoreRequested(pl, pos); },
                card);
            cardLay->addWidget(row);
            loadCover(row->cover(), pl.coverUrlQ(), kChartCoverSize);
        }
        if (start + 1 >= total && pairCount > 1) {
            cardLay->addStretch(1);
        }

        const int colSpan = (pairCount == 1) ? 2 : 1;
        m_chartsLayout->addWidget(card, 0, static_cast<int>(pair), 1, colSpan);
    }
}

void HomePage::rebuildPlaylistsSection() {
    clearLayout(m_playlistsGridLayout);
    if (m_feed.recommendedPlaylists.empty()) {
        m_playlistsSection->hide();
        m_lastPlaylistCols = 0;
        if (m_playlistsToggleBtn) m_playlistsToggleBtn->hide();
        return;
    }
    m_playlistsSection->show();

    const int cols = playlistColumnsForWidth(availableInnerWidth());
    m_lastPlaylistCols = cols;
    const size_t defaultLimit = static_cast<size_t>(cols * 2);
    const bool hasMore = m_feed.recommendedPlaylists.size() > defaultLimit;
    if (m_playlistsToggleBtn) {
        m_playlistsToggleBtn->setVisible(hasMore);
        m_playlistsToggleBtn->setText(m_playlistsExpanded ? QStringLiteral("收起") : QStringLiteral("展开全部"));
    }
    const size_t count = (m_playlistsExpanded || !hasMore) ? m_feed.recommendedPlaylists.size() : defaultLimit;

    for (size_t i = 0; i < count; ++i) {
        const auto& pl = m_feed.recommendedPlaylists[i];
        auto* card = new PlaylistCardWidget(pl, m_theme, PlaylistCardWidget::Mode::Card, kPlaylistCoverSize);
        if (pl.trackCount <= 0) {
            card->setSubtitle(sourceFriendlyName(pl.key.source));
        }
        connect(card, &PlaylistCardWidget::opened, this, &HomePage::openPlaylistRequested);
        connect(card, &PlaylistCardWidget::playClicked, this, &HomePage::playPlaylistRequested);
        connect(card, &PlaylistCardWidget::contextMenuRequested, this, &HomePage::playlistMoreRequested);
        m_playlistsGridLayout->addWidget(card, static_cast<int>(i) / cols, static_cast<int>(i) % cols, Qt::AlignTop | Qt::AlignLeft);
        loadPlaylistCover(card, pl.coverUrlQ(), kPlaylistCoverSize);
    }
    for (int c = 0; c < 6; ++c) {
        m_playlistsGridLayout->setColumnStretch(c, c < cols ? 1 : 0);
    }
}

void HomePage::rebuildNewSongsSection() {
    clearLayout(m_newSongsLayout);
    if (m_feed.newSongs.empty()) {
        m_newSongsSection->hide();
        return;
    }
    m_newSongsSection->show();

    const int count = static_cast<int>(std::min<size_t>(m_feed.newSongs.size(), 20));
    for (int i = 0; i < count; ++i) {
        const auto& song = m_feed.newSongs[static_cast<size_t>(i)];
        auto* row = new SongRowWidget(song, m_theme, SongRowWidget::Style::List, false);
        row->setIndexBadge(i + 1);
        connect(row, &SongRowWidget::clicked, this, [this, i](const SongItem&) {
            emit playListRequested(m_feed.newSongs, i);
        });
        connect(row, &SongRowWidget::playNextClicked, this, &HomePage::insertNextRequested);
        connect(row, &SongRowWidget::moreClicked, this, &HomePage::songMoreRequested);
        m_newSongsLayout->addWidget(row);
        if (auto* cover = row->findChild<RoundedCoverWidget*>()) {
            loadCover(cover, song.coverUrl(), 48);
        }
    }
}

void HomePage::loadCover(RoundedCoverWidget* target, const QString& url, int sizePx) {
    if (!m_artwork || !target || url.isEmpty()) return;
    QPointer<RoundedCoverWidget> guard(target);
    m_artwork->loadImage(url, sizePx, [guard](const QPixmap& pix) {
        if (guard && !pix.isNull()) {
            guard->setPixmap(pix);
        }
    });
}

void HomePage::loadPlaylistCover(PlaylistCardWidget* target, const QString& url, int sizePx) {
    if (!m_artwork || !target || url.isEmpty()) return;
    QPointer<PlaylistCardWidget> guard(target);
    m_artwork->loadImage(url, sizePx, [guard](const QPixmap& pix) {
        if (guard && !pix.isNull()) {
            guard->setCoverPixmap(pix);
        }
    });
}

void HomePage::clearLayout(QLayout* layout) {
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

} // namespace arris
