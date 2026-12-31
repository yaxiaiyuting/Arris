#include "ui/player/NowPlayingView.hpp"
#include "core/QualityLadder.hpp"
#include "ui/player/LyricsCanvasWidget.hpp"
#include "ui/player/QueuePanel.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QAbstractButton>
#include <QAction>
#include <QBoxLayout>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMenu>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QPushButton>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace arris {

namespace {

constexpr int kNarrowBreakpointPx = 760;
constexpr int kBackdropSampleSize = 56;

void boxBlurPassH(const uint8_t* src, uint8_t* dst, int w, int h, int radius) {
    const int win = radius * 2 + 1;
    for (int y = 0; y < h; ++y) {
        const uint8_t* srow = src + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
        uint8_t* drow = dst + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
        for (int x = 0; x < w; ++x) {
            int sumB = 0, sumG = 0, sumR = 0, sumA = 0;
            for (int k = -radius; k <= radius; ++k) {
                const int sx = std::clamp(x + k, 0, w - 1);
                const uint8_t* px = srow + sx * 4;
                sumB += px[0];
                sumG += px[1];
                sumR += px[2];
                sumA += px[3];
            }
            uint8_t* out = drow + x * 4;
            out[0] = static_cast<uint8_t>(sumB / win);
            out[1] = static_cast<uint8_t>(sumG / win);
            out[2] = static_cast<uint8_t>(sumR / win);
            out[3] = static_cast<uint8_t>(sumA / win);
        }
    }
}

void boxBlurPassV(const uint8_t* src, uint8_t* dst, int w, int h, int radius) {
    const int win = radius * 2 + 1;
    const size_t stride = static_cast<size_t>(w) * 4;
    for (int y = 0; y < h; ++y) {
        uint8_t* drow = dst + static_cast<size_t>(y) * stride;
        for (int x = 0; x < w; ++x) {
            int sumB = 0, sumG = 0, sumR = 0, sumA = 0;
            for (int k = -radius; k <= radius; ++k) {
                const int sy = std::clamp(y + k, 0, h - 1);
                const uint8_t* px = src + static_cast<size_t>(sy) * stride + x * 4;
                sumB += px[0];
                sumG += px[1];
                sumR += px[2];
                sumA += px[3];
            }
            uint8_t* out = drow + x * 4;
            out[0] = static_cast<uint8_t>(sumB / win);
            out[1] = static_cast<uint8_t>(sumG / win);
            out[2] = static_cast<uint8_t>(sumR / win);
            out[3] = static_cast<uint8_t>(sumA / win);
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// PlayDiscButton — 56px circular primary Play/Pause disc with loading dots
// ---------------------------------------------------------------------------
class NowPlayingView::PlayDiscButton : public QAbstractButton {
public:
    PlayDiscButton(ThemeManager* theme, int sizePx, QWidget* parent = nullptr)
        : QAbstractButton(parent), m_theme(theme), m_sizePx(sizePx) {
        setFixedSize(sizePx, sizePx);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

    void setPlaybackState(PlaybackState state) {
        if (m_state == state) return;
        m_state = state;
        update();
    }

    QSize sizeHint() const override { return {m_sizePx, m_sizePx}; }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }

    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_theme->palette();

        const QRectF bounds = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        QColor bg = pal.primary;
        QColor fg = pal.onPrimary;
        if (m_hovered) bg = ThemeManager::lerpColor(bg, fg, 0.10);
        if (isDown()) bg = ThemeManager::lerpColor(bg, fg, 0.18);
        if (!isEnabled()) {
            bg = ThemeManager::withAlpha(bg, 0.45);
            fg = ThemeManager::withAlpha(fg, 0.50);
        }

        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawEllipse(bounds);

        if (m_state == PlaybackState::Loading) {
            p.setBrush(fg);
            const QPointF c = bounds.center();
            const double dotR = std::max(2.2, m_sizePx * 0.044);
            const double step = m_sizePx * 0.135;
            for (int i = -1; i <= 1; ++i) {
                p.drawEllipse(QPointF(c.x() + i * step, c.y()), dotR, dotR);
            }
            return;
        }

        const ArrisIcon icon = (m_state == PlaybackState::Playing) ? ArrisIcon::Pause : ArrisIcon::Play;
        const double edge = m_sizePx * 0.44;
        const double offsetX = (icon == ArrisIcon::Play) ? 1.2 : 0.0;
        const QRectF iconRect(bounds.center().x() - edge * 0.5 + offsetX,
                              bounds.center().y() - edge * 0.5,
                              edge, edge);
        ArrisIcons::draw(p, icon, iconRect, fg, 2.0);
    }

private:
    ThemeManager* m_theme = nullptr;
    int m_sizePx = 56;
    PlaybackState m_state = PlaybackState::Stopped;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// Soft, feathered multi-stop radial ambient glow behind album cover
// ---------------------------------------------------------------------------
class NowPlayingView::CoverGlowFrame : public QWidget {
public:
    CoverGlowFrame(ThemeManager* theme, QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme) {
        setAttribute(Qt::WA_TranslucentBackground);
        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(18, 14, 18, 20);
        lay->setAlignment(Qt::AlignCenter);
    }

    void setGlowColor(const QColor& c) {
        if (m_glowColor == c) return;
        m_glowColor = c;
        update();
    }

    void setCoverWidget(RoundedCoverWidget* cover) {
        layout()->addWidget(cover);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_theme->palette();

        const QPointF center(width() * 0.5, height() * 0.5 + 4.0);
        const double outerRad = std::min(width(), height()) * 0.50;
        const QColor tint = m_glowColor.isValid() ? m_glowColor : pal.primary;

        // Multi-stop feathered ambient aura — completely smooth, zero hard edges
        QRadialGradient aura(center, outerRad);
        aura.setColorAt(0.00, ThemeManager::withAlpha(tint, pal.isDark ? 0.34 : 0.22));
        aura.setColorAt(0.38, ThemeManager::withAlpha(tint, pal.isDark ? 0.22 : 0.14));
        aura.setColorAt(0.66, ThemeManager::withAlpha(tint, pal.isDark ? 0.10 : 0.06));
        aura.setColorAt(0.86, ThemeManager::withAlpha(tint, pal.isDark ? 0.03 : 0.02));
        aura.setColorAt(1.00, Qt::transparent);

        p.setPen(Qt::NoPen);
        p.setBrush(aura);
        p.drawEllipse(center, outerRad, outerRad);

        // Soft feathered radial depth shadow slightly offset downward (no hard rect)
        const QPointF dropCenter(width() * 0.5, height() * 0.5 + 10.0);
        const double dropRad = outerRad * 0.94;
        QRadialGradient depth(dropCenter, dropRad);
        depth.setColorAt(0.00, ThemeManager::withAlpha(Qt::black, pal.isDark ? 0.28 : 0.14));
        depth.setColorAt(0.58, ThemeManager::withAlpha(Qt::black, pal.isDark ? 0.14 : 0.06));
        depth.setColorAt(0.84, ThemeManager::withAlpha(Qt::black, pal.isDark ? 0.04 : 0.015));
        depth.setColorAt(1.00, Qt::transparent);
        p.setBrush(depth);
        p.drawEllipse(dropCenter, dropRad, dropRad);
    }

private:
    ThemeManager* m_theme = nullptr;
    QColor m_glowColor;
};

// ---------------------------------------------------------------------------
// Single-line eliding label with exact CJK-safe font metrics height
// ---------------------------------------------------------------------------
class NowPlayingView::ElidedLabel : public QWidget {
public:
    ElidedLabel(int pixelSize,
                QFont::Weight weight,
                Qt::Alignment align = Qt::AlignLeft | Qt::AlignVCenter,
                QWidget* parent = nullptr)
        : QWidget(parent), m_align(align) {
        QFont f = font();
        f.setPixelSize(pixelSize);
        f.setWeight(weight);
        setFont(f);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(QFontMetrics(f).height() + 4);
    }

    void setText(const QString& text) {
        if (m_text == text) return;
        m_text = text;
        update();
    }

    QString text() const noexcept { return m_text; }

    void setColor(const QColor& c) {
        if (m_color == c) return;
        m_color = c;
        update();
    }

    QSize minimumSizeHint() const override { return {40, height()}; }

protected:
    void paintEvent(QPaintEvent*) override {
        if (m_text.isEmpty() || width() <= 4) return;
        QPainter p(this);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.setFont(font());
        p.setPen(m_color);
        const QFontMetrics fm(font());
        p.drawText(rect(), m_align | Qt::TextSingleLine,
                   fm.elidedText(m_text, Qt::ElideRight, width()));
    }

private:
    QString m_text;
    QColor m_color = Qt::white;
    Qt::Alignment m_align = Qt::AlignLeft | Qt::AlignVCenter;
};

// ---------------------------------------------------------------------------
// NowPlayingView
// ---------------------------------------------------------------------------
NowPlayingView::NowPlayingView(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFocusPolicy(Qt::StrongFocus);
    setAutoFillBackground(false);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 14, 24, 18);
    root->setSpacing(10);

    // ── Clean Top Bar: Equalizer | Quiet Album Context | BigScreen, Collapse
    m_topBar = new QWidget(this);
    auto* topLay = new QHBoxLayout(m_topBar);
    topLay->setContentsMargins(0, 0, 0, 0);
    topLay->setSpacing(8);

    m_eqBtn = new ArrisIconButton(ArrisIcon::Equalizer, m_theme, 36, false, m_topBar);
    m_eqBtn->setFocusPolicy(Qt::NoFocus);
    m_eqBtn->setToolTip(QStringLiteral("均衡器与音效"));
    {
        QSizePolicy sp = m_eqBtn->sizePolicy();
        sp.setRetainSizeWhenHidden(true);
        m_eqBtn->setSizePolicy(sp);
    }
    connect(m_eqBtn, &QPushButton::clicked, this, &NowPlayingView::equalizerRequested);
#ifdef Q_OS_MACOS
    m_eqBtn->hide();
#endif

    m_contextLabel = new ElidedLabel(13, QFont::Medium, Qt::AlignCenter, m_topBar);
    m_contextLabel->setText(QString());
    {
        QSizePolicy sp = m_contextLabel->sizePolicy();
        sp.setRetainSizeWhenHidden(true);
        m_contextLabel->setSizePolicy(sp);
    }

    m_bigScreenBtn = new ArrisIconButton(ArrisIcon::BigScreen, m_theme, 36, false, m_topBar);
    m_bigScreenBtn->setFocusPolicy(Qt::NoFocus);
    m_bigScreenBtn->setToolTip(QStringLiteral("大屏沉浸歌词"));
    connect(m_bigScreenBtn, &QPushButton::clicked, this, &NowPlayingView::toggleBigScreen);

    m_dismissBtn = new ArrisIconButton(ArrisIcon::Collapse, m_theme, 36, false, m_topBar);
    m_dismissBtn->setFocusPolicy(Qt::NoFocus);
    m_dismissBtn->setToolTip(QStringLiteral("收起 (Esc)"));
    connect(m_dismissBtn, &QPushButton::clicked, this, &NowPlayingView::dismissRequested);

    // Left slot + balanced right slot keep center album context optically centered
    auto* leftTopSlot = new QWidget(m_topBar);
    auto* leftTopLay = new QHBoxLayout(leftTopSlot);
    leftTopLay->setContentsMargins(0, 0, 0, 0);
    leftTopLay->addWidget(m_eqBtn);
    leftTopLay->addStretch(1);
    leftTopSlot->setFixedWidth(84);

    auto* rightTopSlot = new QWidget(m_topBar);
    auto* rightTopLay = new QHBoxLayout(rightTopSlot);
    rightTopLay->setContentsMargins(0, 0, 0, 0);
    rightTopLay->setSpacing(8);
    rightTopLay->addStretch(1);
    rightTopLay->addWidget(m_bigScreenBtn);
    rightTopLay->addWidget(m_dismissBtn);
    rightTopSlot->setFixedWidth(84);

    topLay->addWidget(leftTopSlot);
    topLay->addWidget(m_contextLabel, 1);
    topLay->addWidget(rightTopSlot);
    root->addWidget(m_topBar);

    // ── Body: 44% Left / 56% Right (switches vertical when < 760px) ────────
    m_bodyLayout = new QBoxLayout(QBoxLayout::LeftToRight);
    m_bodyLayout->setContentsMargins(0, 4, 0, 0);
    m_bodyLayout->setSpacing(24);
    root->addLayout(m_bodyLayout, 1);

    // ── Left Pane ──────────────────────────────────────────────────────────
    m_leftPane = new QWidget(this);
    m_leftPane->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* leftLay = new QVBoxLayout(m_leftPane);
    leftLay->setContentsMargins(8, 2, 8, 6);
    leftLay->setSpacing(10);
    leftLay->addStretch(1);

    m_coverFrame = new CoverGlowFrame(m_theme, m_leftPane);
    m_cover = new RoundedCoverWidget(m_theme, 280, false, m_coverFrame);
    m_coverFrame->setCoverWidget(m_cover);
    leftLay->addWidget(m_coverFrame, 0, Qt::AlignHCenter);

    m_infoBlock = new QWidget(m_leftPane);
    m_infoBlock->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_infoBlock->setFixedWidth(320);
    auto* infoLay = new QVBoxLayout(m_infoBlock);
    infoLay->setContentsMargins(0, 2, 0, 0);
    infoLay->setSpacing(8);

    // Title + Heart button row
    auto* titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(10);

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);

    m_titleLabel = new ElidedLabel(22, QFont::Bold, Qt::AlignLeft | Qt::AlignVCenter, m_infoBlock);
    m_titleLabel->setText(QStringLiteral("未在播放"));

    auto* metaRow = new QHBoxLayout();
    metaRow->setContentsMargins(0, 0, 0, 0);
    metaRow->setSpacing(7);

    m_metaLabel = new ElidedLabel(14, QFont::Normal, Qt::AlignLeft | Qt::AlignVCenter, m_infoBlock);
    m_metaLabel->setText(QStringLiteral("选择一首歌曲开始聆听"));

    m_sourceBadge = new QLabel(m_infoBlock);
    m_sourceBadge->setFixedHeight(17);
    m_sourceBadge->hide();

    metaRow->addWidget(m_metaLabel, 1);
    metaRow->addWidget(m_sourceBadge, 0, Qt::AlignVCenter);

    textCol->addWidget(m_titleLabel);
    textCol->addLayout(metaRow);

    m_likeBtn = new ArrisIconButton(ArrisIcon::HeartOutline, m_theme, 38, false, m_infoBlock);
    m_likeBtn->setFocusPolicy(Qt::NoFocus);
    m_likeBtn->setToolTip(QStringLiteral("喜欢"));
    connect(m_likeBtn, &QPushButton::clicked, this, &NowPlayingView::likeToggleRequested);

    titleRow->addLayout(textCol, 1);
    titleRow->addWidget(m_likeBtn, 0, Qt::AlignVCenter);
    infoLay->addLayout(titleRow);

    // SlimProgressBar + split timestamps
    auto* progCol = new QVBoxLayout();
    progCol->setContentsMargins(0, 2, 0, 0);
    progCol->setSpacing(2);

    m_progress = new SlimProgressBar(m_theme, m_infoBlock);
    m_progress->setFixedHeight(20);
    connect(m_progress, &SlimProgressBar::seekRequested, this, &NowPlayingView::seekRequested);

    auto* timeRow = new QHBoxLayout();
    timeRow->setContentsMargins(0, 0, 0, 0);
    m_posLabel = new QLabel(QStringLiteral("00:00"), m_infoBlock);
    m_durLabel = new QLabel(QStringLiteral("00:00"), m_infoBlock);
    QFont tf = m_posLabel->font();
    tf.setPixelSize(12);
    m_posLabel->setFont(tf);
    m_durLabel->setFont(tf);
    timeRow->addWidget(m_posLabel);
    timeRow->addStretch(1);
    timeRow->addWidget(m_durLabel);

    progCol->addWidget(m_progress);
    progCol->addLayout(timeRow);
    infoLay->addLayout(progCol);

    // Transport Row: symmetric left/right side slots keep PlayDiscButton optically centered
    auto* transportRow = new QHBoxLayout();
    transportRow->setContentsMargins(0, 4, 0, 2);
    transportRow->setSpacing(8);

    auto* leftTransportSlot = new QWidget(m_infoBlock);
    leftTransportSlot->setFixedWidth(68);
    auto* leftTransportLay = new QHBoxLayout(leftTransportSlot);
    leftTransportLay->setContentsMargins(0, 0, 0, 0);
    m_modeBtn = new ArrisIconButton(modeIcon(m_mode), m_theme, 36, false, leftTransportSlot);
    m_modeBtn->setFocusPolicy(Qt::NoFocus);
    connect(m_modeBtn, &QPushButton::clicked, this, &NowPlayingView::cycleModeRequested);
    leftTransportLay->addWidget(m_modeBtn, 0, Qt::AlignLeft | Qt::AlignVCenter);
    leftTransportLay->addStretch(1);

    m_prevBtn = new ArrisIconButton(ArrisIcon::Previous, m_theme, 42, false, m_infoBlock);
    m_prevBtn->setFocusPolicy(Qt::NoFocus);
    m_prevBtn->setToolTip(QStringLiteral("上一首"));
    connect(m_prevBtn, &QPushButton::clicked, this, &NowPlayingView::previousRequested);

    m_playBtn = new PlayDiscButton(m_theme, 54, m_infoBlock);
    m_playBtn->setToolTip(QStringLiteral("播放 / 暂停"));
    connect(m_playBtn, &QAbstractButton::clicked, this, &NowPlayingView::togglePlayPauseRequested);

    m_nextBtn = new ArrisIconButton(ArrisIcon::Next, m_theme, 42, false, m_infoBlock);
    m_nextBtn->setFocusPolicy(Qt::NoFocus);
    m_nextBtn->setToolTip(QStringLiteral("下一首"));
    connect(m_nextBtn, &QPushButton::clicked, this, &NowPlayingView::nextRequested);

    auto* rightTransportSlot = new QWidget(m_infoBlock);
    rightTransportSlot->setFixedWidth(68);
    auto* rightTransportLay = new QHBoxLayout(rightTransportSlot);
    rightTransportLay->setContentsMargins(0, 0, 0, 0);
    rightTransportLay->addStretch(1);
    m_qualityBtn = new QPushButton(QStringLiteral("标准"), rightTransportSlot);
    m_qualityBtn->setCursor(Qt::PointingHandCursor);
    m_qualityBtn->setFocusPolicy(Qt::NoFocus);
    m_qualityBtn->setFixedHeight(24);
    m_qualityBtn->setToolTip(QStringLiteral("切换音质档位"));
    connect(m_qualityBtn, &QPushButton::clicked, this, &NowPlayingView::showQualityMenu);
    rightTransportLay->addWidget(m_qualityBtn, 0, Qt::AlignRight | Qt::AlignVCenter);

    transportRow->addWidget(leftTransportSlot);
    transportRow->addStretch(1);
    transportRow->addWidget(m_prevBtn);
    transportRow->addWidget(m_playBtn);
    transportRow->addWidget(m_nextBtn);
    transportRow->addStretch(1);
    transportRow->addWidget(rightTransportSlot);
    infoLay->addLayout(transportRow);

    // Compact volume row
    auto* volRow = new QHBoxLayout();
    volRow->setContentsMargins(0, 0, 0, 0);
    volRow->setSpacing(8);

    m_volumeBtn = new ArrisIconButton(ArrisIcon::VolumeHigh, m_theme, 30, false, m_infoBlock);
    m_volumeBtn->setFocusPolicy(Qt::NoFocus);
    m_volumeBtn->setToolTip(QStringLiteral("静音 / 取消静音"));
    connect(m_volumeBtn, &QPushButton::clicked, this, [this]() {
        if (m_volumePercent > 0) {
            if (m_volumePercent >= 5) {
                m_lastNonZeroVolume = m_volumePercent;
            }
            setVolume(0);
            emit volumeChanged(0);
        } else {
            const int restore = m_lastNonZeroVolume >= 5 ? m_lastNonZeroVolume : 60;
            setVolume(restore);
            emit volumeChanged(restore);
        }
    });

    m_volumeSlider = new QSlider(Qt::Horizontal, m_infoBlock);
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(m_volumePercent);
    m_volumeSlider->setMaximumWidth(180);
    m_volumeSlider->setCursor(Qt::PointingHandCursor);
    m_volumeSlider->setFocusPolicy(Qt::NoFocus);
    m_volumeSlider->setToolTip(QStringLiteral("音量"));
    connect(m_volumeSlider, &QSlider::valueChanged, this, [this](int val) {
        m_volumePercent = std::clamp(val, 0, 100);
        if (m_volumePercent >= 5) {
            m_lastNonZeroVolume = m_volumePercent;
        }
        updateVolumeIcon();
        emit volumeChanged(m_volumePercent);
    });
    connect(m_volumeSlider, &QSlider::sliderReleased, this, [this]() {
        if (m_volumePercent > 0) {
            m_lastNonZeroVolume = m_volumePercent;
        }
    });

    volRow->addStretch(1);
    volRow->addWidget(m_volumeBtn);
    volRow->addWidget(m_volumeSlider, 1);
    volRow->addStretch(1);
    infoLay->addLayout(volRow);

    leftLay->addWidget(m_infoBlock, 0, Qt::AlignHCenter);
    leftLay->addStretch(1);

    // ── Right Pane: Segmented Tabs + Lyrics / Queue Stack ──────────────────
    m_rightPane = new QWidget(this);
    m_rightPane->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* rightLay = new QVBoxLayout(m_rightPane);
    rightLay->setContentsMargins(4, 0, 4, 0);
    rightLay->setSpacing(10);

    m_tabs = new ArrisSegmentedTabs({QStringLiteral("歌词"), QStringLiteral("播放队列")}, m_theme, 0, m_rightPane);
    rightLay->addWidget(m_tabs, 0, Qt::AlignLeft);

    m_stack = new QStackedWidget(m_rightPane);
    m_lyricsCanvas = new LyricsCanvasWidget(m_theme, m_stack);
    m_queuePanel = new QueuePanel(m_theme, m_stack);
    m_stack->addWidget(m_lyricsCanvas);
    m_stack->addWidget(m_queuePanel);
    rightLay->addWidget(m_stack, 1);

    connect(m_tabs, &ArrisSegmentedTabs::currentChanged, m_stack, &QStackedWidget::setCurrentIndex);
    connect(m_lyricsCanvas, &LyricsCanvasWidget::focusToggleRequested, this, &NowPlayingView::toggleBigScreen);

    m_bodyLayout->addWidget(m_leftPane, 44);
    m_bodyLayout->addWidget(m_rightPane, 56);

    updateModeButton();
    updateQualityChip();
    updateContextLabel();
    applyTheme();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            ++m_themeGen;
            if (!m_coverImage.isNull()) {
                m_coverAccent = ThemeManager::extractCoverAccent(m_coverImage, m_theme->isDark());
                m_coverFrame->setGlowColor(m_coverAccent);
            }
            applyTheme();
        });
    }
}

uint64_t NowPlayingView::imageFingerprint(const QImage& image) noexcept {
    if (image.isNull()) return 0;
    uint64_t h = 0xcbf29ce484222325ULL;
    auto mix = [&h](uint64_t v) noexcept {
        h ^= v;
        h *= 0x100000001b3ULL;
    };
    const int w = image.width();
    const int ht = image.height();
    mix(static_cast<uint64_t>(w));
    mix(static_cast<uint64_t>(ht));
    for (int gy = 0; gy < 5; ++gy) {
        const int y = std::clamp((ht * (gy * 2 + 1)) / 10, 0, ht - 1);
        for (int gx = 0; gx < 5; ++gx) {
            const int x = std::clamp((w * (gx * 2 + 1)) / 10, 0, w - 1);
            mix(static_cast<uint64_t>(image.pixel(x, y)));
        }
    }
    return h == 0 ? 1ULL : h;
}

void NowPlayingView::setSong(const std::optional<SongItem>& song) {
    m_song = song;
    m_urlInfo = {};
    updateQualityChip();

    if (!song.has_value()) {
        m_titleLabel->setText(QStringLiteral("未在播放"));
        m_metaLabel->setText(QStringLiteral("选择一首歌曲开始聆听"));
        m_sourceBadge->hide();
        m_cover->setFallbackTitle(QString());
        m_cover->clearImage();
        m_lastCoverPixmapKey = 0;
        m_lastCoverImageKey = 0;
        m_lastCoverFingerprint = 0;
        m_coverImage = QImage();
        m_blurredBackdrop = QImage();
        m_coverAccent = QColor();
        m_coverFrame->setGlowColor(QColor());
        ++m_coverGen;
        updateContextLabel();
        update();
        return;
    }

    const SongItem& s = *song;
    const QString title = s.nameQ().isEmpty() ? QStringLiteral("未知歌曲") : s.nameQ();
    const QString artist = s.artistDisplay().isEmpty() ? QStringLiteral("未知歌手") : s.artistDisplay();
    const QString album = s.albumDisplay();
    const QString meta = album.isEmpty() ? artist : QStringLiteral("%1 · %2").arg(artist, album);

    m_titleLabel->setText(title);
    m_metaLabel->setText(meta);
    m_cover->setFallbackTitle(title);

    const QString tag = sourceShortLabel(s.resolvedSource());
    m_sourceBadge->setText(tag);
    m_sourceBadge->setVisible(!tag.isEmpty());
    updateContextLabel();
}

void NowPlayingView::setCoverPixmap(const QPixmap& pixmap) {
    if (pixmap.isNull()) {
        if (!m_cover->hasImage() && m_coverImage.isNull()) return;
        m_cover->clearImage();
        m_lastCoverPixmapKey = 0;
        m_lastCoverImageKey = 0;
        m_lastCoverFingerprint = 0;
        updateBackdropSource(QImage());
        return;
    }
    const qint64 key = pixmap.cacheKey();
    if (key != 0 && key == m_lastCoverPixmapKey && !m_coverImage.isNull()) {
        return;
    }
    m_lastCoverPixmapKey = key;
    m_cover->setPixmap(pixmap);
    const QImage img = pixmap.toImage();
    m_lastCoverImageKey = img.cacheKey();
    updateBackdropSource(img);
}

void NowPlayingView::setCoverImage(const QImage& image) {
    if (image.isNull()) {
        if (!m_cover->hasImage() && m_coverImage.isNull()) return;
        m_cover->clearImage();
        m_lastCoverPixmapKey = 0;
        m_lastCoverImageKey = 0;
        m_lastCoverFingerprint = 0;
        updateBackdropSource(QImage());
        return;
    }
    const qint64 imgKey = image.cacheKey();
    if (imgKey != 0 && imgKey == m_lastCoverImageKey && !m_coverImage.isNull()) {
        return;
    }
    const uint64_t fp = imageFingerprint(image);
    if (fp != 0 && fp == m_lastCoverFingerprint && !m_coverImage.isNull()) {
        m_lastCoverImageKey = imgKey;
        return;
    }
    m_lastCoverImageKey = imgKey;
    const QPixmap pm = QPixmap::fromImage(image);
    m_lastCoverPixmapKey = pm.cacheKey();
    m_cover->setPixmap(pm);
    updateBackdropSource(image);
}

void NowPlayingView::updateBackdropSource(const QImage& image) {
    if (image.isNull()) {
        m_coverImage = QImage();
        m_blurredBackdrop = QImage();
        m_coverAccent = QColor();
        m_lastCoverFingerprint = 0;
        m_coverFrame->setGlowColor(QColor());
        ++m_coverGen;
        update();
        return;
    }

    const uint64_t fp = imageFingerprint(image);
    if (fp != 0 && fp == m_lastCoverFingerprint && !m_blurredBackdrop.isNull()) {
        return;
    }

    m_lastCoverFingerprint = fp;
    m_coverImage = image;
    m_blurredBackdrop = buildBlurredBackdrop(image);
    if (m_theme) {
        m_coverAccent = ThemeManager::extractCoverAccent(image, m_theme->isDark());
        m_coverFrame->setGlowColor(m_coverAccent);
    }
    ++m_coverGen;
    update();
}

QImage NowPlayingView::buildBlurredBackdrop(const QImage& source) {
    if (source.isNull()) return {};

    const int side = std::min(source.width(), source.height());
    const int ox = (source.width() - side) / 2;
    const int oy = (source.height() - side) / 2;
    QImage small = source.copy(ox, oy, side, side)
                       .scaled(kBackdropSampleSize, kBackdropSampleSize,
                               Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                       .convertToFormat(QImage::Format_ARGB32_Premultiplied);

    const int w = small.width();
    const int h = small.height();
    std::vector<uint8_t> bufA(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    std::vector<uint8_t> bufB(bufA.size());

    for (int y = 0; y < h; ++y) {
        std::memcpy(bufA.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4,
                    small.constScanLine(y),
                    static_cast<size_t>(w) * 4);
    }

    for (int pass = 0; pass < 3; ++pass) {
        boxBlurPassH(bufA.data(), bufB.data(), w, h, 3);
        boxBlurPassV(bufB.data(), bufA.data(), w, h, 3);
    }

    for (int y = 0; y < h; ++y) {
        std::memcpy(small.scanLine(y),
                    bufA.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4,
                    static_cast<size_t>(w) * 4);
    }
    return small;
}

void NowPlayingView::rebuildBackdropCache() {
    if (!m_theme || width() <= 0 || height() <= 0) {
        m_cachedBackdrop = QPixmap();
        return;
    }

    const qreal dpr = devicePixelRatioF();
    const int physW = std::max(1, static_cast<int>(std::ceil(width() * dpr)));
    const int physH = std::max(1, static_cast<int>(std::ceil(height() * dpr)));

    QPixmap pm(physW, physH);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const auto& pal = m_theme->palette();

    p.fillRect(QRect(0, 0, width(), height()), pal.background);

    if (!m_blurredBackdrop.isNull()) {
        const double scale = std::max(
            static_cast<double>(width()) / std::max(1, m_blurredBackdrop.width()),
            static_cast<double>(height()) / std::max(1, m_blurredBackdrop.height()));
        const double drawW = m_blurredBackdrop.width() * scale;
        const double drawH = m_blurredBackdrop.height() * scale;
        const QRectF dst((width() - drawW) * 0.5, (height() - drawH) * 0.5, drawW, drawH);
        p.save();
        p.setOpacity(pal.isDark ? 0.36 : 0.22);
        p.drawImage(dst, m_blurredBackdrop);
        p.restore();
    }

    const QColor ambientTint = m_coverAccent.isValid() ? m_coverAccent : pal.primary;
    QRadialGradient radial(QPointF(width() * 0.24, height() * 0.38),
                           std::max(width(), height()) * 0.72);
    radial.setColorAt(0.0, ThemeManager::withAlpha(ambientTint, pal.isDark ? 0.20 : 0.14));
    radial.setColorAt(0.55, ThemeManager::withAlpha(ambientTint, pal.isDark ? 0.08 : 0.05));
    radial.setColorAt(1.0, Qt::transparent);
    p.fillRect(QRect(0, 0, width(), height()), radial);

    QLinearGradient scrim(0.0, 0.0, 0.0, height());
    scrim.setColorAt(0.0, ThemeManager::withAlpha(pal.background, pal.isDark ? 0.56 : 0.68));
    scrim.setColorAt(0.50, ThemeManager::withAlpha(pal.background, pal.isDark ? 0.66 : 0.76));
    scrim.setColorAt(1.0, ThemeManager::withAlpha(pal.background, pal.isDark ? 0.82 : 0.88));
    p.fillRect(QRect(0, 0, width(), height()), scrim);
    p.end();

    m_cachedBackdrop = std::move(pm);
    m_cachedBackdropSize = size();
    m_cachedBackdropDpr = dpr;
    m_cachedCoverGen = m_coverGen;
    m_cachedThemeGen = m_themeGen;
    m_cachedBackdropDark = pal.isDark;
}

void NowPlayingView::setPlaybackState(PlaybackState state) {
    m_state = state;
    m_progress->setBuffering(state == PlaybackState::Loading);
    m_playBtn->setPlaybackState(state);
    if (m_lyricsCanvas) {
        m_lyricsCanvas->setPlaybackState(state);
    }
    switch (state) {
        case PlaybackState::Playing:
            m_playBtn->setToolTip(QStringLiteral("暂停"));
            break;
        case PlaybackState::Loading:
            m_playBtn->setToolTip(QStringLiteral("缓冲中…"));
            break;
        case PlaybackState::Stopped:
        case PlaybackState::Paused:
        case PlaybackState::Error:
            m_playBtn->setToolTip(QStringLiteral("播放"));
            break;
    }
}

void NowPlayingView::setPosition(int64_t posMs, int64_t durMs) {
    m_posMs = std::max<int64_t>(0, posMs);
    m_durMs = std::max<int64_t>(0, durMs);
    m_progress->setPositionMs(m_posMs);
    m_progress->setDurationMs(m_durMs);
    m_posLabel->setText(formatDurationMs(m_posMs));
    m_durLabel->setText(formatDurationMs(m_durMs));
}

void NowPlayingView::setUrlInfo(const SongUrlResult& info) {
    m_urlInfo = info;
    updateQualityChip();
}

void NowPlayingView::setPreferredQuality(const QString& level) {
    const QString trimmed = level.trimmed();
    if (m_preferredQuality == trimmed) return;
    m_preferredQuality = trimmed;
    updateQualityChip();
}

void NowPlayingView::setQueueMode(QueueMode mode) {
    m_mode = mode;
    updateModeButton();
}

void NowPlayingView::setVolume(int percent) {
    m_volumePercent = std::clamp(percent, 0, 100);
    if (m_volumePercent >= 5) {
        m_lastNonZeroVolume = m_volumePercent;
    }
    const QSignalBlocker blocker(m_volumeSlider);
    m_volumeSlider->setValue(m_volumePercent);
    updateVolumeIcon();
}

void NowPlayingView::setLiked(bool liked) {
    m_liked = liked;
    m_likeBtn->setIconGlyph(liked ? ArrisIcon::HeartFilled : ArrisIcon::HeartOutline);
    m_likeBtn->setActive(liked);
    m_likeBtn->setToolTip(liked ? QStringLiteral("取消喜欢") : QStringLiteral("喜欢"));
}

void NowPlayingView::showQueueTab() {
    if (m_bigScreen) {
        toggleBigScreen();
    }
    m_tabs->setCurrentIndex(1, false);
    m_stack->setCurrentIndex(1);
}

void NowPlayingView::showLyricsTab() {
    m_tabs->setCurrentIndex(0, false);
    m_stack->setCurrentIndex(0);
}

void NowPlayingView::toggleBigScreen() {
    m_bigScreen = !m_bigScreen;
    m_bigScreenBtn->setActive(m_bigScreen);
    m_bigScreenBtn->setToolTip(m_bigScreen ? QStringLiteral("退出大屏") : QStringLiteral("大屏沉浸歌词"));
    m_eqBtn->setVisible(!m_bigScreen);
    m_contextLabel->setVisible(!m_bigScreen);
    m_leftPane->setVisible(!m_bigScreen);
    m_tabs->setVisible(!m_bigScreen);
    if (m_bigScreen) {
        showLyricsTab();
    }
    emit bigScreenToggled(m_bigScreen);
    updateResponsiveLayout();
}

ArrisIcon NowPlayingView::modeIcon(QueueMode mode) {
    switch (mode) {
        case QueueMode::Cycle:    return ArrisIcon::RepeatAll;
        case QueueMode::Single:   return ArrisIcon::RepeatOne;
        case QueueMode::Shuffle:  return ArrisIcon::Shuffle;
        case QueueMode::Line:     return ArrisIcon::RepeatLine;
        case QueueMode::Infinity: return ArrisIcon::InfinityFm;
    }
    return ArrisIcon::RepeatAll;
}

void NowPlayingView::updateModeButton() {
    m_modeBtn->setIconGlyph(modeIcon(m_mode));
    m_modeBtn->setToolTip(modeTooltip(m_mode));
    m_modeBtn->setActive(m_mode == QueueMode::Shuffle ||
                         m_mode == QueueMode::Single ||
                         m_mode == QueueMode::Infinity);
}

QString NowPlayingView::modeTooltip(QueueMode mode) {
    if (mode == QueueMode::Infinity) {
        return QStringLiteral("心动无限");
    }
    return modeDisplayName(mode);
}

void NowPlayingView::updateVolumeIcon() {
    if (m_volumePercent <= 0) {
        m_volumeBtn->setIconGlyph(ArrisIcon::VolumeMute);
    } else if (m_volumePercent < 45) {
        m_volumeBtn->setIconGlyph(ArrisIcon::VolumeLow);
    } else {
        m_volumeBtn->setIconGlyph(ArrisIcon::VolumeHigh);
    }
}

void NowPlayingView::updateContextLabel() {
    if (!m_contextLabel) return;
    if (!m_song.has_value()) {
        m_contextLabel->setText(QString());
        return;
    }
    const QString album = m_song->albumDisplay().trimmed();
    m_contextLabel->setText(album.isEmpty() ? QStringLiteral("正在播放") : album);
}

QString NowPlayingView::compactQualityLabel(std::string_view level) {
    const auto norm = QualityLadder::normalizeCapabilityLevel(level);
    if (norm == "standard") return QStringLiteral("标准");
    if (norm == "higher")   return QStringLiteral("较高");
    if (norm == "exhigh")   return QStringLiteral("极高");
    if (norm == "lossless") return QStringLiteral("无损");
    if (norm == "hires")    return QStringLiteral("高解析");
    if (norm == "jyeffect") return QStringLiteral("环绕声");
    if (norm == "jymaster") return QStringLiteral("超清母带");
    if (norm == "dolby")    return QStringLiteral("杜比");
    const QString fallback = QualityLadder::displayLabel(norm);
    return fallback.isEmpty() ? QStringLiteral("标准") : fallback;
}

void NowPlayingView::updateQualityChip() {
    if (m_urlInfo.isTrial) {
        m_qualityBtn->setText(QStringLiteral("试听"));
        m_qualityBtn->setToolTip(QStringLiteral("当前为试听片段，点击切换音质档位"));
        return;
    }

    const std::string prefStd = m_preferredQuality.toStdString();
    const std::string_view fallbackLvl = !m_urlInfo.actualLevel.empty()
                                             ? std::string_view(m_urlInfo.actualLevel)
                                             : (!m_urlInfo.requestedLevel.empty()
                                                    ? std::string_view(m_urlInfo.requestedLevel)
                                                    : std::string_view(prefStd));
    const auto measured = QualityLadder::measureLevel(m_urlInfo.br, m_urlInfo.type);
    const std::string_view displayLvl = measured ? *measured : fallbackLvl;

    const QString compact = compactQualityLabel(displayLvl);
    m_qualityBtn->setText(compact);

    const QString fullTier = QualityLadder::displayLabel(displayLvl);
    const QString container = QString::fromStdString(m_urlInfo.type).toUpper();
    const QString brText = QualityLadder::bitrateLabel(m_urlInfo.br);

    QStringList detailParts;
    if (!fullTier.isEmpty()) detailParts.push_back(fullTier);
    if (!container.isEmpty()) detailParts.push_back(container);
    if (!brText.isEmpty()) detailParts.push_back(brText);

    QString tip = detailParts.isEmpty()
                      ? QStringLiteral("点击切换音质档位")
                      : QStringLiteral("%1 · 点击切换音质档位").arg(detailParts.join(QStringLiteral(" · ")));

    if (!m_urlInfo.requestedLevel.empty()) {
        const auto verdict = QualityLadder::assess(
            m_urlInfo.requestedLevel,
            m_urlInfo.actualLevel,
            m_urlInfo.br,
            m_urlInfo.type,
            m_urlInfo.songMaxLevel,
            m_urlInfo.levelFromFile);
        if (verdict.status == QualityStatus::Downgraded) {
            tip = QStringLiteral("%1\n已降级为 %2（请求 %3）")
                      .arg(detailParts.join(QStringLiteral(" · ")),
                           QualityLadder::displayLabel(
                               QualityLadder::defaultQualityForIndex(verdict.displayIndex)),
                           QualityLadder::displayLabel(m_urlInfo.requestedLevel));
        } else if (verdict.status == QualityStatus::SongLacksTier) {
            tip = QStringLiteral("%1\n音源最高仅支持当前档位")
                      .arg(detailParts.join(QStringLiteral(" · ")));
        }
    }
    m_qualityBtn->setToolTip(tip);
}

void NowPlayingView::showQualityMenu() {
    if (!m_theme || !m_qualityBtn) return;
    const auto& pal = m_theme->palette();

    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    menu->setStyleSheet(QStringLiteral(
        "QMenu { background: %1; color: %2; border: 1px solid %3;"
        " border-radius: 12px; padding: 6px; font-size: 13px; }"
        "QMenu::item { padding: 7px 16px; border-radius: 8px; }"
        "QMenu::item:selected { background: %4; color: %5; }")
        .arg(pal.surfaceContainerHigh.name(),
             pal.onSurface.name(),
             pal.outlineVariant.name(),
             ThemeManager::withAlpha(pal.primary, 0.16).name(QColor::HexArgb),
             pal.accentInk.name()));

    const std::string activeLvl = !m_preferredQuality.isEmpty()
                                      ? m_preferredQuality.toStdString()
                                      : (!m_urlInfo.requestedLevel.empty()
                                             ? m_urlInfo.requestedLevel
                                             : m_urlInfo.actualLevel);
    const int activeIdx = QualityLadder::indexForQuality(activeLvl);

    QPointer<NowPlayingView> safeSelf(this);
    for (int i = 0; i < QualityLadder::LEVEL_COUNT; ++i) {
        const std::string_view lvl = QualityLadder::LEVELS[static_cast<size_t>(i)];
        const QString key = QString::fromUtf8(lvl.data(), static_cast<qsizetype>(lvl.size()));
        const QString label = QualityLadder::displayLabel(lvl);

        QAction* act = menu->addAction(label);
        act->setCheckable(true);
        act->setChecked(i == activeIdx);
        connect(act, &QAction::triggered, menu, [safeSelf, key]() {
            if (!safeSelf) return;
            safeSelf->m_preferredQuality = key;
            emit safeSelf->qualitySelected(key);
        });
    }

    const QPoint btnGlobal = m_qualityBtn->mapToGlobal(QPoint(0, 0));
    const QSize ms = menu->sizeHint();
    QPoint popupPos(btnGlobal.x() + m_qualityBtn->width() - ms.width(),
                    btnGlobal.y() - ms.height() - 6);

    if (const QScreen* scr = QGuiApplication::screenAt(btnGlobal)
                                 ? QGuiApplication::screenAt(btnGlobal)
                                 : QGuiApplication::primaryScreen()) {
        const QRect avail = scr->availableGeometry();
        popupPos.setX(std::clamp(popupPos.x(), avail.left() + 8,
                                 std::max(avail.left() + 8, avail.right() - ms.width() - 8)));
        if (popupPos.y() < avail.top() + 8) {
            popupPos.setY(std::min(btnGlobal.y() + m_qualityBtn->height() + 6,
                                   avail.bottom() - ms.height() - 8));
        }
        popupPos.setY(std::clamp(popupPos.y(), avail.top() + 8,
                                 std::max(avail.top() + 8, avail.bottom() - ms.height() - 8)));
    }
    menu->popup(popupPos);
}

void NowPlayingView::updateResponsiveLayout() {
    const bool narrow = (width() < kNarrowBreakpointPx) && !m_bigScreen;
    if (narrow != m_narrowLayout) {
        m_narrowLayout = narrow;
        m_bodyLayout->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        m_bodyLayout->setSpacing(narrow ? 12 : 24);
        if (narrow) {
            m_bodyLayout->setStretch(0, 0);
            m_bodyLayout->setStretch(1, 1);
        } else {
            m_bodyLayout->setStretch(0, 44);
            m_bodyLayout->setStretch(1, 56);
        }
    }

    int coverEdge = 260;
    int maxInfoW = 360;
    if (m_narrowLayout) {
        coverEdge = std::clamp(std::min(width() - 120, height() / 3), 120, 220);
        maxInfoW = std::max(260, width() - 64);
    } else {
        const int paneOuterW = static_cast<int>((width() - 72) * 0.44);
        const int paneW = paneOuterW - 52;
        const int availH = height() - 380;
        coverEdge = std::clamp(std::min(paneW, availH), 136, 360);
        maxInfoW = std::max(260, paneOuterW - 20);
    }

    if (m_cover->edgePx() != coverEdge) {
        m_cover->setEdgePx(coverEdge);
    }
    if (m_infoBlock) {
        const int desiredInfoW = std::min(std::max(coverEdge, 320), std::min(maxInfoW, 420));
        const int clampedInfoW = std::max(260, desiredInfoW);
        if (m_infoBlock->width() != clampedInfoW) {
            m_infoBlock->setFixedWidth(clampedInfoW);
        }
    }
}

void NowPlayingView::applyTheme() {
    if (!m_theme) return;
    const auto& pal = m_theme->palette();

    m_contextLabel->setColor(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.78));
    m_titleLabel->setColor(pal.onBackground);
    m_metaLabel->setColor(pal.onSurfaceVariant);

    // Quiet low-emphasis source tag (no loud border)
    m_sourceBadge->setStyleSheet(QStringLiteral(
        "color: %1; background: %2; border: none;"
        " border-radius: 4px; font-size: 10px; font-weight: 500; padding: 0px 5px;")
        .arg(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.85).name(QColor::HexArgb),
             ThemeManager::withAlpha(pal.onBackground, pal.isDark ? 0.09 : 0.06).name(QColor::HexArgb)));

    const QString timeStyle = QStringLiteral("color: %1; background: transparent;")
                                  .arg(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.86).name(QColor::HexArgb));
    m_posLabel->setStyleSheet(timeStyle);
    m_durLabel->setStyleSheet(timeStyle);

    m_qualityBtn->setStyleSheet(QStringLiteral(
        "QPushButton { color: %1; background: %2; border: 1px solid %3;"
        " border-radius: 12px; padding: 0 9px; font-size: 11px; font-weight: 600; outline: none; }"
        "QPushButton:hover { background: %4; border-color: %5; }")
        .arg(pal.accentInk.name(),
             ThemeManager::withAlpha(pal.primary, pal.isDark ? 0.14 : 0.10).name(QColor::HexArgb),
             ThemeManager::withAlpha(pal.accentInk, 0.24).name(QColor::HexArgb),
             ThemeManager::withAlpha(pal.primary, pal.isDark ? 0.22 : 0.16).name(QColor::HexArgb),
             ThemeManager::withAlpha(pal.accentInk, 0.50).name(QColor::HexArgb)));

    m_volumeSlider->setStyleSheet(QStringLiteral(
        "QSlider { background: transparent; height: 22px; }"
        "QSlider::groove:horizontal { height: 3px; border-radius: 1px; background: %1; }"
        "QSlider::sub-page:horizontal { height: 3px; border-radius: 1px; background: %2; }"
        "QSlider::handle:horizontal { width: 11px; height: 11px; margin: -4px 0;"
        " border-radius: 5px; background: %3; border: 1px solid %4; }"
        "QSlider::handle:horizontal:hover { width: 13px; height: 13px; margin: -5px 0; border-radius: 6px; }")
        .arg(ThemeManager::withAlpha(pal.onBackground, pal.isDark ? 0.22 : 0.16).name(QColor::HexArgb),
             pal.accentInk.name(),
             pal.onBackground.name(),
             ThemeManager::withAlpha(pal.background, 0.5).name(QColor::HexArgb)));

    update();
}

void NowPlayingView::paintEvent(QPaintEvent*) {
    if (!m_theme || width() <= 0 || height() <= 0) return;

    const auto& pal = m_theme->palette();
    const qreal dpr = devicePixelRatioF();
    const bool cacheInvalid =
        m_cachedBackdrop.isNull() ||
        m_cachedBackdropSize != size() ||
        !qFuzzyCompare(m_cachedBackdropDpr, dpr) ||
        m_cachedCoverGen != m_coverGen ||
        m_cachedThemeGen != m_themeGen ||
        m_cachedBackdropDark != pal.isDark;

    if (cacheInvalid) {
        rebuildBackdropCache();
    }

    if (!m_cachedBackdrop.isNull()) {
        QPainter p(this);
        p.drawPixmap(rect(), m_cachedBackdrop);
    }
}

void NowPlayingView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateResponsiveLayout();
}

void NowPlayingView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        emit dismissRequested();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace arris
