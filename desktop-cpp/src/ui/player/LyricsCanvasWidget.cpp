#include "ui/player/LyricsCanvasWidget.hpp"
#include "ui/widgets/ArrisIcons.hpp"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QImage>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QTextLayout>
#include <QTextLine>
#include <QTextOption>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace arris {

namespace {

constexpr double kMinFontScale = 0.7;
constexpr double kMaxFontScale = 1.5;
constexpr double kScaleStep = 0.1;
constexpr int kResumeDelayMs = 5000;
constexpr int kAnimIntervalMs = 16;
constexpr int kPosAdvanceStaleMs = 260;
constexpr double kClickDragThresholdPx = 8.0;
constexpr double kBaseMainPx = 24.0;
constexpr double kBaseRomanPx = 13.0;
constexpr double kBaseTransPx = 15.0;
constexpr double kActiveAnchorRatio = 0.42;

std::vector<QString> mapSubLines(const std::vector<LrcLine>& mainLines,
                                 const std::vector<LrcLine>& subLines) {
    std::vector<QString> mapped(mainLines.size());
    if (mainLines.empty() || subLines.empty()) return mapped;

    std::vector<bool> usedSub(subLines.size(), false);
    // Pass 1: exact timestamp match (in order for duplicates)
    size_t searchStart = 0;
    for (size_t i = 0; i < mainLines.size(); ++i) {
        const int64_t t = mainLines[i].timeMs;
        while (searchStart < subLines.size() && subLines[searchStart].timeMs < t) {
            ++searchStart;
        }
        for (size_t j = searchStart; j < subLines.size() && subLines[j].timeMs == t; ++j) {
            if (!usedSub[j] && !subLines[j].text.empty()) {
                mapped[i] = QString::fromStdString(subLines[j].text).trimmed();
                usedSub[j] = true;
                break;
            }
        }
    }

    // Pass 2: nearest-neighbor within 1200ms for remaining gaps
    constexpr int64_t kMaxGapMs = 1200;
    for (size_t i = 0; i < mainLines.size(); ++i) {
        if (!mapped[i].isEmpty()) continue;
        const int64_t t = mainLines[i].timeMs;
        int64_t bestDelta = kMaxGapMs + 1;
        size_t bestIdx = subLines.size();
        for (size_t j = 0; j < subLines.size(); ++j) {
            if (usedSub[j] || subLines[j].text.empty()) continue;
            const int64_t delta = std::llabs(subLines[j].timeMs - t);
            if (delta < bestDelta) {
                bestDelta = delta;
                bestIdx = j;
            }
        }
        if (bestIdx < subLines.size()) {
            mapped[i] = QString::fromStdString(subLines[bestIdx].text).trimmed();
            usedSub[bestIdx] = true;
        }
    }
    return mapped;
}

std::unique_ptr<QTextLayout> buildWrappedLayout(const QString& text,
                                                const QFont& font,
                                                double maxWidth,
                                                double& outHeight) {
    auto layout = std::make_unique<QTextLayout>(text, font);
    QTextOption opt;
    opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    opt.setAlignment(Qt::AlignLeft);
    layout->setTextOption(opt);
    layout->setCacheEnabled(true);

    double y = 0.0;
    const double lineSpacing = std::max(4.0, font.pixelSize() * 0.28);
    layout->beginLayout();
    while (true) {
        QTextLine line = layout->createLine();
        if (!line.isValid()) break;
        line.setLineWidth(std::max(40.0, maxWidth));
        line.setPosition(QPointF(0.0, y));
        y += line.height() + lineSpacing;
    }
    layout->endLayout();
    if (y > 0.0) y -= lineSpacing;
    outHeight = y;
    return layout;
}

double computeWordSweepCharPos(const LrcLine& line, int textLen, int64_t posMs) {
    if (line.words.empty() || textLen <= 0) return -1.0;

    int64_t lastEnd = line.timeMs;
    for (const auto& w : line.words) {
        const int64_t end = w.startMs + std::max<int64_t>(0, w.durationMs);
        if (end > lastEnd) lastEnd = end;
    }
    if (line.words.front().startMs > posMs) {
        return 0.0;
    }
    if (posMs >= lastEnd) {
        return static_cast<double>(textLen);
    }

    for (size_t i = 0; i < line.words.size(); ++i) {
        const auto& w = line.words[i];
        const int64_t wStart = w.startMs;
        const int64_t wDur = std::max<int64_t>(1, w.durationMs);
        const int64_t wEnd = wStart + wDur;

        if (posMs < wStart) {
            return static_cast<double>(std::clamp(w.charStart, 0, textLen));
        }
        if (posMs <= wEnd) {
            const double frac = std::clamp(
                static_cast<double>(posMs - wStart) / static_cast<double>(wDur),
                0.0, 1.0);
            const double s = static_cast<double>(std::clamp(w.charStart, 0, textLen));
            const double e = static_cast<double>(std::clamp(w.charEndExclusive, 0, textLen));
            return s + (e - s) * frac;
        }
    }
    return static_cast<double>(textLen);
}

double sweepXForTextLine(const QTextLine& tl, double charPos) {
    const int start = tl.textStart();
    const int end = start + tl.textLength();
    if (charPos <= static_cast<double>(start)) return 0.0;
    if (charPos >= static_cast<double>(end)) return tl.naturalTextWidth();

    const int lo = std::clamp(static_cast<int>(std::floor(charPos)), start, end);
    const int hi = std::clamp(lo + 1, start, end);
    const double frac = charPos - static_cast<double>(lo);
    const double x0 = tl.cursorToX(lo);
    const double x1 = tl.cursorToX(hi);
    return x0 + (x1 - x0) * frac;
}

} // namespace

// ---------------------------------------------------------------------------
// ToolbarIconButton — crisp ArrisIcons vector glyph inside floating toolbar
// ---------------------------------------------------------------------------
class LyricsCanvasWidget::ToolbarIconButton : public QPushButton {
public:
    ToolbarIconButton(ArrisIcon icon, ThemeManager* theme, QWidget* parent = nullptr)
        : QPushButton(parent), m_icon(icon), m_theme(theme) {
        setFixedSize(28, 26);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

    void setIconGlyph(ArrisIcon icon) {
        if (m_icon == icon) return;
        m_icon = icon;
        update();
    }

    void setActive(bool active) {
        if (m_active == active) return;
        m_active = active;
        update();
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }

    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_theme->palette();

        QColor bg = Qt::transparent;
        if (m_active) {
            bg = ThemeManager::withAlpha(pal.primary, m_hovered ? 0.26 : 0.20);
        } else if (m_hovered && isEnabled()) {
            bg = ThemeManager::withAlpha(pal.onBackground, 0.08);
        }
        if (bg.alpha() > 0) {
            p.setPen(Qt::NoPen);
            p.setBrush(bg);
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 11.0, 11.0);
        }

        QColor fg = m_active ? pal.accentInk
                             : (m_hovered ? pal.onSurface : pal.onSurfaceVariant);
        if (!isEnabled()) {
            fg = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.35);
        }
        const double edge = 15.0;
        const QRectF iconRect((width() - edge) * 0.5, (height() - edge) * 0.5, edge, edge);
        ArrisIcons::draw(p, m_icon, iconRect, fg, 1.85);
    }

private:
    ArrisIcon m_icon;
    ThemeManager* m_theme = nullptr;
    bool m_active = false;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// LyricsCanvasWidget
// ---------------------------------------------------------------------------
LyricsCanvasWidget::LyricsCanvasWidget(ThemeManager* theme, QWidget* parent)
    : QWidget(parent),
      m_theme(theme),
      m_emptyMessage(QStringLiteral("暂无歌词")) {
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    m_animTimer = new QTimer(this);
    m_animTimer->setInterval(kAnimIntervalMs);
    m_animTimer->setTimerType(Qt::PreciseTimer);
    connect(m_animTimer, &QTimer::timeout, this, &LyricsCanvasWidget::onAnimTick);

    m_resumeTimer = new QTimer(this);
    m_resumeTimer->setSingleShot(true);
    m_resumeTimer->setInterval(kResumeDelayMs);
    connect(m_resumeTimer, &QTimer::timeout, this, [this]() {
        m_userScrolling = false;
        if (m_returnBtn) m_returnBtn->hide();
        updateTargetScroll(false);
        updateAnimTimerState();
        update();
    });

    m_copyFeedbackTimer = new QTimer(this);
    m_copyFeedbackTimer->setSingleShot(true);
    m_copyFeedbackTimer->setInterval(1400);
    connect(m_copyFeedbackTimer, &QTimer::timeout, this, [this]() {
        m_copiedFlash = false;
        if (m_copyBtn) {
            m_copyBtn->setIconGlyph(ArrisIcon::Copy);
            m_copyBtn->setActive(false);
            m_copyBtn->setToolTip(QStringLiteral("复制歌词"));
        }
    });

    buildToolbar();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            updateToolbarStyle();
            update();
        });
    }
}

LyricsCanvasWidget::~LyricsCanvasWidget() = default;

void LyricsCanvasWidget::buildToolbar() {
    m_toolbar = new QWidget(this);
    m_toolbar->setObjectName(QStringLiteral("lyricsToolbar"));
    m_toolbar->setAttribute(Qt::WA_StyledBackground, true);
    auto* lay = new QHBoxLayout(m_toolbar);
    lay->setContentsMargins(6, 4, 6, 4);
    lay->setSpacing(2);

    auto makeBtn = [this](const QString& text, const QString& tip) {
        auto* btn = new QPushButton(text, m_toolbar);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(tip);
        btn->setFixedHeight(26);
        btn->setFocusPolicy(Qt::NoFocus);
        return btn;
    };

    m_scaleDownBtn = makeBtn(QStringLiteral("A−"), QStringLiteral("缩小歌词字号"));
    m_scaleUpBtn = makeBtn(QStringLiteral("A+"), QStringLiteral("放大歌词字号"));
    m_transBtn = makeBtn(QStringLiteral("译"), QStringLiteral("显示/隐藏翻译"));
    m_romanBtn = makeBtn(QStringLiteral("音"), QStringLiteral("显示/隐藏音译"));

    m_copyBtn = new ToolbarIconButton(ArrisIcon::Copy, m_theme, m_toolbar);
    m_copyBtn->setToolTip(QStringLiteral("复制歌词"));

    m_scaleDownBtn->setFixedWidth(30);
    m_scaleUpBtn->setFixedWidth(30);
    m_transBtn->setFixedWidth(28);
    m_romanBtn->setFixedWidth(28);

    m_transBtn->setCheckable(true);
    m_romanBtn->setCheckable(true);
    m_transBtn->setChecked(m_showTranslation);
    m_romanBtn->setChecked(m_showRomanization);

    lay->addWidget(m_scaleDownBtn);
    lay->addWidget(m_scaleUpBtn);
    lay->addSpacing(4);
    lay->addWidget(m_transBtn);
    lay->addWidget(m_romanBtn);
    lay->addSpacing(4);
    lay->addWidget(m_copyBtn);

    connect(m_scaleDownBtn, &QPushButton::clicked, this, [this]() {
        const double next = std::clamp(m_fontScale - kScaleStep, kMinFontScale, kMaxFontScale);
        if (std::abs(next - m_fontScale) > 1e-4) {
            setFontScale(next);
            emit fontScaleChanged(m_fontScale);
        }
    });
    connect(m_scaleUpBtn, &QPushButton::clicked, this, [this]() {
        const double next = std::clamp(m_fontScale + kScaleStep, kMinFontScale, kMaxFontScale);
        if (std::abs(next - m_fontScale) > 1e-4) {
            setFontScale(next);
            emit fontScaleChanged(m_fontScale);
        }
    });
    connect(m_transBtn, &QPushButton::clicked, this, [this]() {
        const bool next = !m_showTranslation;
        setShowTranslation(next);
        emit translationToggled(next);
    });
    connect(m_romanBtn, &QPushButton::clicked, this, [this]() {
        const bool next = !m_showRomanization;
        setShowRomanization(next);
        emit romanizationToggled(next);
    });
    connect(m_copyBtn, &QPushButton::clicked, this, [this]() {
        const QString text = copyLyricsText();
        if (text.isEmpty()) return;
        if (auto* cb = QApplication::clipboard()) {
            cb->setText(text);
        }
        m_copiedFlash = true;
        m_copyBtn->setIconGlyph(ArrisIcon::Check);
        m_copyBtn->setActive(true);
        m_copyBtn->setToolTip(QStringLiteral("已复制"));
        m_copyFeedbackTimer->start();
    });

    m_returnBtn = new QPushButton(QStringLiteral("回到当前"), this);
    m_returnBtn->setCursor(Qt::PointingHandCursor);
    m_returnBtn->setFixedHeight(32);
    m_returnBtn->setFocusPolicy(Qt::NoFocus);
    m_returnBtn->hide();
    connect(m_returnBtn, &QPushButton::clicked, this, [this]() {
        m_resumeTimer->stop();
        m_userScrolling = false;
        m_returnBtn->hide();
        updateTargetScroll(false);
        updateAnimTimerState();
        update();
    });

    m_toolbar->adjustSize();
    m_returnBtn->adjustSize();
    updateToolbarStyle();
    positionFloatingControls();
}

void LyricsCanvasWidget::updateToolbarStyle() {
    if (!m_theme || !m_toolbar) return;
    const auto& pal = m_theme->palette();

    const QColor barBg = ThemeManager::withAlpha(pal.surface, pal.isDark ? 0.56 : 0.72);
    const QColor border = ThemeManager::withAlpha(pal.onBackground, pal.isDark ? 0.055 : 0.05);
    m_toolbar->setStyleSheet(QStringLiteral(
        "#lyricsToolbar { background: %1; border: 1px solid %2; border-radius: 17px; }")
        .arg(barBg.name(QColor::HexArgb), border.name(QColor::HexArgb)));

    auto styleBtn = [&pal](QPushButton* btn, bool active) {
        if (!btn) return;
        const QColor bg = active ? ThemeManager::withAlpha(pal.primary, 0.20) : Qt::transparent;
        const QColor fg = active ? pal.accentInk : pal.onSurfaceVariant;
        const QColor hoverBg = active ? ThemeManager::withAlpha(pal.primary, 0.26)
                                      : ThemeManager::withAlpha(pal.onBackground, 0.08);
        const QColor disFg = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.35);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 11px;"
            " font-size: 12px; font-weight: %3; padding: 0 7px; outline: none; }"
            "QPushButton:hover { background: %4; color: %5; }"
            "QPushButton:disabled { color: %6; background: transparent; }")
            .arg(bg.name(QColor::HexArgb),
                 fg.name(QColor::HexArgb),
                 active ? QStringLiteral("600") : QStringLiteral("500"),
                 hoverBg.name(QColor::HexArgb),
                 active ? pal.accentInk.name() : pal.onSurface.name(),
                 disFg.name(QColor::HexArgb)));
    };

    styleBtn(m_scaleDownBtn, false);
    styleBtn(m_scaleUpBtn, false);
    styleBtn(m_transBtn, m_showTranslation);
    styleBtn(m_romanBtn, m_showRomanization);

    m_scaleDownBtn->setEnabled(m_fontScale > kMinFontScale + 0.001);
    m_scaleUpBtn->setEnabled(m_fontScale < kMaxFontScale - 0.001);
    m_copyBtn->setEnabled(!m_bundle.empty());
    m_copyBtn->setActive(m_copiedFlash);

    if (m_returnBtn) {
        const QColor pillBg = ThemeManager::withAlpha(pal.surface, pal.isDark ? 0.88 : 0.92);
        const QColor pillBorder = ThemeManager::withAlpha(pal.accentInk, 0.38);
        m_returnBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 16px;"
            " font-size: 12px; font-weight: 600; padding: 0 16px; outline: none; }"
            "QPushButton:hover { background: %4; }")
            .arg(pillBg.name(QColor::HexArgb),
                 pal.accentInk.name(),
                 pillBorder.name(QColor::HexArgb),
                 ThemeManager::withAlpha(pal.primary, 0.16).name(QColor::HexArgb)));
    }
}

void LyricsCanvasWidget::positionFloatingControls() {
    if (m_toolbar) {
        m_toolbar->adjustSize();
        const int x = std::max(12, width() - m_toolbar->width() - 16);
        m_toolbar->move(x, 12);
        m_toolbar->raise();
    }
    if (m_returnBtn) {
        m_returnBtn->adjustSize();
        const int w = std::max(96, m_returnBtn->width());
        m_returnBtn->setFixedWidth(w);
        m_returnBtn->move((width() - w) / 2, std::max(12, height() - m_returnBtn->height() - 18));
        m_returnBtn->raise();
    }
}

void LyricsCanvasWidget::setLyricBundle(const LyricBundle& bundle) {
    m_bundle = bundle;
    m_lineStarts = LyricClock::lineStarts(m_bundle.lines, true);
    m_breaks = KaraokeTimeline::findBreaks(m_bundle.lines, m_bundle.translations, true);
    m_activeLine = LyricClock::currentLineIndex(m_posMs, m_lineStarts);
    m_hoveredLine = -1;
    m_userScrolling = false;
    m_hasActivePosAdvance = false;
    if (m_resumeTimer) m_resumeTimer->stop();
    if (m_returnBtn) m_returnBtn->hide();

    m_layoutDirty = true;
    m_fadeAlpha = (m_bundle.empty() || !isVisible()) ? 1.0 : 0.0;
    if (isVisible()) {
        rebuildLayout();
        updateTargetScroll(true);
    }
    updateToolbarStyle();
    updateAnimTimerState();
    update();
}

void LyricsCanvasWidget::setPlaybackState(PlaybackState state) {
    if (m_playbackState == state) return;
    m_playbackState = state;
    if (state != PlaybackState::Playing) {
        m_hasActivePosAdvance = false;
        m_posClock.invalidate();
        m_animTimer->stop();
        update();
    } else {
        updateAnimTimerState();
    }
}

void LyricsCanvasWidget::setPositionMs(int64_t posMs) {
    const int64_t clamped = std::max<int64_t>(0, posMs);
    const bool movedForward = clamped > m_posMs && (clamped - m_posMs) < 1500;
    if (clamped != m_posMs) {
        m_posMs = clamped;
        if (m_playbackState == PlaybackState::Playing && movedForward) {
            m_hasActivePosAdvance = true;
            m_posClock.restart();
        } else {
            m_hasActivePosAdvance = false;
        }
    }

    const int nextLine = LyricClock::currentLineIndex(m_posMs, m_lineStarts);
    const bool lineChanged = (nextLine != m_activeLine);
    if (lineChanged) {
        m_activeLine = nextLine;
        if (!m_userScrolling) {
            updateTargetScroll(false);
        }
    }

    updateAnimTimerState();

    // Skip repaint for plain LRC when active line, scroll, and break state are all settled.
    const bool scrollSettled = std::abs(m_scrollY - m_targetScrollY) <= 0.35;
    const bool fadeSettled = m_fadeAlpha >= 0.999;
    const bool needsWordOrBreakPaint =
        (m_wordAnimMode != Off && activeLineHasWords()) || isInActiveBreak(m_posMs);

    if (lineChanged || needsWordOrBreakPaint || !scrollSettled || !fadeSettled) {
        update();
    }
}

void LyricsCanvasWidget::setShowTranslation(bool show) {
    if (m_showTranslation == show) return;
    m_showTranslation = show;
    if (m_transBtn) m_transBtn->setChecked(show);
    m_layoutDirty = true;
    if (isVisible()) {
        rebuildLayout();
        updateTargetScroll(false);
    }
    updateToolbarStyle();
    updateAnimTimerState();
    update();
}

void LyricsCanvasWidget::setShowRomanization(bool show) {
    if (m_showRomanization == show) return;
    m_showRomanization = show;
    if (m_romanBtn) m_romanBtn->setChecked(show);
    m_layoutDirty = true;
    if (isVisible()) {
        rebuildLayout();
        updateTargetScroll(false);
    }
    updateToolbarStyle();
    updateAnimTimerState();
    update();
}

void LyricsCanvasWidget::setFontScale(double scale) {
    const double clamped = std::clamp(scale, kMinFontScale, kMaxFontScale);
    if (std::abs(m_fontScale - clamped) < 1e-4) return;
    m_fontScale = clamped;
    m_layoutDirty = true;
    if (isVisible()) {
        rebuildLayout();
        updateTargetScroll(false);
    }
    updateToolbarStyle();
    updateAnimTimerState();
    update();
}

void LyricsCanvasWidget::setWordAnimMode(int mode) {
    const int clamped = std::clamp(mode, 0, 2);
    if (m_wordAnimMode == clamped) return;
    m_wordAnimMode = clamped;
    updateAnimTimerState();
    update();
}

void LyricsCanvasWidget::setEmptyMessage(const QString& msg) {
    if (m_emptyMessage == msg) return;
    m_emptyMessage = msg;
    update();
}

QString LyricsCanvasWidget::copyLyricsText() const {
    if (m_bundle.empty()) return {};
    const auto transMap = mapSubLines(m_bundle.lines, m_bundle.translations);
    const auto romanMap = mapSubLines(m_bundle.lines, m_bundle.romans);

    QStringList blocks;
    blocks.reserve(static_cast<qsizetype>(m_bundle.lines.size()));
    for (size_t i = 0; i < m_bundle.lines.size(); ++i) {
        QStringList parts;
        const QString mainText = QString::fromStdString(m_bundle.lines[i].text).trimmed();
        if (mainText.isEmpty()) continue;
        parts.push_back(mainText);
        if (m_showRomanization && !romanMap[i].isEmpty()) {
            parts.push_back(romanMap[i]);
        }
        if (m_showTranslation && !transMap[i].isEmpty()) {
            parts.push_back(transMap[i]);
        }
        blocks.push_back(parts.join(QLatin1Char('\n')));
    }
    const bool multiTrack = m_showTranslation || m_showRomanization;
    return blocks.join(multiTrack ? QStringLiteral("\n\n") : QStringLiteral("\n"));
}

void LyricsCanvasWidget::rebuildLayout() {
    m_layouts.clear();
    m_contentHeight = 0.0;
    if (m_bundle.empty()) {
        m_layoutDirty = false;
        return;
    }

    const double padX = std::clamp(width() * 0.08, 28.0, 68.0);
    const double usableWidth = std::max(80.0, width() - padX * 2.0 - 16.0);

    // Reserve bold metrics for wrapping so lines never jump vertically when becoming active.
    QFont mainFont = font();
    mainFont.setPixelSize(std::max(14, static_cast<int>(std::lround(kBaseMainPx * m_fontScale))));
    mainFont.setWeight(QFont::Bold);

    QFont romanFont = font();
    romanFont.setPixelSize(std::max(10, static_cast<int>(std::lround(kBaseRomanPx * m_fontScale))));
    romanFont.setWeight(QFont::Normal);

    QFont transFont = font();
    transFont.setPixelSize(std::max(11, static_cast<int>(std::lround(kBaseTransPx * m_fontScale))));
    transFont.setWeight(QFont::Normal);

    const auto transMap = mapSubLines(m_bundle.lines, m_bundle.translations);
    const auto romanMap = mapSubLines(m_bundle.lines, m_bundle.romans);

    std::unordered_set<int> breakBeforeLine;
    for (const auto& b : m_breaks) {
        breakBeforeLine.insert(b.nextLineIndex);
    }

    const double lineGap = 22.0 * m_fontScale;
    const double subGap = 5.0 * m_fontScale;
    const double breakReserve = 34.0 * m_fontScale;
    double y = 72.0;

    m_layouts.reserve(m_bundle.lines.size());
    for (size_t i = 0; i < m_bundle.lines.size(); ++i) {
        LineLayout entry;
        entry.lineIndex = static_cast<int>(i);
        entry.timeMs = m_bundle.lines[i].timeMs;
        entry.text = QString::fromStdString(m_bundle.lines[i].text);

        if (breakBeforeLine.count(static_cast<int>(i)) > 0) {
            entry.breakSpaceAbove = breakReserve;
            y += breakReserve;
        }

        entry.topY = y;
        entry.mainTopY = y;
        entry.mainLayout = buildWrappedLayout(entry.text, mainFont, usableWidth, entry.mainHeight);
        double curY = y + entry.mainHeight;

        if (m_showRomanization && !romanMap[i].isEmpty()) {
            entry.roman = romanMap[i];
            curY += subGap;
            entry.romanTopY = curY;
            entry.romanLayout = buildWrappedLayout(entry.roman, romanFont, usableWidth, entry.romanHeight);
            curY += entry.romanHeight;
        }

        if (m_showTranslation && !transMap[i].isEmpty()) {
            entry.translation = transMap[i];
            curY += subGap;
            entry.transTopY = curY;
            entry.transLayout = buildWrappedLayout(entry.translation, transFont, usableWidth, entry.transHeight);
            curY += entry.transHeight;
        }

        entry.totalHeight = curY - entry.topY;
        y = curY + lineGap;
        m_layouts.push_back(std::move(entry));
    }

    m_contentHeight = y + 72.0;
    m_layoutDirty = false;
}

double LyricsCanvasWidget::clampScroll(double y) const noexcept {
    const double viewH = std::max(1.0, static_cast<double>(height()));
    const double minY = std::min(0.0, -viewH * 0.45);
    const double maxY = std::max(0.0, m_contentHeight - viewH * 0.52);
    return std::clamp(y, minY, maxY);
}

void LyricsCanvasWidget::updateTargetScroll(bool immediate) {
    if (m_layouts.empty()) {
        m_targetScrollY = 0.0;
        if (immediate) m_scrollY = 0.0;
        return;
    }

    double anchorY = m_layouts.front().topY;
    double anchorH = m_layouts.front().totalHeight;
    if (m_activeLine >= 0 && m_activeLine < static_cast<int>(m_layouts.size())) {
        const auto& active = m_layouts[static_cast<size_t>(m_activeLine)];
        anchorY = active.topY;
        anchorH = active.totalHeight;
    }

    const double target = (anchorY + anchorH * 0.5) - height() * kActiveAnchorRatio;
    m_targetScrollY = clampScroll(target);
    if (immediate) {
        m_scrollY = m_targetScrollY;
    }
}

int64_t LyricsCanvasWidget::currentDisplayPosMs() const noexcept {
    if (m_playbackState == PlaybackState::Playing &&
        m_hasActivePosAdvance && m_posClock.isValid()) {
        const int64_t elapsed = m_posClock.elapsed();
        if (elapsed > 0 && elapsed < kPosAdvanceStaleMs) {
            return LyricClock::extrapolate(m_posMs, elapsed, 1.0);
        }
    }
    return m_posMs;
}

bool LyricsCanvasWidget::activeLineHasWords() const noexcept {
    if (m_activeLine < 0 || m_activeLine >= static_cast<int>(m_bundle.lines.size())) {
        return false;
    }
    return !m_bundle.lines[static_cast<size_t>(m_activeLine)].words.empty();
}

bool LyricsCanvasWidget::isInActiveBreak(int64_t displayPosMs) const noexcept {
    for (const auto& b : m_breaks) {
        if (displayPosMs >= b.startMs && displayPosMs < b.endMs) {
            return true;
        }
    }
    return false;
}

bool LyricsCanvasWidget::hasLiveSweepOrBreak() const noexcept {
    if (m_playbackState != PlaybackState::Playing) {
        return false;
    }
    if (!m_hasActivePosAdvance || !m_posClock.isValid() || m_posClock.elapsed() >= kPosAdvanceStaleMs) {
        return false;
    }
    if (m_wordAnimMode != Off && activeLineHasWords()) {
        return true;
    }
    return isInActiveBreak(currentDisplayPosMs());
}

void LyricsCanvasWidget::updateAnimTimerState() {
    if (!isVisible()) {
        m_animTimer->stop();
        return;
    }
    const bool needScroll = std::abs(m_scrollY - m_targetScrollY) > 0.35;
    const bool needFade = m_fadeAlpha < 0.999;
    const bool needSweep = hasLiveSweepOrBreak();

    if (needScroll || needFade || needSweep) {
        if (!m_animTimer->isActive()) {
            m_frameClock.restart();
            m_animTimer->start();
        }
    } else {
        m_animTimer->stop();
    }
}

void LyricsCanvasWidget::onAnimTick() {
    const double dtSec = m_frameClock.isValid()
                             ? std::clamp(m_frameClock.restart() / 1000.0, 0.001, 0.05)
                             : (kAnimIntervalMs / 1000.0);

    const double diff = m_targetScrollY - m_scrollY;
    if (std::abs(diff) > 0.35) {
        const double factor = 1.0 - std::exp(-dtSec * 10.5);
        m_scrollY += diff * factor;
        if (std::abs(m_targetScrollY - m_scrollY) <= 0.35) {
            m_scrollY = m_targetScrollY;
        }
    } else {
        m_scrollY = m_targetScrollY;
    }

    if (m_fadeAlpha < 1.0) {
        m_fadeAlpha = std::min(1.0, m_fadeAlpha + dtSec / 0.26);
    }

    update();
    updateAnimTimerState();
}

void LyricsCanvasWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    positionFloatingControls();
    m_layoutDirty = true;
    if (!isVisible()) {
        return;
    }
    rebuildLayout();
    if (!m_userScrolling) {
        updateTargetScroll(true);
    } else {
        m_targetScrollY = clampScroll(m_targetScrollY);
        m_scrollY = clampScroll(m_scrollY);
    }
}

void LyricsCanvasWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    positionFloatingControls();
    if (m_layoutDirty) {
        rebuildLayout();
        if (!m_userScrolling) {
            updateTargetScroll(true);
        } else {
            m_targetScrollY = clampScroll(m_targetScrollY);
            m_scrollY = clampScroll(m_scrollY);
        }
    }
    updateAnimTimerState();
    update();
}

void LyricsCanvasWidget::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    m_animTimer->stop();
}

void LyricsCanvasWidget::wheelEvent(QWheelEvent* event) {
    if (m_bundle.empty()) {
        QWidget::wheelEvent(event);
        return;
    }
    const QPoint angle = event->angleDelta();
    const QPoint pixel = event->pixelDelta();
    double deltaY = 0.0;
    if (!pixel.isNull()) {
        deltaY = -static_cast<double>(pixel.y());
    } else {
        deltaY = -static_cast<double>(angle.y()) * 0.6;
    }
    if (std::abs(deltaY) < 0.01) return;

    m_userScrolling = true;
    m_targetScrollY = clampScroll(m_targetScrollY + deltaY);
    if (m_returnBtn) m_returnBtn->show();
    m_resumeTimer->start();

    const int hit = hitTestLine(event->position().y());
    if (hit != m_hoveredLine) {
        m_hoveredLine = hit;
        setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }

    updateAnimTimerState();
    update();
    event->accept();
}

int LyricsCanvasWidget::hitTestLine(double widgetY) const {
    if (m_layouts.empty()) return -1;
    const double contentY = widgetY + m_scrollY;
    const double pad = 8.0;
    for (const auto& entry : m_layouts) {
        if (contentY >= entry.topY - pad && contentY <= entry.topY + entry.totalHeight + pad) {
            return entry.lineIndex;
        }
    }
    return -1;
}

void LyricsCanvasWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        m_pressPos = event->position();
        m_pressValid = true;
    }
    QWidget::mousePressEvent(event);
}

void LyricsCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    const int hit = hitTestLine(event->position().y());
    if (hit != m_hoveredLine) {
        m_hoveredLine = hit;
        setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void LyricsCanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_pressValid) {
        m_pressValid = false;
        const double dist = std::hypot(event->position().x() - m_pressPos.x(),
                                       event->position().y() - m_pressPos.y());
        if (dist <= kClickDragThresholdPx) {
            const int hit = hitTestLine(event->position().y());
            if (hit >= 0 && hit < static_cast<int>(m_bundle.lines.size())) {
                m_userScrolling = false;
                m_resumeTimer->stop();
                if (m_returnBtn) m_returnBtn->hide();

                const int64_t seekMs = (hit < static_cast<int>(m_lineStarts.size()))
                                           ? m_lineStarts[static_cast<size_t>(hit)]
                                           : m_bundle.lines[static_cast<size_t>(hit)].timeMs;
                if (hit == m_activeLine) {
                    updateTargetScroll(false);
                }
                emit seekRequested(static_cast<qint64>(seekMs));
                updateAnimTimerState();
                update();
                return;
            }
        }
    }
    QWidget::mouseReleaseEvent(event);
}

void LyricsCanvasWidget::leaveEvent(QEvent* event) {
    if (m_hoveredLine != -1) {
        m_hoveredLine = -1;
        setCursor(Qt::ArrowCursor);
        update();
    }
    QWidget::leaveEvent(event);
}

void LyricsCanvasWidget::drawBreakDots(QPainter& p,
                                       const KaraokeTimeline::BreakSpan& span,
                                       double centerY,
                                       double leftX,
                                       int64_t displayPosMs,
                                       const ArrisPalette& pal) const {
    const double dur = std::max(1.0, static_cast<double>(span.endMs - span.startMs));
    const double progress = std::clamp((static_cast<double>(displayPosMs - span.startMs)) / dur, 0.0, 1.0);
    const double dotR = 4.2 * std::clamp(m_fontScale, 0.85, 1.25);
    const double gap = dotR * 3.4;

    p.save();
    p.setPen(Qt::NoPen);
    for (int d = 0; d < 3; ++d) {
        const double segStart = d / 3.0;
        const double segEnd = (d + 1) / 3.0;
        const double local = std::clamp((progress - segStart) / (segEnd - segStart), 0.0, 1.0);
        const double alpha = 0.24 + 0.72 * local;
        const double scale = 0.90 + 0.16 * std::sin(local * 3.14159265358979323846);
        const QColor c = ThemeManager::lerpColor(pal.onBackground, pal.accentInk, local * 0.45);
        p.setBrush(ThemeManager::withAlpha(c, alpha));
        p.drawEllipse(QPointF(leftX + dotR + d * gap, centerY), dotR * scale, dotR * scale);
    }
    p.restore();
}

void LyricsCanvasWidget::drawActiveLineMain(QPainter& p,
                                            const LineLayout& entry,
                                            const LrcLine& sourceLine,
                                            double leftX,
                                            double mainY,
                                            int64_t displayPosMs,
                                            const ArrisPalette& pal) const {
    if (!entry.mainLayout) return;
    const QColor sungColor = pal.onBackground;
    const QColor unsungColor = ThemeManager::withAlpha(pal.onBackground, 0.42);

    const bool useWordMode = (m_wordAnimMode != Off) && !sourceLine.words.empty();
    if (!useWordMode) {
        p.setPen(sungColor);
        entry.mainLayout->draw(&p, QPointF(leftX, mainY));
        return;
    }

    const double charPos = computeWordSweepCharPos(sourceLine, entry.text.size(), displayPosMs);
    if (charPos < 0.0 || charPos >= static_cast<double>(entry.text.size())) {
        p.setPen(sungColor);
        entry.mainLayout->draw(&p, QPointF(leftX, mainY));
        return;
    }
    if (charPos <= 0.001) {
        p.setPen(unsungColor);
        entry.mainLayout->draw(&p, QPointF(leftX, mainY));
        return;
    }

    const double dpr = devicePixelRatioF();
    const double feather = std::max(14.0, 26.0 * m_fontScale);
    const int lineCount = entry.mainLayout->lineCount();

    for (int i = 0; i < lineCount; ++i) {
        const QTextLine tl = entry.mainLayout->lineAt(i);
        const int tlStart = tl.textStart();
        const int tlEnd = tlStart + tl.textLength();
        const QPointF drawOrigin(leftX, mainY);

        if (static_cast<double>(tlEnd) <= charPos) {
            p.setPen(sungColor);
            tl.draw(&p, drawOrigin);
            continue;
        }
        if (static_cast<double>(tlStart) >= charPos) {
            p.setPen(unsungColor);
            tl.draw(&p, drawOrigin);
            continue;
        }

        const double sweepX = sweepXForTextLine(tl, charPos);
        const QRectF lineRect = tl.rect().translated(drawOrigin);

        p.setPen(unsungColor);
        tl.draw(&p, drawOrigin);

        if (m_wordAnimMode == HardCut) {
            p.save();
            p.setClipRect(QRectF(lineRect.left() - 2.0,
                                 lineRect.top() - 4.0,
                                 std::max(0.0, sweepX + 2.0),
                                 lineRect.height() + 8.0));
            p.setPen(sungColor);
            tl.draw(&p, drawOrigin);
            p.restore();
            continue;
        }

        const int imgPad = 4;
        const double logicalW = std::max(4.0, std::ceil(tl.naturalTextWidth()) + imgPad * 2);
        const double logicalH = std::max(4.0, std::ceil(tl.height()) + imgPad * 2);
        const int reqPhysW = std::max(1, static_cast<int>(std::ceil(logicalW * dpr)));
        const int reqPhysH = std::max(1, static_cast<int>(std::ceil(logicalH * dpr)));

        if (m_lineBuf.isNull() ||
            m_lineBuf.width() < reqPhysW ||
            m_lineBuf.height() < reqPhysH ||
            !qFuzzyCompare(m_lineBuf.devicePixelRatio(), dpr)) {
            const int allocW = std::max(reqPhysW, ((reqPhysW + 63) / 64) * 64);
            const int allocH = std::max(reqPhysH, ((reqPhysH + 31) / 32) * 32);
            m_lineBuf = QImage(QSize(allocW, allocH), QImage::Format_ARGB32_Premultiplied);
            m_lineBuf.setDevicePixelRatio(dpr);
        }

        {
            QPainter lp(&m_lineBuf);
            lp.setCompositionMode(QPainter::CompositionMode_Source);
            lp.fillRect(QRectF(0.0, 0.0, logicalW, logicalH), Qt::transparent);
            lp.setCompositionMode(QPainter::CompositionMode_SourceOver);
            lp.setRenderHint(QPainter::Antialiasing, true);
            lp.setRenderHint(QPainter::TextAntialiasing, true);
            lp.setPen(sungColor);
            const QPointF localPos(static_cast<double>(imgPad) - tl.x(),
                                   static_cast<double>(imgPad) - tl.y());
            tl.draw(&lp, localPos);

            const double maskCenter = static_cast<double>(imgPad) + sweepX;
            const double halfF = feather * 0.5;
            QLinearGradient mask(QPointF(maskCenter - halfF, 0.0),
                                 QPointF(maskCenter + halfF, 0.0));
            mask.setColorAt(0.0, QColor(0, 0, 0, 255));
            mask.setColorAt(1.0, QColor(0, 0, 0, 0));
            lp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            lp.fillRect(QRectF(0.0, 0.0, logicalW, logicalH), mask);
        }

        p.drawImage(QRectF(lineRect.left() - imgPad, lineRect.top() - imgPad, logicalW, logicalH),
                    m_lineBuf,
                    QRectF(0.0, 0.0, logicalW * dpr, logicalH * dpr));
    }
}

void LyricsCanvasWidget::paintEvent(QPaintEvent*) {
    if (!m_theme || width() <= 0 || height() <= 0) return;
    if (m_layoutDirty) {
        rebuildLayout();
    }

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    const auto& pal = m_theme->palette();

    if (m_bundle.empty()) {
        p.save();
        const double iconEdge = 34.0;
        const QRectF iconRect((width() - iconEdge) * 0.5, height() * 0.5 - 48.0, iconEdge, iconEdge);
        ArrisIcons::draw(p, ArrisIcon::Lyrics, iconRect,
                         ThemeManager::withAlpha(pal.onSurfaceVariant, 0.34), 1.6);

        QFont msgF = font();
        msgF.setPixelSize(15);
        p.setFont(msgF);
        p.setPen(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.72));
        p.drawText(QRectF(24, height() * 0.5 - 2, width() - 48, 32),
                   Qt::AlignCenter, m_emptyMessage);
        p.restore();
        return;
    }

    // Reuse persistent offscreen ARGB32 layer buffer (only reallocate on size/dpr change)
    const double dpr = devicePixelRatioF();
    const int w = width();
    const int h = height();
    const QSize physSize(std::max(1, static_cast<int>(std::ceil(w * dpr))),
                         std::max(1, static_cast<int>(std::ceil(h * dpr))));
    if (m_layerBuf.size() != physSize || !qFuzzyCompare(m_layerBuf.devicePixelRatio(), dpr)) {
        m_layerBuf = QImage(physSize, QImage::Format_ARGB32_Premultiplied);
        m_layerBuf.setDevicePixelRatio(dpr);
    }
    m_layerBuf.fill(Qt::transparent);

    {
        QPainter lp(&m_layerBuf);
        lp.setRenderHint(QPainter::Antialiasing, true);
        lp.setRenderHint(QPainter::TextAntialiasing, true);

        const double padX = std::clamp(w * 0.08, 28.0, 68.0);
        const double textLeftX = padX + 16.0;
        const int64_t displayPos = currentDisplayPosMs();
        const double viewTop = -24.0;
        const double viewBottom = h + 24.0;

        const KaraokeTimeline::BreakSpan* activeBreak = nullptr;
        for (const auto& b : m_breaks) {
            if (displayPos >= b.startMs && displayPos < b.endMs) {
                activeBreak = &b;
                break;
            }
        }

        for (const auto& entry : m_layouts) {
            const double screenTop = entry.topY - m_scrollY;
            const double screenBottom = screenTop + entry.totalHeight;
            if (screenBottom < viewTop - 60.0 || screenTop > viewBottom + 60.0) {
                continue;
            }

            const bool isActive = (entry.lineIndex == m_activeLine);
            const bool isPast = (m_activeLine >= 0 && entry.lineIndex < m_activeLine);
            const bool isHovered = (entry.lineIndex == m_hoveredLine);

            if (activeBreak && activeBreak->nextLineIndex == entry.lineIndex) {
                const double dotCenterY = screenTop - entry.breakSpaceAbove * 0.52;
                drawBreakDots(lp, *activeBreak, dotCenterY, textLeftX, displayPos, pal);
            }

            if (isHovered && !isActive) {
                const QRectF hoverRect(padX - 6.0,
                                       screenTop - 8.0,
                                       std::max(40.0, w - (padX - 6.0) * 2.0),
                                       entry.totalHeight + 16.0);
                lp.setBrush(ThemeManager::withAlpha(pal.onBackground, 0.045));
                lp.setPen(Qt::NoPen);
                lp.drawRoundedRect(hoverRect, AppShapes::Medium, AppShapes::Medium);
            }

            const double mainAlpha = isActive ? 1.0 : (isPast ? 0.56 : 0.72);
            const double subAlpha = isActive ? 0.78 : (isPast ? 0.42 : 0.52);

            if (isActive) {
                // Soft accentInk left marker bar
                const QRectF barRect(padX,
                                     screenTop + 4.0,
                                     3.5,
                                     std::max(20.0, entry.totalHeight - 8.0));
                lp.setBrush(ThemeManager::withAlpha(pal.accentInk, 0.88));
                lp.setPen(Qt::NoPen);
                lp.drawRoundedRect(barRect, 1.75, 1.75);

                drawActiveLineMain(lp,
                                   entry,
                                   m_bundle.lines[static_cast<size_t>(entry.lineIndex)],
                                   textLeftX,
                                   entry.mainTopY - m_scrollY,
                                   displayPos,
                                   pal);
            } else if (entry.mainLayout) {
                lp.setPen(ThemeManager::withAlpha(pal.onBackground, mainAlpha));
                entry.mainLayout->draw(&lp, QPointF(textLeftX, entry.mainTopY - m_scrollY));
            }

            if (entry.romanLayout) {
                lp.setPen(ThemeManager::withAlpha(pal.onSurfaceVariant, subAlpha * 0.92));
                entry.romanLayout->draw(&lp, QPointF(textLeftX, entry.romanTopY - m_scrollY));
            }
            if (entry.transLayout) {
                lp.setPen(ThemeManager::withAlpha(pal.onBackground, subAlpha));
                entry.transLayout->draw(&lp, QPointF(textLeftX, entry.transTopY - m_scrollY));
            }
        }

        // True transparent alpha-mask feathering: 0 -> 1 -> 1 -> 0
        const double topStop = std::clamp(72.0 / std::max(1.0, static_cast<double>(h)), 0.04, 0.22);
        const double botStop = 1.0 - std::clamp(84.0 / std::max(1.0, static_cast<double>(h)), 0.04, 0.24);
        QLinearGradient mask(0.0, 0.0, 0.0, static_cast<double>(h));
        mask.setColorAt(0.0, QColor(0, 0, 0, 0));
        mask.setColorAt(topStop, QColor(0, 0, 0, 255));
        mask.setColorAt(botStop, QColor(0, 0, 0, 255));
        mask.setColorAt(1.0, QColor(0, 0, 0, 0));
        lp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        lp.fillRect(QRectF(0.0, 0.0, w, h), mask);
    }

    p.save();
    p.setOpacity(m_fadeAlpha);
    p.drawImage(QPointF(0.0, 0.0), m_layerBuf);
    p.restore();
}

} // namespace arris
