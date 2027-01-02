#include "ui/player/DesktopLyricsWindow.hpp"
#include "ui/widgets/ArrisIcons.hpp"

#include <QCloseEvent>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLinearGradient>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QWindow>

#ifdef ARRIS_HAS_LAYER_SHELL_QT
#include <LayerShellQt/Window>
#endif

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <climits>
#include <cmath>

namespace arris {

namespace {

constexpr int kMinWidthPx = 420;
constexpr int kMaxWidthPx = 1280;
constexpr int kDefaultWidthPx = 740;
constexpr double kDefaultRatioX = 0.50;
constexpr double kDefaultRatioY = 0.92;
constexpr int kMinFontPx = 18;
constexpr int kMaxFontPx = 48;
constexpr int kFontStepPx = 2;
constexpr int kToolbarHeightPx = 34;
constexpr int kLockHandleSizePx = 28;
constexpr int kResizeMarginPx = 10;
constexpr int kAnimIntervalMs = 16;
constexpr int kPosAdvanceStaleMs = 260;

std::vector<QString> mapTranslations(const std::vector<LrcLine>& mainLines,
                                     const std::vector<LrcLine>& transLines) {
    std::vector<QString> mapped(mainLines.size());
    if (mainLines.empty() || transLines.empty()) return mapped;

    std::vector<bool> used(transLines.size(), false);
    size_t searchStart = 0;
    for (size_t i = 0; i < mainLines.size(); ++i) {
        const int64_t t = mainLines[i].timeMs;
        while (searchStart < transLines.size() && transLines[searchStart].timeMs < t) {
            ++searchStart;
        }
        for (size_t j = searchStart; j < transLines.size() && transLines[j].timeMs == t; ++j) {
            if (!used[j] && !transLines[j].text.empty()) {
                mapped[i] = QString::fromStdString(transLines[j].text).trimmed();
                used[j] = true;
                break;
            }
        }
    }

    constexpr int64_t kMaxGapMs = 1200;
    for (size_t i = 0; i < mainLines.size(); ++i) {
        if (!mapped[i].isEmpty()) continue;
        const int64_t t = mainLines[i].timeMs;
        int64_t bestDelta = kMaxGapMs + 1;
        size_t bestIdx = transLines.size();
        for (size_t j = 0; j < transLines.size(); ++j) {
            if (used[j] || transLines[j].text.empty()) continue;
            const int64_t delta = std::llabs(transLines[j].timeMs - t);
            if (delta < bestDelta) {
                bestDelta = delta;
                bestIdx = j;
            }
        }
        if (bestIdx < transLines.size()) {
            mapped[i] = QString::fromStdString(transLines[bestIdx].text).trimmed();
            used[bestIdx] = true;
        }
    }
    return mapped;
}

double computeWordSweepRatio(const LrcLine& line,
                             const QString& text,
                             const QFontMetricsF& fm,
                             int64_t posMs) {
    if (line.words.empty() || text.isEmpty()) return -1.0;

    int64_t lastEnd = line.timeMs;
    for (const auto& w : line.words) {
        const int64_t end = w.startMs + std::max<int64_t>(0, w.durationMs);
        if (end > lastEnd) lastEnd = end;
    }
    if (line.words.front().startMs > posMs) return 0.0;
    if (posMs >= lastEnd) return 1.0;

    const int len = static_cast<int>(text.size());
    double charPos = static_cast<double>(len);
    for (const auto& w : line.words) {
        const int64_t wStart = w.startMs;
        const int64_t wDur = std::max<int64_t>(1, w.durationMs);
        const int64_t wEnd = wStart + wDur;
        if (posMs < wStart) {
            charPos = static_cast<double>(std::clamp(w.charStart, 0, len));
            break;
        }
        if (posMs <= wEnd) {
            const double frac = std::clamp(
                static_cast<double>(posMs - wStart) / static_cast<double>(wDur), 0.0, 1.0);
            const double s = static_cast<double>(std::clamp(w.charStart, 0, len));
            const double e = static_cast<double>(std::clamp(w.charEndExclusive, 0, len));
            charPos = s + (e - s) * frac;
            break;
        }
    }

    const double totalW = std::max(1.0, fm.horizontalAdvance(text));
    const int whole = std::clamp(static_cast<int>(std::floor(charPos)), 0, len);
    const double frac = charPos - static_cast<double>(whole);
    const double baseW = fm.horizontalAdvance(text.left(whole));
    double nextW = baseW;
    if (whole < len) {
        nextW = fm.horizontalAdvance(text.left(whole + 1));
    }
    const double px = baseW + (nextW - baseW) * frac;
    return std::clamp(px / totalW, 0.0, 1.0);
}

QColor vibrantOverlayAccent(const QColor& primary) {
    // Ensure high vibrancy against dark stroke outline on any wallpaper
    int h = 0, s = 0, l = 0, a = 255;
    primary.getHsl(&h, &s, &l, &a);
    if (l < 145) {
        return QColor::fromHsl(h, std::max(s, 140), 165, 255);
    }
    return primary;
}

void drawOutlinedText(QPainter& p,
                      const QString& text,
                      const QFont& font,
                      const QRectF& bounds,
                      double strokeWidth,
                      const QColor& baseFill,
                      const QColor& sweepFill,
                      double sweepRatio) {
    if (text.isEmpty() || bounds.width() <= 8.0) return;

    const QFontMetricsF fm(font);
    const QString drawn = fm.elidedText(text, Qt::ElideRight, bounds.width());
    const double textW = fm.horizontalAdvance(drawn);
    const double x = bounds.left() + std::max(0.0, (bounds.width() - textW) * 0.5);
    const double baselineY = bounds.top() + (bounds.height() - fm.height()) * 0.5 + fm.ascent();

    QPainterPath path;
    path.addText(QPointF(x, baselineY), font, drawn);

    // 1. Soft multi-pass drop shadow (legible on pure white & bright wallpapers)
    p.save();
    p.setPen(Qt::NoPen);
    p.translate(0.0, 2.4);
    p.setBrush(QColor(0, 0, 0, 95));
    p.drawPath(path);
    p.translate(0.0, -1.2);
    p.setBrush(QColor(0, 0, 0, 130));
    p.drawPath(path);
    p.restore();

    // 2. Crisp dark outline stroke
    p.save();
    QPen outlinePen(QColor(8, 12, 16, 224), strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(outlinePen);
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.restore();

    // 3. Base fill
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(baseFill);
    p.drawPath(path);
    p.restore();

    // 4. Optional smooth karaoke sweep fill
    if (sweepRatio >= 0.0 && sweepRatio <= 1.0 && sweepFill.isValid()) {
        const double sweepX = x + textW * sweepRatio;
        p.save();
        p.setClipRect(QRectF(x - 4.0, bounds.top() - 8.0,
                             std::max(0.0, sweepX - x + 4.0), bounds.height() + 16.0));
        p.setPen(Qt::NoPen);
        p.setBrush(sweepFill);
        p.drawPath(path);
        p.restore();
    }
}

} // namespace

// ---------------------------------------------------------------------------
// OverlayIconButton — crisp vector icon rendered on dark translucent hover pill
// ---------------------------------------------------------------------------
class DesktopLyricsWindow::OverlayIconButton : public QPushButton {
public:
    OverlayIconButton(ArrisIcon icon, ThemeManager* theme, int sizePx, QWidget* parent = nullptr)
        : QPushButton(parent), m_icon(icon), m_theme(theme), m_sizePx(sizePx) {
        setFixedSize(sizePx, sizePx);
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
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QColor accent = m_theme ? vibrantOverlayAccent(m_theme->palette().primary)
                                      : QColor(0x5E, 0xD4, 0xA8);
        if (m_active) {
            p.setPen(Qt::NoPen);
            p.setBrush(ThemeManager::withAlpha(accent, m_hovered ? 0.34 : 0.24));
            p.drawEllipse(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0));
        } else if (m_hovered) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 36));
            p.drawEllipse(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0));
        }

        const QColor fg = m_active ? accent
                                   : (m_hovered ? QColor(255, 255, 255, 250) : QColor(232, 238, 244, 224));
        const double edge = m_sizePx * 0.56;
        const QRectF iconRect((width() - edge) * 0.5, (height() - edge) * 0.5, edge, edge);
        ArrisIcons::draw(p, m_icon, iconRect, fg, 1.85);
    }

private:
    ArrisIcon m_icon;
    ThemeManager* m_theme = nullptr;
    int m_sizePx = 26;
    bool m_active = false;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// LockHandleWindow — independent non-pass-through unlock badge kept at the
// top-right corner of the lyrics window while locked.
// ---------------------------------------------------------------------------
class DesktopLyricsWindow::LockHandleWindow : public QWidget {
public:
    LockHandleWindow(DesktopLyricsWindow* owner, ThemeManager* theme)
        : QWidget(nullptr), m_owner(owner), m_theme(theme) {
        setObjectName(QStringLiteral("lyricsLockHandle"));
        setFixedSize(kLockHandleSizePx, kLockHandleSizePx);
        setWindowFlags(Qt::FramelessWindowHint |
                       Qt::WindowStaysOnTopHint |
                       Qt::Tool |
                       Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_QuitOnClose, false);
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setToolTip(QStringLiteral("桌面歌词已锁定穿透 — 点击解锁"));
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

    void configureLayerShell(QScreen* scr, int leftMargin, int topMargin) {
#ifdef ARRIS_HAS_LAYER_SHELL_QT
        if (!windowHandle()) {
            winId();
        }
        QWindow* wh = windowHandle();
        if (!wh) return;
        auto* layer = LayerShellQt::Window::get(wh);
        if (!layer) return;
        if (scr) {
            layer->setScreen(scr);
        }
        layer->setLayer(LayerShellQt::Window::LayerOverlay);
        layer->setScope(QStringLiteral("arris-lyrics-lock"));
        layer->setExclusiveZone(0);
        layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        layer->setActivateOnShow(false);
        layer->setCloseOnDismissed(false);
        layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                          LayerShellQt::Window::AnchorLeft);
        layer->setMargins(QMargins(leftMargin, topMargin, 0, 0));
        layer->setDesiredSize(size());
#else
        Q_UNUSED(scr);
        Q_UNUSED(leftMargin);
        Q_UNUSED(topMargin);
#endif
    }

    void ensureTopmostInteractive() {
#ifdef Q_OS_WIN
        if (!testAttribute(Qt::WA_WState_Created) && !windowHandle()) return;
        HWND hwnd = reinterpret_cast<HWND>(winId());
        if (!hwnd) return;
        LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        ex &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
        ex |= static_cast<LONG_PTR>(WS_EX_LAYERED);
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#endif
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; m_pressed = false; update(); }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            m_pressed = true;
            update();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            const bool trigger = m_pressed && rect().contains(event->position().toPoint());
            m_pressed = false;
            update();
            if (trigger && m_owner) {
                m_owner->requestUnlockFromHandle();
            }
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QColor accent = m_theme ? vibrantOverlayAccent(m_theme->palette().primary)
                                      : QColor(0x5E, 0xD4, 0xA8);
        const QRectF circle = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        if (m_hovered) {
            p.setPen(QPen(ThemeManager::withAlpha(accent, 0.72), 1.2));
            p.setBrush(QColor(15, 22, 26, 225));
        } else {
            p.setPen(QPen(QColor(255, 255, 255, 42), 1.0));
            p.setBrush(QColor(15, 22, 26, 130));
        }
        p.drawEllipse(circle);

        const QColor fg = m_hovered ? accent : ThemeManager::withAlpha(accent, 0.90);
        const double edge = kLockHandleSizePx * 0.52;
        const QRectF iconRect((width() - edge) * 0.5, (height() - edge) * 0.5, edge, edge);
        ArrisIcons::draw(p, m_hovered ? ArrisIcon::Unlock : ArrisIcon::Lock, iconRect, fg, 1.85);
    }

private:
    DesktopLyricsWindow* m_owner = nullptr;
    ThemeManager* m_theme = nullptr;
    bool m_hovered = false;
    bool m_pressed = false;
};

// ---------------------------------------------------------------------------
// DesktopLyricsWindow
// ---------------------------------------------------------------------------
DesktopLyricsWindow::DesktopLyricsWindow(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setWindowTitle(QStringLiteral("Arris 桌面歌词"));
    setMinimumWidth(kMinWidthPx);
    setMaximumWidth(kMaxWidthPx);
    setMouseTracking(true);

    applyInitialWindowFlags();

    m_animTimer = new QTimer(this);
    m_animTimer->setInterval(kAnimIntervalMs);
    m_animTimer->setTimerType(Qt::PreciseTimer);
    connect(m_animTimer, &QTimer::timeout, this, [this]() {
        if (!isVisible() || m_playbackState != PlaybackState::Playing || !activeLineHasWords()) {
            m_animTimer->stop();
            return;
        }
        update();
    });

    m_hoverLeaveTimer = new QTimer(this);
    m_hoverLeaveTimer->setSingleShot(true);
    m_hoverLeaveTimer->setInterval(180);
    connect(m_hoverLeaveTimer, &QTimer::timeout, this, [this]() {
        const bool outside = isWaylandLayerShell()
                                 ? !underMouse()
                                 : !rect().contains(mapFromGlobal(QCursor::pos()));
        if (outside) {
            m_hovered = false;
            updateToolbarVisibility();
            update();
        }
    });

    m_persistTimer = new QTimer(this);
    m_persistTimer->setSingleShot(true);
    m_persistTimer->setInterval(300);
    connect(m_persistTimer, &QTimer::timeout, this, [this]() {
        persistGeometryNow();
    });

    m_dragCommitTimer = new QTimer(this);
    m_dragCommitTimer->setSingleShot(true);
    m_dragCommitTimer->setInterval(24);
    connect(m_dragCommitTimer, &QTimer::timeout, this, [this]() {
        m_layerDragCommitPending = false;
    });

    buildToolbar();
    m_lockHandle = new LockHandleWindow(this, m_theme);
    resize(kDefaultWidthPx, 128);
    updateWindowHeight();
    updateToolbarStyles();
    updateToolbarVisibility();

    if (qApp) {
        connect(qApp, &QGuiApplication::primaryScreenChanged, this, [this](QScreen*) {
            if (m_hasExplicitGeometry) {
                applyPlacementFromRatios();
            }
        });
    }

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            updateToolbarStyles();
            update();
        });
    }
}

DesktopLyricsWindow::~DesktopLyricsWindow() {
    if (m_screenGeomConn) {
        QObject::disconnect(m_screenGeomConn);
    }
    if (m_lockHandle) {
        m_lockHandle->hide();
        delete m_lockHandle;
    }
}

bool DesktopLyricsWindow::isWaylandLayerShell() const noexcept {
#ifdef ARRIS_HAS_LAYER_SHELL_QT
    return QGuiApplication::platformName().contains(QStringLiteral("wayland"), Qt::CaseInsensitive);
#else
    return false;
#endif
}

QScreen* DesktopLyricsWindow::resolveTargetScreen(const QString& screenName, const QPoint& fallbackPoint) const {
    if (!screenName.isEmpty()) {
        for (QScreen* scr : QGuiApplication::screens()) {
            if (scr && scr->name() == screenName) {
                return scr;
            }
        }
    }
    if (!fallbackPoint.isNull()) {
        if (QScreen* at = QGuiApplication::screenAt(fallbackPoint)) {
            return at;
        }
    }
    return QGuiApplication::primaryScreen();
}

void DesktopLyricsWindow::connectScreenSignals(QScreen* scr) {
    if (m_connectedScreen == scr) return;
    if (m_screenGeomConn) {
        QObject::disconnect(m_screenGeomConn);
        m_screenGeomConn = {};
    }
    m_connectedScreen = scr;
    if (scr) {
        m_screenGeomConn = connect(scr, &QScreen::availableGeometryChanged, this, [this](const QRect&) {
            if (m_hasExplicitGeometry && !m_dragging && !m_resizingLeft && !m_resizingRight) {
                applyPlacementFromRatios();
            }
        });
    }
}

void DesktopLyricsWindow::configureWaylandLayerShell(QScreen* scr) {
#ifdef ARRIS_HAS_LAYER_SHELL_QT
    if (!isWaylandLayerShell()) return;
    if (!windowHandle()) {
        winId();
    }
    QWindow* wh = windowHandle();
    if (!wh) return;
    auto* layer = LayerShellQt::Window::get(wh);
    if (!layer) return;

    if (scr) {
        layer->setScreen(scr);
    }
    layer->setLayer(LayerShellQt::Window::LayerTop);
    layer->setScope(QStringLiteral("arris-lyrics"));
    layer->setExclusiveZone(0);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer->setActivateOnShow(false);
    layer->setCloseOnDismissed(false);
    layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                      LayerShellQt::Window::AnchorLeft);
    layer->setMargins(QMargins(m_layerMarginLeft, m_layerMarginTop, 0, 0));
    layer->setDesiredSize(size());
#else
    Q_UNUSED(scr);
#endif
}

void DesktopLyricsWindow::updateWaylandMargins(QScreen* scr) {
#ifdef ARRIS_HAS_LAYER_SHELL_QT
    if (!isWaylandLayerShell()) return;
    QWindow* wh = windowHandle();
    if (!wh) return;
    auto* layer = LayerShellQt::Window::get(wh);
    if (!layer) return;
    if (scr) {
        layer->setScreen(scr);
    }
    layer->setMargins(QMargins(m_layerMarginLeft, m_layerMarginTop, 0, 0));
    layer->setDesiredSize(size());
    syncLockHandle();
#else
    Q_UNUSED(scr);
#endif
}

void DesktopLyricsWindow::applyInitialWindowFlags() {
    const Qt::WindowFlags flags = Qt::FramelessWindowHint |
                                  Qt::WindowStaysOnTopHint |
                                  Qt::Tool |
                                  Qt::WindowDoesNotAcceptFocus;
    m_suppressPersist = true;
    setWindowFlags(flags);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_QuitOnClose, false);
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    if (isWaylandLayerShell()) {
        configureWaylandLayerShell(resolveTargetScreen(m_screenName));
    }
    m_suppressPersist = false;
}

void DesktopLyricsWindow::applyInputPassThrough(bool locked) {
    setAttribute(Qt::WA_TransparentForMouseEvents, locked);
    if (QWindow* wh = windowHandle()) {
        wh->setFlag(Qt::WindowTransparentForInput, locked);
    }
#ifdef Q_OS_WIN
    if (testAttribute(Qt::WA_WState_Created) || windowHandle() != nullptr) {
        HWND hwnd = reinterpret_cast<HWND>(winId());
        if (hwnd) {
            LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (locked) {
                ex |= static_cast<LONG_PTR>(WS_EX_TRANSPARENT | WS_EX_LAYERED);
            } else {
                ex &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
                ex |= static_cast<LONG_PTR>(WS_EX_LAYERED);
            }
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }
#endif
}

QWidget* DesktopLyricsWindow::lockHandleWidget() const noexcept {
    return m_lockHandle.data();
}

QPoint DesktopLyricsWindow::lockHandleOffset() const noexcept {
    const int barW = std::max(280, width() - 32);
    const int barRight = (width() - barW) / 2 + barW;
    const int centerX = barRight - 26 - 4 - 13; // exact center of m_lockBtn
    const int centerY = 4 + kToolbarHeightPx / 2;
    return QPoint(std::max(0, centerX - kLockHandleSizePx / 2),
                  std::max(0, centerY - kLockHandleSizePx / 2));
}

void DesktopLyricsWindow::syncLockHandle() {
    if (!m_lockHandle) return;
    if (!m_locked || !isVisible()) {
        if (m_lockHandle->isVisible()) {
            m_lockHandle->hide();
        }
        return;
    }

    const QPoint offset = lockHandleOffset();
    if (isWaylandLayerShell()) {
        m_lockHandle->configureLayerShell(resolveTargetScreen(m_screenName),
                                          m_layerMarginLeft + offset.x(),
                                          m_layerMarginTop + offset.y());
        m_lockHandle->show();
        m_lockHandle->raise();
        m_lockHandle->update();
    } else {
        m_lockHandle->move(x() + offset.x(), y() + offset.y());
        m_lockHandle->show();
        m_lockHandle->raise();
        m_lockHandle->ensureTopmostInteractive();
        m_lockHandle->update();
    }
}

void DesktopLyricsWindow::requestUnlockFromHandle() {
    QMetaObject::invokeMethod(this, [this]() {
        if (!m_locked) return;
        setLocked(false);
        emit lockToggled(false);
        if (!isWaylandLayerShell() && rect().contains(mapFromGlobal(QCursor::pos()))) {
            m_hovered = true;
            updateToolbarVisibility();
            update();
        }
    }, Qt::QueuedConnection);
}

void DesktopLyricsWindow::buildToolbar() {
    m_toolbar = new QWidget(this);
    m_toolbar->setObjectName(QStringLiteral("lyricsToolbar"));
    m_toolbar->setAttribute(Qt::WA_TranslucentBackground);
    auto* lay = new QHBoxLayout(m_toolbar);
    lay->setContentsMargins(0, 2, 0, 2);
    lay->setSpacing(0);

    // Left wing (typography & lyrics options)
    auto* leftLay = new QHBoxLayout();
    leftLay->setContentsMargins(0, 0, 0, 0);
    leftLay->setSpacing(4);

    // Center wing (3 core playback controls, mathematically dead-center)
    auto* centerLay = new QHBoxLayout();
    centerLay->setContentsMargins(0, 0, 0, 0);
    centerLay->setSpacing(6);

    // Right wing (window lock & close controls)
    auto* rightLay = new QHBoxLayout();
    rightLay->setContentsMargins(0, 0, 0, 0);
    rightLay->setSpacing(4);

    m_prevBtn = new OverlayIconButton(ArrisIcon::Previous, m_theme, 26, m_toolbar);
    m_prevBtn->setObjectName(QStringLiteral("lyricsPrevBtn"));
    m_prevBtn->setToolTip(QStringLiteral("上一首"));
    connect(m_prevBtn, &QPushButton::clicked, this, &DesktopLyricsWindow::previousRequested);

    m_playPauseBtn = new OverlayIconButton(ArrisIcon::Play, m_theme, 30, m_toolbar);
    m_playPauseBtn->setObjectName(QStringLiteral("lyricsPlayPauseBtn"));
    m_playPauseBtn->setToolTip(QStringLiteral("播放 / 暂停"));
    connect(m_playPauseBtn, &QPushButton::clicked, this, &DesktopLyricsWindow::togglePlayPauseRequested);

    m_nextBtn = new OverlayIconButton(ArrisIcon::Next, m_theme, 26, m_toolbar);
    m_nextBtn->setObjectName(QStringLiteral("lyricsNextBtn"));
    m_nextBtn->setToolTip(QStringLiteral("下一首"));
    connect(m_nextBtn, &QPushButton::clicked, this, &DesktopLyricsWindow::nextRequested);

    auto makeTextBtn = [this](const QString& text, const QString& tip, int w, const char* objName) {
        auto* btn = new QPushButton(text, m_toolbar);
        btn->setObjectName(QString::fromLatin1(objName));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setFixedSize(w, 24);
        btn->setToolTip(tip);
        return btn;
    };

    m_fontDownBtn = makeTextBtn(QStringLiteral("A−"), QStringLiteral("缩小字号"), 28, "lyricsFontDownBtn");
    m_fontUpBtn = makeTextBtn(QStringLiteral("A+"), QStringLiteral("放大字号"), 28, "lyricsFontUpBtn");
    m_transBtn = makeTextBtn(QStringLiteral("译"), QStringLiteral("显示/隐藏翻译"), 26, "lyricsTransBtn");

    connect(m_fontDownBtn, &QPushButton::clicked, this, [this]() {
        const int next = std::clamp(m_fontSizePx - kFontStepPx, kMinFontPx, kMaxFontPx);
        if (next != m_fontSizePx) {
            setFontSizePx(next);
            emit fontSizeChanged(m_fontSizePx);
        }
    });
    connect(m_fontUpBtn, &QPushButton::clicked, this, [this]() {
        const int next = std::clamp(m_fontSizePx + kFontStepPx, kMinFontPx, kMaxFontPx);
        if (next != m_fontSizePx) {
            setFontSizePx(next);
            emit fontSizeChanged(m_fontSizePx);
        }
    });
    connect(m_transBtn, &QPushButton::clicked, this, [this]() {
        setShowTranslation(!m_showTranslation);
        emit showTranslationChanged(m_showTranslation);
    });

    m_lockBtn = new OverlayIconButton(ArrisIcon::Lock, m_theme, 26, m_toolbar);
    m_lockBtn->setObjectName(QStringLiteral("lyricsLockBtn"));
    m_lockBtn->setToolTip(QStringLiteral("锁定桌面歌词（保留右上角解锁图标）"));
    connect(m_lockBtn, &QPushButton::clicked, this, [this]() {
        setLocked(!m_locked);
        emit lockToggled(m_locked);
    });

    m_closeBtn = new OverlayIconButton(ArrisIcon::Close, m_theme, 26, m_toolbar);
    m_closeBtn->setObjectName(QStringLiteral("lyricsCloseBtn"));
    m_closeBtn->setToolTip(QStringLiteral("关闭桌面歌词"));
    connect(m_closeBtn, &QPushButton::clicked, this, [this]() {
        persistGeometryNow();
        hide();
        emit closedByUser();
    });

    leftLay->addWidget(m_fontDownBtn);
    leftLay->addWidget(m_fontUpBtn);
    leftLay->addWidget(m_transBtn);
    leftLay->addStretch(1);

    centerLay->addWidget(m_prevBtn);
    centerLay->addWidget(m_playPauseBtn);
    centerLay->addWidget(m_nextBtn);

    rightLay->addStretch(1);
    rightLay->addWidget(m_lockBtn);
    rightLay->addWidget(m_closeBtn);

    lay->addLayout(leftLay, 1);
    lay->addLayout(centerLay, 0);
    lay->addLayout(rightLay, 1);

    m_toolbar->setFixedHeight(kToolbarHeightPx);
}

void DesktopLyricsWindow::updateToolbarStyles() {
    const QColor accent = m_theme ? vibrantOverlayAccent(m_theme->palette().primary)
                                  : QColor(0x5E, 0xD4, 0xA8);

    auto styleTextBtn = [&accent](QPushButton* btn, bool active) {
        if (!btn) return;
        const QString bg = active ? ThemeManager::withAlpha(accent, 0.24).name(QColor::HexArgb)
                                  : QStringLiteral("transparent");
        const QString fg = active ? accent.name() : QStringLiteral("#E8EEF4");
        const QString hoverBg = active ? ThemeManager::withAlpha(accent, 0.34).name(QColor::HexArgb)
                                       : QStringLiteral("rgba(255, 255, 255, 36)");
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 10px;"
            " font-size: 12px; font-weight: %3; padding: 0px; outline: none; }"
            "QPushButton:hover { background: %4; color: #FFFFFF; }"
            "QPushButton:disabled { color: rgba(232, 238, 244, 90); background: transparent; }")
            .arg(bg, fg, active ? QStringLiteral("700") : QStringLiteral("500"), hoverBg));
    };

    styleTextBtn(m_fontDownBtn, false);
    styleTextBtn(m_fontUpBtn, false);
    styleTextBtn(m_transBtn, m_showTranslation);

    if (m_fontDownBtn) m_fontDownBtn->setEnabled(m_fontSizePx > kMinFontPx);
    if (m_fontUpBtn) m_fontUpBtn->setEnabled(m_fontSizePx < kMaxFontPx);
}

void DesktopLyricsWindow::updateToolbarVisibility() {
    if (!m_toolbar) return;
    const bool showBar = m_hovered && !m_locked;
    m_toolbar->setVisible(showBar);
    if (showBar) {
        const int barW = std::max(280, width() - 32);
        m_toolbar->setGeometry((width() - barW) / 2, 4, barW, kToolbarHeightPx);
        m_toolbar->raise();
    }
}

void DesktopLyricsWindow::updateWindowHeight() {
    ensurePolished();
    QFont mainFont = font();
    mainFont.setPixelSize(m_fontSizePx);
    mainFont.setWeight(QFont::Bold);
    const int mainH = QFontMetrics(mainFont).height() + 14;

    QFont transFont = font();
    transFont.setPixelSize(std::clamp(m_fontSizePx * 60 / 100, 13, 24));
    transFont.setWeight(QFont::Medium);
    const int transH = m_showTranslation ? (QFontMetrics(transFont).height() + 10) : 0;

    const int desiredH = kToolbarHeightPx + 10 + mainH + transH + 14;
    if (height() != desiredH) {
        m_suppressPersist = true;
        setFixedHeight(desiredH);
        m_suppressPersist = false;
        if (isWaylandLayerShell() && m_hasExplicitGeometry) {
            if (QScreen* scr = resolveTargetScreen(m_screenName)) {
                const QRect avail = scr->availableGeometry();
                const int maxDy = std::max(0, avail.height() - height());
                m_layerMarginTop = std::clamp(
                    static_cast<int>(std::lround(std::clamp(m_ratioY, 0.0, 1.0) * maxDy)), 0, maxDy);
                updateWaylandMargins(scr);
            }
        }
    }
}

void DesktopLyricsWindow::setSong(const std::optional<SongItem>& song) {
    m_song = song;
    update();
}

void DesktopLyricsWindow::setLyricBundle(const LyricBundle& bundle) {
    m_bundle = bundle;
    m_lineStarts = LyricClock::lineStarts(m_bundle.lines, true);
    m_mappedTranslations = mapTranslations(m_bundle.lines, m_bundle.translations);
    m_activeLine = LyricClock::currentLineIndex(m_posMs, m_lineStarts);
    m_hasActivePosAdvance = false;
    updateAnimTimerState();
    update();
}

void DesktopLyricsWindow::setPositionMs(int64_t posMs) {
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
    }
    updateAnimTimerState();
    if (lineChanged || activeLineHasWords()) {
        update();
    }
}

void DesktopLyricsWindow::setPlaybackState(PlaybackState state) {
    if (m_playbackState == state) return;
    m_playbackState = state;
    if (m_playPauseBtn) {
        m_playPauseBtn->setIconGlyph(state == PlaybackState::Playing ? ArrisIcon::Pause : ArrisIcon::Play);
    }
    if (state != PlaybackState::Playing) {
        m_hasActivePosAdvance = false;
        m_posClock.invalidate();
        m_animTimer->stop();
        update();
    } else {
        updateAnimTimerState();
    }
}

void DesktopLyricsWindow::setLocked(bool locked) {
    m_dragging = false;
    m_resizingLeft = false;
    m_resizingRight = false;
    m_layerDragCommitPending = false;
    if (m_dragCommitTimer) m_dragCommitTimer->stop();

    const bool changed = (m_locked != locked);
    m_locked = locked;
    if (m_locked) {
        m_hovered = false;
        if (m_hoverLeaveTimer) m_hoverLeaveTimer->stop();
    } else {
        setCursor(Qt::OpenHandCursor);
    }
    if (m_lockBtn) {
        m_lockBtn->setIconGlyph(m_locked ? ArrisIcon::Unlock : ArrisIcon::Lock);
        m_lockBtn->setActive(m_locked);
    }
    applyInputPassThrough(m_locked);
    updateToolbarVisibility();
    syncLockHandle();
    if (changed) {
        update();
    }
}

void DesktopLyricsWindow::setFontSizePx(int px) {
    const int clamped = std::clamp(px, kMinFontPx, kMaxFontPx);
    if (m_fontSizePx == clamped) return;
    m_fontSizePx = clamped;
    updateWindowHeight();
    updateToolbarStyles();
    update();
}

void DesktopLyricsWindow::setShowTranslation(bool show) {
    if (m_showTranslation == show) return;
    m_showTranslation = show;
    updateWindowHeight();
    updateToolbarStyles();
    update();
}

void DesktopLyricsWindow::restoreGeometryOrCenter(int xPos, int yPos, int w) {
    restorePlacementOrDefault(-1.0, -1.0, xPos, yPos, w, {});
}

void DesktopLyricsWindow::restorePlacementOrDefault(double ratioX,
                                                    double ratioY,
                                                    int fallbackX,
                                                    int fallbackY,
                                                    int w,
                                                    const QString& screenName) {
    m_desiredWidth = (w > 0) ? std::clamp(w, kMinWidthPx, kMaxWidthPx) : kDefaultWidthPx;
    m_screenName = screenName.trimmed();

    const bool hasRatios = std::isfinite(ratioX) && std::isfinite(ratioY) &&
                           ratioX >= 0.0 && ratioY >= 0.0;
    const bool hasFallbackPos = (fallbackX != INT_MIN && fallbackY != INT_MIN &&
                                 !(fallbackX == -1 && fallbackY == -1) &&
                                 fallbackX > -10000 && fallbackY > -10000);

    if (hasRatios) {
        m_ratioX = std::clamp(ratioX, 0.0, 1.0);
        m_ratioY = std::clamp(ratioY, 0.0, 1.0);
    } else if (hasFallbackPos) {
        const QPoint targetCenter(fallbackX + m_desiredWidth / 2, fallbackY + height() / 2);
        QScreen* scr = resolveTargetScreen(m_screenName, targetCenter);
        if (scr) {
            if (m_screenName.isEmpty()) m_screenName = scr->name();
            const QRect avail = scr->availableGeometry();
            const int maxAllowedW = std::max(kMinWidthPx, std::min(kMaxWidthPx, avail.width() - 32));
            const int clampedW = std::clamp(m_desiredWidth, kMinWidthPx, maxAllowedW);
            const int maxDx = std::max(0, avail.width() - clampedW);
            const int maxDy = std::max(0, avail.height() - height());
            m_ratioX = (maxDx > 0)
                ? std::clamp(static_cast<double>(fallbackX - avail.left()) / static_cast<double>(maxDx), 0.0, 1.0)
                : kDefaultRatioX;
            m_ratioY = (maxDy > 0)
                ? std::clamp(static_cast<double>(fallbackY - avail.top()) / static_cast<double>(maxDy), 0.0, 1.0)
                : kDefaultRatioY;
        } else {
            m_ratioX = kDefaultRatioX;
            m_ratioY = kDefaultRatioY;
        }
    } else {
        m_ratioX = kDefaultRatioX;
        m_ratioY = kDefaultRatioY;
    }

    applyPlacementFromRatios();
}

void DesktopLyricsWindow::applyPlacementFromRatios() {
    m_suppressPersist = true;
    QScreen* scr = resolveTargetScreen(m_screenName);
    connectScreenSignals(scr);

    if (scr) {
        const QRect avail = scr->availableGeometry();
        const int maxAllowedW = std::max(kMinWidthPx, std::min(kMaxWidthPx, avail.width() - 32));
        const int targetW = std::clamp(m_desiredWidth, kMinWidthPx, maxAllowedW);
        if (width() != targetW) {
            resize(targetW, height());
        }
        updateWindowHeight();

        const int maxDx = std::max(0, avail.width() - width());
        const int maxDy = std::max(0, avail.height() - height());
        const int relX = static_cast<int>(std::lround(std::clamp(m_ratioX, 0.0, 1.0) * maxDx));
        const int relY = static_cast<int>(std::lround(std::clamp(m_ratioY, 0.0, 1.0) * maxDy));
        m_layerMarginLeft = relX;
        m_layerMarginTop = relY;

        move(avail.left() + relX, avail.top() + relY);
        if (isWaylandLayerShell()) {
            configureWaylandLayerShell(scr);
        }
    } else {
        if (width() != m_desiredWidth) {
            resize(m_desiredWidth, height());
        }
        updateWindowHeight();
    }

    m_hasExplicitGeometry = true;
    m_suppressPersist = false;
    syncLockHandle();
}

void DesktopLyricsWindow::syncRatiosFromCurrentPosition() {
    QScreen* scr = resolveTargetScreen(m_screenName, isWaylandLayerShell() ? QPoint{} : geometry().center());
    if (!scr) return;
    if (m_screenName.isEmpty() || !isWaylandLayerShell()) {
        m_screenName = scr->name();
    }
    const QRect avail = scr->availableGeometry();
    const int maxDx = std::max(0, avail.width() - width());
    const int maxDy = std::max(0, avail.height() - height());
    const int relX = isWaylandLayerShell() ? m_layerMarginLeft : (x() - avail.left());
    const int relY = isWaylandLayerShell() ? m_layerMarginTop : (y() - avail.top());
    if (maxDx > 0) {
        m_ratioX = std::clamp(static_cast<double>(relX) / static_cast<double>(maxDx), 0.0, 1.0);
    }
    if (maxDy > 0) {
        m_ratioY = std::clamp(static_cast<double>(relY) / static_cast<double>(maxDy), 0.0, 1.0);
    }
    m_desiredWidth = width();
}

void DesktopLyricsWindow::persistGeometryNow() {
    if (m_persistTimer) m_persistTimer->stop();
    if (m_suppressPersist) return;
    const bool isWayland = QGuiApplication::platformName().contains(QStringLiteral("wayland"), Qt::CaseInsensitive);
    if (isWayland && !m_hasExplicitGeometry && !isWaylandLayerShell() && pos() == QPoint(0, 0)) {
        return;
    }

    syncRatiosFromCurrentPosition();

    int px = x();
    int py = y();
    if (isWaylandLayerShell()) {
        if (QScreen* scr = resolveTargetScreen(m_screenName)) {
            const QRect avail = scr->availableGeometry();
            px = avail.left() + m_layerMarginLeft;
            py = avail.top() + m_layerMarginTop;
        }
    }
    emit geometryPersisted(px, py, width());
    emit placementPersisted(m_ratioX, m_ratioY, px, py, width(), m_screenName);
}

void DesktopLyricsWindow::resetPosition() {
    const bool wasVisible = isVisible();
    if (m_persistTimer) m_persistTimer->stop();
    if (wasVisible && !isWaylandLayerShell()) {
        m_suppressPersist = true;
        hide();
        m_suppressPersist = false;
    }
    m_ratioX = kDefaultRatioX;
    m_ratioY = kDefaultRatioY;
    m_desiredWidth = kDefaultWidthPx;
    m_screenName.clear();
    applyPlacementFromRatios();
    if (wasVisible) {
        show();
        raise();
        syncLockHandle();
        update();
    }
    persistGeometryNow();
}

int64_t DesktopLyricsWindow::currentDisplayPosMs() const noexcept {
    if (m_playbackState == PlaybackState::Playing &&
        m_hasActivePosAdvance && m_posClock.isValid()) {
        const int64_t elapsed = m_posClock.elapsed();
        if (elapsed > 0 && elapsed < kPosAdvanceStaleMs) {
            return LyricClock::extrapolate(m_posMs, elapsed, 1.0);
        }
    }
    return m_posMs;
}

bool DesktopLyricsWindow::activeLineHasWords() const noexcept {
    if (m_activeLine < 0 || m_activeLine >= static_cast<int>(m_bundle.lines.size())) {
        return false;
    }
    return !m_bundle.lines[static_cast<size_t>(m_activeLine)].words.empty();
}

void DesktopLyricsWindow::updateAnimTimerState() {
    if (!isVisible() || m_playbackState != PlaybackState::Playing || !activeLineHasWords()) {
        m_animTimer->stop();
        return;
    }
    if (!m_animTimer->isActive()) {
        m_animTimer->start();
    }
}

void DesktopLyricsWindow::schedulePersistGeometry() {
    if (m_suppressPersist || !isVisible()) return;
    if (m_persistTimer) {
        m_persistTimer->start();
    }
}

QString DesktopLyricsWindow::fallbackText() const {
    if (!m_song.has_value()) {
        return QStringLiteral("Arris 桌面歌词");
    }
    const QString title = m_song->nameQ().trimmed();
    const QString artist = m_song->artistDisplay().trimmed();
    if (!title.isEmpty() && !artist.isEmpty()) {
        return QStringLiteral("%1 — %2").arg(title, artist);
    }
    if (!title.isEmpty()) return title;
    return QStringLiteral("Arris 桌面歌词");
}

void DesktopLyricsWindow::enterEvent(QEnterEvent* event) {
    if (!m_locked) {
        m_hoverLeaveTimer->stop();
        m_hovered = true;
        updateToolbarVisibility();
        update();
    }
    QWidget::enterEvent(event);
}

void DesktopLyricsWindow::leaveEvent(QEvent* event) {
    if (!m_dragging && !m_resizingLeft && !m_resizingRight) {
        m_hoverLeaveTimer->start();
    }
    QWidget::leaveEvent(event);
}

void DesktopLyricsWindow::mousePressEvent(QMouseEvent* event) {
    if (m_locked || event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    const int px = static_cast<int>(event->position().x());
    if (px <= kResizeMarginPx) {
        m_resizingLeft = true;
        m_dragStartLocal = event->position().toPoint();
        m_resizeStartGlobal = event->globalPosition().toPoint();
        m_resizeStartGeom = geometry();
        m_layerDragCommitPending = false;
        event->accept();
        return;
    }
    if (px >= width() - kResizeMarginPx) {
        m_resizingRight = true;
        m_dragStartLocal = event->position().toPoint();
        m_resizeStartGlobal = event->globalPosition().toPoint();
        m_resizeStartGeom = geometry();
        m_layerDragCommitPending = false;
        event->accept();
        return;
    }

    if (isWaylandLayerShell()) {
        m_dragging = true;
        m_dragStartLocal = event->position().toPoint();
        m_layerDragCommitPending = false;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

#ifndef Q_OS_WIN
    if (QWindow* wh = windowHandle()) {
        if (wh->startSystemMove()) {
            event->accept();
            return;
        }
    }
#endif

    m_dragging = true;
    m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
    setCursor(Qt::ClosedHandCursor);
    event->accept();
}

void DesktopLyricsWindow::mouseMoveEvent(QMouseEvent* event) {
    if (m_locked) {
        QWidget::mouseMoveEvent(event);
        return;
    }

    if (m_resizingLeft || m_resizingRight) {
        if (isWaylandLayerShell()) {
            if (m_layerDragCommitPending) {
                event->accept();
                return;
            }
            const int curLocalX = static_cast<int>(event->position().x());
            QScreen* scr = resolveTargetScreen(m_screenName);
            const QRect avail = scr ? scr->availableGeometry() : QRect(0, 0, 1920, 1080);
            const int maxAllowedW = std::max(kMinWidthPx, std::min(kMaxWidthPx, avail.width() - 32));
            if (m_resizingRight) {
                const int newW = std::clamp(curLocalX + (width() - m_dragStartLocal.x()), kMinWidthPx, maxAllowedW);
                if (newW != width()) {
                    m_suppressPersist = true;
                    resize(newW, height());
                    m_suppressPersist = false;
                    m_desiredWidth = newW;
                    const int maxDx = std::max(0, avail.width() - width());
                    m_layerMarginLeft = std::clamp(m_layerMarginLeft, 0, maxDx);
                    if (maxDx > 0) m_ratioX = static_cast<double>(m_layerMarginLeft) / static_cast<double>(maxDx);
                    updateWaylandMargins(scr);
                    m_layerDragCommitPending = true;
                    if (m_dragCommitTimer) m_dragCommitTimer->start();
                    update();
                }
            } else {
                const int deltaX = curLocalX - m_dragStartLocal.x();
                const int newW = std::clamp(width() - deltaX, kMinWidthPx, maxAllowedW);
                const int actualDx = width() - newW;
                if (actualDx != 0) {
                    m_suppressPersist = true;
                    resize(newW, height());
                    m_suppressPersist = false;
                    m_desiredWidth = newW;
                    const int maxDx = std::max(0, avail.width() - width());
                    m_layerMarginLeft = std::clamp(m_layerMarginLeft + actualDx, 0, maxDx);
                    if (maxDx > 0) m_ratioX = static_cast<double>(m_layerMarginLeft) / static_cast<double>(maxDx);
                    updateWaylandMargins(scr);
                    m_layerDragCommitPending = true;
                    if (m_dragCommitTimer) m_dragCommitTimer->start();
                    update();
                }
            }
            event->accept();
            return;
        }

        const int dx = event->globalPosition().toPoint().x() - m_resizeStartGlobal.x();
        if (m_resizingRight) {
            const int newW = std::clamp(m_resizeStartGeom.width() + dx, kMinWidthPx, kMaxWidthPx);
            resize(newW, height());
        } else {
            const int newW = std::clamp(m_resizeStartGeom.width() - dx, kMinWidthPx, kMaxWidthPx);
            const int newX = m_resizeStartGeom.right() - newW + 1;
            setGeometry(newX, m_resizeStartGeom.y(), newW, height());
        }
        event->accept();
        return;
    }

    if (m_dragging) {
        if (isWaylandLayerShell()) {
            if (m_layerDragCommitPending) {
                event->accept();
                return;
            }
            const QPoint delta = event->position().toPoint() - m_dragStartLocal;
            if (!delta.isNull()) {
                QScreen* scr = resolveTargetScreen(m_screenName);
                if (scr) {
                    const QRect avail = scr->availableGeometry();
                    const int maxDx = std::max(0, avail.width() - width());
                    const int maxDy = std::max(0, avail.height() - height());
                    const int nextL = std::clamp(m_layerMarginLeft + delta.x(), 0, maxDx);
                    const int nextT = std::clamp(m_layerMarginTop + delta.y(), 0, maxDy);
                    if (nextL != m_layerMarginLeft || nextT != m_layerMarginTop) {
                        m_layerMarginLeft = nextL;
                        m_layerMarginTop = nextT;
                        if (maxDx > 0) m_ratioX = static_cast<double>(m_layerMarginLeft) / static_cast<double>(maxDx);
                        if (maxDy > 0) m_ratioY = static_cast<double>(m_layerMarginTop) / static_cast<double>(maxDy);
                        updateWaylandMargins(scr);
                        m_layerDragCommitPending = true;
                        if (m_dragCommitTimer) m_dragCommitTimer->start();
                        update();
                    }
                }
            }
            event->accept();
            return;
        }

        move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }

    const int px = static_cast<int>(event->position().x());
    if (px <= kResizeMarginPx || px >= width() - kResizeMarginPx) {
        setCursor(Qt::SizeHorCursor);
    } else {
        setCursor(Qt::OpenHandCursor);
    }
    QWidget::mouseMoveEvent(event);
}

void DesktopLyricsWindow::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && (m_dragging || m_resizingLeft || m_resizingRight)) {
        m_dragging = false;
        m_resizingLeft = false;
        m_resizingRight = false;
        m_layerDragCommitPending = false;
        if (m_dragCommitTimer) m_dragCommitTimer->stop();
        setCursor(Qt::OpenHandCursor);
        m_hasExplicitGeometry = true;
        persistGeometryNow();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void DesktopLyricsWindow::moveEvent(QMoveEvent* event) {
    QWidget::moveEvent(event);
    if (!m_suppressPersist && !isWaylandLayerShell()) {
        m_hasExplicitGeometry = true;
    }
    syncLockHandle();
    schedulePersistGeometry();
}

void DesktopLyricsWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateToolbarVisibility();
    if (!m_suppressPersist && isWaylandLayerShell() && m_hasExplicitGeometry && !m_resizingLeft && !m_resizingRight) {
        if (QScreen* scr = resolveTargetScreen(m_screenName)) {
            const QRect avail = scr->availableGeometry();
            const int maxDx = std::max(0, avail.width() - width());
            m_layerMarginLeft = std::clamp(m_layerMarginLeft, 0, maxDx);
            updateWaylandMargins(scr);
        }
    }
    syncLockHandle();
    schedulePersistGeometry();
}

void DesktopLyricsWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (isWaylandLayerShell()) {
        if (!m_hasExplicitGeometry) {
            applyPlacementFromRatios();
        } else {
            configureWaylandLayerShell(resolveTargetScreen(m_screenName));
        }
    }
    applyInputPassThrough(m_locked);
    syncLockHandle();
    if (m_locked) {
        QTimer::singleShot(0, this, &DesktopLyricsWindow::syncLockHandle);
    }
    updateAnimTimerState();
}

void DesktopLyricsWindow::hideEvent(QHideEvent* event) {
    if (m_persistTimer && m_persistTimer->isActive()) {
        persistGeometryNow();
    }
    if (m_lockHandle && m_lockHandle->isVisible()) {
        m_lockHandle->hide();
    }
    QWidget::hideEvent(event);
    m_animTimer->stop();
    m_hovered = false;
    updateToolbarVisibility();
}

void DesktopLyricsWindow::closeEvent(QCloseEvent* event) {
    if (m_lockHandle) {
        m_lockHandle->hide();
        m_lockHandle->close();
    }
    QWidget::closeEvent(event);
}

void DesktopLyricsWindow::paintEvent(QPaintEvent*) {
    if (m_layerDragCommitPending) {
        m_layerDragCommitPending = false;
        if (m_dragCommitTimer) m_dragCommitTimer->stop();
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    // Translucent pill backdrop when hovered & unlocked; on Windows keep alpha=1
    // inside the unlocked box so DWM layered-window hit-testing stays active.
    if (m_hovered && !m_locked) {
        const QRectF pillRect = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
        p.setPen(QPen(QColor(255, 255, 255, 24), 1.0));
        p.setBrush(QColor(15, 22, 26, 184));
        p.drawRoundedRect(pillRect, 18.0, 18.0);
    }
#ifdef Q_OS_WIN
    else if (!m_locked) {
        const QRectF hitRect = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 1));
        p.drawRoundedRect(hitRect, 18.0, 18.0);
    }
#endif

    const QColor accent = m_theme ? vibrantOverlayAccent(m_theme->palette().primary)
                                  : QColor(0x5E, 0xD4, 0xA8);

    QFont mainFont = font();
    mainFont.setPixelSize(m_fontSizePx);
    mainFont.setWeight(QFont::Bold);
    const QFontMetricsF mainFm(mainFont);

    QString mainText;
    QString transText;
    double sweepRatio = -1.0;

    if (m_activeLine >= 0 && m_activeLine < static_cast<int>(m_bundle.lines.size())) {
        const LrcLine& line = m_bundle.lines[static_cast<size_t>(m_activeLine)];
        mainText = QString::fromStdString(line.text).trimmed();
        if (m_showTranslation && m_activeLine < static_cast<int>(m_mappedTranslations.size())) {
            transText = m_mappedTranslations[static_cast<size_t>(m_activeLine)];
        }
        if (!line.words.empty()) {
            sweepRatio = computeWordSweepRatio(line, mainText, mainFm, currentDisplayPosMs());
        }
    }

    const bool isFallback = mainText.isEmpty();
    if (isFallback) {
        mainText = fallbackText();
    }

    const double padX = 24.0;
    const double contentW = std::max(40.0, width() - padX * 2.0);
    const double mainTop = kToolbarHeightPx + 8.0;
    const double mainH = mainFm.height() + 10.0;

    const double mainStroke = std::clamp(m_fontSizePx * 0.125, 2.4, 4.2);
    const QColor mainBaseColor = isFallback
                                     ? QColor(238, 244, 248, 222)
                                     : QColor(248, 251, 254, 248);

    drawOutlinedText(p,
                     mainText,
                     mainFont,
                     QRectF(padX, mainTop, contentW, mainH),
                     mainStroke,
                     mainBaseColor,
                     sweepRatio >= 0.0 ? accent : QColor(),
                     sweepRatio);

    if (m_showTranslation && !transText.isEmpty()) {
        QFont transFont = font();
        transFont.setPixelSize(std::clamp(m_fontSizePx * 60 / 100, 13, 24));
        transFont.setWeight(QFont::Medium);
        const QFontMetricsF transFm(transFont);
        const double transTop = mainTop + mainH + 2.0;
        const double transH = transFm.height() + 8.0;
        const double transStroke = std::clamp(transFont.pixelSize() * 0.12, 1.8, 3.0);

        drawOutlinedText(p,
                         transText,
                         transFont,
                         QRectF(padX + 10.0, transTop, std::max(40.0, contentW - 20.0), transH),
                         transStroke,
                         QColor(232, 240, 246, 232),
                         QColor(),
                         -1.0);
    }
}

} // namespace arris
