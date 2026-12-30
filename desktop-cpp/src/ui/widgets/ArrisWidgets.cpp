#include "ui/widgets/ArrisWidgets.hpp"

#include <QContextMenuEvent>
#include <QEvent>
#include <QHash>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <qrencode.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace arris {

namespace {

QPixmap cachedVinylPlaceholderPixmap(int edgePx, const QString& title, const QColor& surfaceVariant) {
    const int safeEdge = std::max(1, edgePx);
    const QColor labelCol = ThemeManager::vinylLabelColor(title);
    const uint64_t key = (static_cast<uint64_t>(safeEdge) << 40) ^
                         (static_cast<uint64_t>(labelCol.rgba()) << 8) ^
                         static_cast<uint64_t>(surfaceVariant.rgba());

    static QHash<uint64_t, QPixmap> s_cache;
    if (const auto it = s_cache.constFind(key); it != s_cache.constEnd()) {
        return it.value();
    }
    if (s_cache.size() >= 64) {
        s_cache.clear();
    }

    constexpr double kDpr = 2.0;
    QPixmap pm(static_cast<int>(std::ceil(safeEdge * kDpr)),
               static_cast<int>(std::ceil(safeEdge * kDpr)));
    pm.setDevicePixelRatio(kDpr);
    pm.fill(surfaceVariant);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QPointF c(safeEdge * 0.5, safeEdge * 0.5);
    const double discR = safeEdge * 0.42;
    QConicalGradient vGrad(c, 35.0);
    vGrad.setColorAt(0.0, QColor(0x19, 0x26, 0x22));
    vGrad.setColorAt(0.25, QColor(0x47, 0x56, 0x50));
    vGrad.setColorAt(0.5, QColor(0x19, 0x26, 0x22));
    vGrad.setColorAt(0.75, QColor(0x47, 0x56, 0x50));
    vGrad.setColorAt(1.0, QColor(0x19, 0x26, 0x22));
    p.setBrush(vGrad);
    p.setPen(Qt::NoPen);
    p.drawEllipse(c, discR, discR);

    p.setBrush(Qt::NoBrush);
    for (int i = 1; i <= 8; ++i) {
        const double gr = discR * (0.42 + i * 0.068);
        p.setPen(QPen(ThemeManager::withAlpha(Qt::white, (i % 3 == 0) ? 0.19 : 0.095), 0.75));
        p.drawEllipse(c, gr, gr);
    }

    p.setBrush(labelCol);
    p.setPen(Qt::NoPen);
    p.drawEllipse(c, discR * 0.36, discR * 0.36);

    p.setBrush(QColor(0x15, 0x1E, 0x1B));
    p.drawEllipse(c, std::max(2.0, discR * 0.09), std::max(2.0, discR * 0.09));
    p.end();

    s_cache.insert(key, pm);
    return pm;
}

class SegmentedTabButton final : public QPushButton {
public:
    SegmentedTabButton(const QString& label, ThemeManager* theme, QWidget* parent)
        : QPushButton(label, parent), m_theme(theme) {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedHeight(38);
    }

    void setActiveTab(bool active) {
        if (m_active != active) {
            m_active = active;
            update();
        }
    }

    QSize sizeHint() const override {
        QFont f = font();
        f.setPixelSize(14);
        f.setWeight(QFont::DemiBold);
        const QFontMetrics fm(f);
        return {fm.horizontalAdvance(text()) + 32, 38};
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }

    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_theme->palette();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

        if (m_active) {
            p.setBrush(ThemeManager::withAlpha(pal.primary, 0.14));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(r, 8.0, 8.0);
        } else if (isEnabled() && (m_hovered || isDown())) {
            p.setBrush(ThemeManager::withAlpha(pal.onBackground, isDown() ? 0.10 : 0.06));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(r, 8.0, 8.0);
        }

        QFont f = font();
        f.setPixelSize(14);
        f.setWeight(m_active ? QFont::DemiBold : QFont::Normal);
        p.setFont(f);

        QColor fg = m_active ? pal.accentInk : (m_hovered ? pal.onSurface : pal.onSurfaceVariant);
        if (!isEnabled()) {
            fg = ThemeManager::withAlpha(fg, 0.40);
        }
        p.setPen(fg);
        p.drawText(r.adjusted(0.0, 0.0, 0.0, m_active ? -2.0 : 0.0), Qt::AlignCenter, text());

        if (m_active) {
            const QFontMetricsF fm(f);
            const double textW = fm.horizontalAdvance(text());
            const double barW = std::clamp(textW * 0.68, 18.0, std::max(18.0, r.width() - 22.0));
            const double barH = 2.5;
            const QRectF barRect(r.center().x() - barW * 0.5,
                                 r.bottom() - barH - 1.5,
                                 barW, barH);
            p.setBrush(isEnabled() ? pal.accentInk : ThemeManager::withAlpha(pal.accentInk, 0.40));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(barRect, barH * 0.5, barH * 0.5);
        }
    }

private:
    ThemeManager* m_theme = nullptr;
    bool m_active = false;
    bool m_hovered = false;
};

} // namespace

// ---------------------------------------------------------------------------
// ArrisWindowBackdrop
// ---------------------------------------------------------------------------
ArrisWindowBackdrop::ArrisWindowBackdrop(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setAttribute(Qt::WA_StyledBackground, false);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisWindowBackdrop::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();
    p.fillRect(rect(), pal.background);

    const double w = width();
    const double h = height();
    const double r = std::min({w, h, 620.0});

    QRadialGradient sky(QPointF(0.91 * w, -0.04 * r), 0.93 * r);
    sky.setColorAt(0.0, ThemeManager::withAlpha(pal.primary, pal.isDark ? 0.08 : 0.12));
    sky.setColorAt(1.0, Qt::transparent);
    p.fillRect(rect(), sky);

    if (!pal.isDark) {
        QRadialGradient sun(QPointF(0.60 * w, 0.03 * r), 0.50 * r);
        sun.setColorAt(0.0, ThemeManager::withAlpha(QColor(0xFF, 0xC2, 0x7C), 0.14));
        sun.setColorAt(1.0, Qt::transparent);
        p.fillRect(rect(), sun);
    }
}

// ---------------------------------------------------------------------------
// ArrisSurface
// ---------------------------------------------------------------------------
ArrisSurface::ArrisSurface(ThemeManager* theme, int radius, bool emphasized, QWidget* parent)
    : QWidget(parent), m_theme(theme), m_radius(radius), m_emphasized(emphasized) {
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisSurface::setRadius(int radius) { m_radius = radius; update(); }
void ArrisSurface::setEmphasized(bool emphasized) { m_emphasized = emphasized; update(); }
void ArrisSurface::setClickable(bool clickable) {
    m_clickable = clickable;
    setCursor(clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void ArrisSurface::enterEvent(QEnterEvent*) { m_hovered = true; if (m_clickable) update(); }
void ArrisSurface::leaveEvent(QEvent*) { m_hovered = false; m_pressed = false; if (m_clickable) update(); }
void ArrisSurface::mousePressEvent(QMouseEvent* e) {
    if (m_clickable && e->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
    } else {
        QWidget::mousePressEvent(e);
    }
}
void ArrisSurface::mouseReleaseEvent(QMouseEvent* e) {
    if (m_clickable && e->button() == Qt::LeftButton) {
        const bool wasPressed = m_pressed;
        m_pressed = false;
        update();
        if (wasPressed && rect().contains(e->position().toPoint())) emit clicked();
    } else {
        QWidget::mouseReleaseEvent(e);
    }
}

void ArrisSurface::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();

    const double mix = m_emphasized ? 0.055 : 0.008;
    const QColor base = ThemeManager::lerpColor(pal.surface, pal.primary, mix);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath path;
    path.addRoundedRect(r, m_radius, m_radius);

    QLinearGradient fill(r.topLeft(), r.bottomLeft());
    if (pal.isDark) {
        fill.setColorAt(0.0, base);
        fill.setColorAt(1.0, pal.surface);
    } else {
        fill.setColorAt(0.0, ThemeManager::withAlpha(base, 0.88));
        fill.setColorAt(1.0, ThemeManager::withAlpha(base, 0.74));
    }
    p.fillPath(path, fill);

    if (m_clickable && (m_hovered || m_pressed)) {
        p.fillPath(path, ThemeManager::withAlpha(pal.onBackground, m_pressed ? 0.08 : 0.04));
    }

    const QColor edge = ThemeManager::withAlpha(pal.onBackground, m_emphasized ? 0.10 : 0.055);
    QLinearGradient stroke(r.topLeft(), r.bottomLeft());
    stroke.setColorAt(0.0, edge);
    stroke.setColorAt(1.0, ThemeManager::withAlpha(pal.onBackground, 0.025));
    p.setPen(QPen(QBrush(stroke), 0.8));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

// ---------------------------------------------------------------------------
// CoverLightCard
// ---------------------------------------------------------------------------
CoverLightCard::CoverLightCard(ThemeManager* theme, int radius, QWidget* parent)
    : QWidget(parent), m_theme(theme), m_radius(radius) {
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void CoverLightCard::setClickable(bool clickable) {
    m_clickable = clickable;
    setCursor(clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
}
void CoverLightCard::setGroovesVisible(bool visible) { m_grooves = visible; update(); }
void CoverLightCard::enterEvent(QEnterEvent*) { m_hovered = true; if (m_clickable) update(); }
void CoverLightCard::leaveEvent(QEvent*) { m_hovered = false; m_pressed = false; if (m_clickable) update(); }
void CoverLightCard::mousePressEvent(QMouseEvent* e) {
    if (m_clickable && e->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
    } else {
        QWidget::mousePressEvent(e);
    }
}
void CoverLightCard::mouseReleaseEvent(QMouseEvent* e) {
    if (m_clickable && e->button() == Qt::LeftButton) {
        const bool wasPressed = m_pressed;
        m_pressed = false;
        update();
        if (wasPressed && rect().contains(e->position().toPoint())) {
            emit clicked();
        }
    } else {
        QWidget::mouseReleaseEvent(e);
    }
}

void CoverLightCard::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath clip;
    clip.addRoundedRect(r, m_radius, m_radius);
    p.setClipPath(clip);

    if (pal.isDark) {
        QLinearGradient grad(r.topLeft(), r.bottomRight());
        grad.setColorAt(0.0, ThemeManager::lerpColor(QColor(0x0D, 0x32, 0x2D), pal.primary, 0.10));
        grad.setColorAt(1.0, ThemeManager::lerpColor(QColor(0x11, 0x23, 0x33), pal.primary, 0.055));
        p.fillRect(r, grad);
    } else {
        QLinearGradient grad(r.topLeft(), r.bottomRight());
        grad.setColorAt(0.0, ThemeManager::lerpColor(QColor(0x08, 0x1E, 0x1C), pal.primary, 0.22));
        grad.setColorAt(1.0, ThemeManager::lerpColor(QColor(0x0C, 0x20, 0x2B), pal.primary, 0.12));
        p.fillRect(r, grad);

        QRadialGradient caustic(QPointF(r.width() * 0.78, r.height() * 0.24), r.height() * 1.15);
        caustic.setColorAt(0.0, ThemeManager::withAlpha(QColor(0x68, 0xE4, 0xCC), 0.30));
        caustic.setColorAt(0.55, ThemeManager::withAlpha(QColor(0xC6, 0xFF, 0xF2), 0.08));
        caustic.setColorAt(1.0, Qt::transparent);
        p.fillRect(r, caustic);

        QRadialGradient warm(QPointF(r.width() * 0.20, r.height() * 0.85), r.height() * 0.9);
        warm.setColorAt(0.0, ThemeManager::withAlpha(QColor(0xFF, 0xD2, 0x98), 0.18));
        warm.setColorAt(1.0, Qt::transparent);
        p.fillRect(r, warm);
    }

    if (m_grooves) {
        const QColor rim = ThemeManager::lerpColor(QColor(0xA1, 0xDE, 0xD6), pal.primary, 0.35);
        const QPointF center(r.right() - r.height() * 0.25, r.center().y());
        p.setBrush(Qt::NoBrush);
        for (int i = 1; i <= 10; ++i) {
            const double rad = r.height() * (0.28 + i * 0.09);
            const double alpha = (i % 3 == 0) ? 0.18 : 0.065;
            p.setPen(QPen(ThemeManager::withAlpha(rim, alpha), 0.8));
            p.drawEllipse(center, rad, rad);
        }
    }

    if (m_clickable && (m_hovered || m_pressed)) {
        p.fillRect(r, ThemeManager::withAlpha(Qt::white, m_pressed ? 0.09 : 0.05));
    }

    p.setClipping(false);
    p.setPen(QPen(ThemeManager::withAlpha(Qt::white, 0.10), 0.8));
    p.setBrush(Qt::NoBrush);
    p.drawPath(clip);
}

// ---------------------------------------------------------------------------
// ArrisWaveMark
// ---------------------------------------------------------------------------
ArrisWaveMark::ArrisWaveMark(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFixedSize(22, 20);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisWaveMark::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    static constexpr std::array<double, 5> kHeights = {0.28, 0.68, 1.0, 0.54, 0.34};
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = m_theme->palette().accentInk;
    const double w = width();
    const double h = height() - 2.0;
    const double penW = std::max(2.0, 0.126 * w);
    p.setPen(QPen(ink, penW, Qt::SolidLine, Qt::RoundCap));
    for (size_t i = 0; i < kHeights.size(); ++i) {
        const double x = penW * 0.8 + (w - penW * 1.6) * (static_cast<double>(i) / 4.0);
        const double bh = h * kHeights[i];
        const double y0 = (height() - bh) * 0.5;
        p.drawLine(QPointF(x, y0), QPointF(x, y0 + bh));
    }
}

// ---------------------------------------------------------------------------
// ArrisMasthead
// ---------------------------------------------------------------------------
ArrisMasthead::ArrisMasthead(const QString& title, ThemeManager* theme, bool showBrandMark, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 4, 0, 8);
    outer->setSpacing(2);

    auto* row = new QHBoxLayout();
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    m_title = new QLabel(title, this);
    QFont tf = m_title->font();
    tf.setPixelSize(30);
    tf.setWeight(QFont::Bold);
    tf.setLetterSpacing(QFont::AbsoluteSpacing, -0.6);
    m_title->setFont(tf);
    row->addWidget(m_title, 1);

    if (showBrandMark) {
        auto* mark = new ArrisWaveMark(m_theme, this);
        auto* brand = new QLabel(QStringLiteral("Arris"), this);
        QFont bf = brand->font();
        bf.setPixelSize(16);
        bf.setWeight(QFont::Bold);
        brand->setFont(bf);
        row->addWidget(mark);
        row->addWidget(brand);

        auto applyBrand = [this, brand]() {
            if (!m_theme) return;
            brand->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
                                     .arg(m_theme->palette().accentInk.name()));
            m_title->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
                                       .arg(m_theme->palette().onBackground.name()));
        };
        applyBrand();
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, applyBrand);
        }
    } else {
        auto applyTitle = [this]() {
            if (!m_theme) return;
            m_title->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
                                       .arg(m_theme->palette().onBackground.name()));
        };
        applyTitle();
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, applyTitle);
        }
    }

    outer->addLayout(row);

    m_subtitle = new QLabel(this);
    m_subtitle->hide();
    auto applySub = [this]() {
        if (!m_theme) return;
        m_subtitle->setStyleSheet(QStringLiteral("color: %1; font-size: 13px; background: transparent;")
                                      .arg(m_theme->palette().onSurfaceVariant.name()));
    };
    applySub();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, applySub);
    }
    outer->addWidget(m_subtitle);
}

void ArrisMasthead::setTitle(const QString& title) { m_title->setText(title); }
void ArrisMasthead::setSubtitle(const QString& subtitle) {
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

// ---------------------------------------------------------------------------
// TuxSvgWidget
// ---------------------------------------------------------------------------
TuxSvgWidget::TuxSvgWidget(const QString& resourcePath, int sizePx, QWidget* parent)
    : QWidget(parent), m_renderer(resourcePath, this), m_sizePx(sizePx) {
    setFixedSize(sizePx, sizePx);
}

void TuxSvgWidget::setResource(const QString& path) {
    m_renderer.load(path);
    update();
}

void TuxSvgWidget::setSizePx(int sizePx) {
    m_sizePx = sizePx;
    setFixedSize(sizePx, sizePx);
    update();
}

void TuxSvgWidget::paintEvent(QPaintEvent*) {
    if (!m_renderer.isValid()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    m_renderer.render(&p, rect());
}

// ---------------------------------------------------------------------------
// RoundedCoverWidget
// ---------------------------------------------------------------------------
RoundedCoverWidget::RoundedCoverWidget(ThemeManager* theme, int edgePx, bool circular, QWidget* parent)
    : QWidget(parent), m_theme(theme), m_edgePx(edgePx), m_circular(circular) {
    setFixedSize(edgePx, edgePx);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void RoundedCoverWidget::setEdgePx(int edgePx) {
    m_edgePx = edgePx;
    setFixedSize(m_protrudingVinyl ? static_cast<int>(edgePx * 1.38) : edgePx, edgePx);
    update();
}

void RoundedCoverWidget::setCircular(bool circular) { m_circular = circular; update(); }
void RoundedCoverWidget::setFallbackTitle(const QString& title) { m_fallbackTitle = title; update(); }
void RoundedCoverWidget::setPixmap(const QPixmap& pixmap) { m_pixmap = pixmap; update(); }
void RoundedCoverWidget::clearImage() { m_pixmap = QPixmap(); update(); }

void RoundedCoverWidget::setProtrudingVinyl(bool protruding) {
    m_protrudingVinyl = protruding;
    setFixedSize(protruding ? static_cast<int>(m_edgePx * 1.38) : m_edgePx, m_edgePx);
    update();
}

void RoundedCoverWidget::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const auto& pal = m_theme->palette();

    const QRectF sleeve(0.5, 0.5, m_edgePx - 1.0, m_edgePx - 1.0);
    const double rad = m_circular ? (m_edgePx * 0.5) : AppShapes::coverRadius(m_edgePx);

    // Optional protruding vinyl behind sleeve (Daily Mix hero & LocalPlaylist header)
    if (m_protrudingVinyl) {
        const double discR = m_edgePx * 0.45;
        const QPointF dc(m_edgePx * 0.90, m_edgePx * 0.50);
        p.save();
        QConicalGradient vGrad(dc, 45.0);
        vGrad.setColorAt(0.0, QColor(0x19, 0x26, 0x22));
        vGrad.setColorAt(0.25, QColor(0x42, 0x52, 0x4C));
        vGrad.setColorAt(0.5, QColor(0x19, 0x26, 0x22));
        vGrad.setColorAt(0.75, QColor(0x47, 0x56, 0x50));
        vGrad.setColorAt(1.0, QColor(0x19, 0x26, 0x22));
        p.setBrush(vGrad);
        p.setPen(QPen(ThemeManager::withAlpha(Qt::white, 0.14), 0.8));
        p.drawEllipse(dc, discR, discR);
        for (int i = 1; i <= 5; ++i) {
            const double gr = discR * (0.45 + i * 0.09);
            p.setPen(QPen(ThemeManager::withAlpha(Qt::white, 0.11), 0.7));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(dc, gr, gr);
        }
        p.setBrush(QColor(0xED, 0x98, 0x64));
        p.setPen(Qt::NoPen);
        p.drawEllipse(dc, discR * 0.34, discR * 0.34);
        p.setBrush(QColor(0x11, 0x1A, 0x17));
        p.drawEllipse(dc, discR * 0.09, discR * 0.09);
        p.restore();
    }

    QPainterPath clip;
    clip.addRoundedRect(sleeve, rad, rad);
    p.save();
    p.setClipPath(clip);

    if (!m_pixmap.isNull()) {
        // Aspect-fill center crop
        const QSize src = m_pixmap.size();
        const double scale = std::max(sleeve.width() / std::max(1, src.width()),
                                      sleeve.height() / std::max(1, src.height()));
        const double drawW = src.width() * scale;
        const double drawH = src.height() * scale;
        const QRectF target(sleeve.center().x() - drawW * 0.5,
                            sleeve.center().y() - drawH * 0.5,
                            drawW, drawH);
        p.drawPixmap(target, m_pixmap, QRectF(m_pixmap.rect()));
    } else {
        const QPixmap placeholder = cachedVinylPlaceholderPixmap(m_edgePx, m_fallbackTitle, pal.surfaceVariant);
        p.drawPixmap(QPointF(0.0, 0.0), placeholder);
    }

    p.restore();
    if (m_edgePx < 180) {
        const QColor hairline = pal.isDark
            ? ThemeManager::withAlpha(Qt::white, 0.08)
            : ThemeManager::withAlpha(Qt::black, 0.07);
        p.setPen(QPen(hairline, 0.8));
        p.setBrush(Qt::NoBrush);
        p.drawPath(clip);
    }
}

// ---------------------------------------------------------------------------
// ArrisButton
// ---------------------------------------------------------------------------
ArrisButton::ArrisButton(const QString& text, ThemeManager* theme, Style style, QWidget* parent)
    : QPushButton(text, parent), m_theme(theme), m_style(style) {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setMinimumHeight(40);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisButton::setButtonStyle(Style style) { m_style = style; update(); }
void ArrisButton::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void ArrisButton::leaveEvent(QEvent*) { m_hovered = false; update(); }

QSize ArrisButton::sizeHint() const {
    const QFontMetrics fm(font());
    return {fm.horizontalAdvance(text()) + 40, std::max(40, fm.height() + 18)};
}

void ArrisButton::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();

    QColor bg, fg, border;
    switch (m_style) {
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
    } else if (m_hovered) {
        bg = (m_style == Style::Ghost)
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
    p.drawText(r, Qt::AlignCenter, text());
}

// ---------------------------------------------------------------------------
// ArrisIconButton
// ---------------------------------------------------------------------------
ArrisIconButton::ArrisIconButton(const QString& glyph, ThemeManager* theme, int sizePx, bool filled, QWidget* parent)
    : QPushButton(parent), m_theme(theme), m_glyph(glyph), m_sizePx(sizePx), m_filled(filled) {
    setFixedSize(sizePx, sizePx);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

ArrisIconButton::ArrisIconButton(ArrisIcon icon, ThemeManager* theme, int sizePx, bool filled, QWidget* parent)
    : QPushButton(parent), m_theme(theme), m_icon(icon), m_sizePx(sizePx), m_filled(filled) {
    setFixedSize(sizePx, sizePx);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisIconButton::setFilled(bool filled) { m_filled = filled; update(); }
void ArrisIconButton::setActive(bool active) { m_active = active; update(); }
void ArrisIconButton::setGlyph(const QString& glyph) { m_glyph = glyph; m_icon = ArrisIcon::None; update(); }
void ArrisIconButton::setIconGlyph(ArrisIcon icon) { m_icon = icon; update(); }
void ArrisIconButton::setStrokeWidth(double w) { m_strokeWidth = w; update(); }
void ArrisIconButton::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void ArrisIconButton::leaveEvent(QEvent*) { m_hovered = false; update(); }

void ArrisIconButton::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();

    const QRectF r = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    QColor bg = Qt::transparent;
    QColor fg = m_active ? pal.accentInk : pal.onSurface;

    if (m_filled) {
        bg = pal.primary;
        fg = pal.onPrimary;
        if (m_hovered) bg = ThemeManager::lerpColor(bg, fg, 0.10);
        if (isDown()) bg = ThemeManager::lerpColor(bg, fg, 0.18);
    } else if (m_hovered || isDown()) {
        bg = ThemeManager::withAlpha(pal.onBackground, isDown() ? 0.14 : 0.08);
    } else if (m_active) {
        bg = ThemeManager::withAlpha(pal.primary, 0.14);
    }

    if (bg.alpha() > 0) {
        p.setBrush(bg);
        p.setPen(Qt::NoPen);
        p.drawEllipse(r);
    }

    const QColor drawFg = isEnabled() ? fg : ThemeManager::withAlpha(fg, 0.38);
    if (m_icon != ArrisIcon::None) {
        const double iconEdge = m_sizePx * (m_filled ? 0.46 : 0.50);
        const QRectF iconRect(r.center().x() - iconEdge * 0.5,
                              r.center().y() - iconEdge * 0.5,
                              iconEdge, iconEdge);
        ArrisIcons::draw(p, m_icon, iconRect, drawFg, m_strokeWidth);
    } else {
        QFont f = font();
        f.setPixelSize(std::max(14, static_cast<int>(m_sizePx * 0.44)));
        f.setWeight(QFont::Medium);
        p.setFont(f);
        p.setPen(drawFg);
        p.drawText(r, Qt::AlignCenter, m_glyph);
    }
}

// ---------------------------------------------------------------------------
// ArrisChip
// ---------------------------------------------------------------------------
ArrisChip::ArrisChip(const QString& text, ThemeManager* theme, bool selected, QWidget* parent)
    : QPushButton(text, parent), m_theme(theme), m_selected(selected) {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setCheckable(true);
    setChecked(selected);
    setFixedHeight(34);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisChip::setSelected(bool selected) {
    m_selected = selected;
    setChecked(selected);
    update();
}
void ArrisChip::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void ArrisChip::leaveEvent(QEvent*) { m_hovered = false; update(); }

QSize ArrisChip::sizeHint() const {
    const QFontMetrics fm(font());
    const int extra = m_selected ? 40 : 28;
    return {fm.horizontalAdvance(text()) + extra, 34};
}

void ArrisChip::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const double rad = r.height() * 0.5;
    QColor bg = m_selected ? ThemeManager::withAlpha(pal.primary, 0.16) : pal.surfaceVariant;
    QColor border = m_selected ? pal.accentInk : pal.outlineVariant;
    QColor fg = m_selected ? pal.accentInk : pal.onSurfaceVariant;
    if (m_hovered) bg = ThemeManager::lerpColor(bg, pal.onSurface, 0.06);

    p.setBrush(bg);
    p.setPen(QPen(border, 1.0));
    p.drawRoundedRect(r, rad, rad);

    QFont f = font();
    f.setPixelSize(13);
    f.setWeight(m_selected ? QFont::DemiBold : QFont::Normal);
    p.setFont(f);
    p.setPen(fg);
    const QString label = m_selected ? (QStringLiteral("✓ ") + text()) : text();
    p.drawText(r, Qt::AlignCenter, label);
}

// ---------------------------------------------------------------------------
// ArrisSegmentedTabs
// ---------------------------------------------------------------------------
ArrisSegmentedTabs::ArrisSegmentedTabs(const QStringList& labels, ThemeManager* theme, int initialIndex, QWidget* parent)
    : QWidget(parent), m_theme(theme), m_labels(labels), m_currentIndex(initialIndex) {
    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(6);
    rebuild();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() { updateVisuals(); });
    }
}

void ArrisSegmentedTabs::setLabels(const QStringList& labels) {
    m_labels = labels;
    if (m_currentIndex >= m_labels.size()) m_currentIndex = 0;
    rebuild();
}

void ArrisSegmentedTabs::setCurrentIndex(int index, bool emitSignal) {
    if (index < 0 || index >= static_cast<int>(m_buttons.size())) return;
    if (m_currentIndex == index) return;
    m_currentIndex = index;
    updateVisuals();
    if (emitSignal) emit currentChanged(m_currentIndex);
}

void ArrisSegmentedTabs::setTabEnabled(int index, bool enabled) {
    if (index >= 0 && index < static_cast<int>(m_buttons.size())) {
        m_buttons[static_cast<size_t>(index)]->setEnabled(enabled);
    }
}

void ArrisSegmentedTabs::rebuild() {
    while (auto* item = m_layout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    m_buttons.clear();
    for (int i = 0; i < m_labels.size(); ++i) {
        auto* btn = new SegmentedTabButton(m_labels[i], m_theme, this);
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            if (m_currentIndex != i) {
                m_currentIndex = i;
                updateVisuals();
                emit currentChanged(i);
            }
        });
        m_layout->addWidget(btn);
        m_buttons.push_back(btn);
    }
    m_layout->addStretch(1);
    updateVisuals();
}

void ArrisSegmentedTabs::updateVisuals() {
    for (size_t i = 0; i < m_buttons.size(); ++i) {
        if (auto* tabBtn = static_cast<SegmentedTabButton*>(m_buttons[i])) {
            tabBtn->setActiveTab(static_cast<int>(i) == m_currentIndex);
            tabBtn->update();
        }
    }
}

// ---------------------------------------------------------------------------
// ArrisSearchField
// ---------------------------------------------------------------------------
ArrisSearchField::ArrisSearchField(ThemeManager* theme, const QString& placeholder, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setMinimumHeight(46);
    setAttribute(Qt::WA_StyledBackground, true);
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(14, 0, 8, 0);
    lay->setSpacing(10);

    m_searchIcon = new ArrisVectorIcon(ArrisIcon::Search, m_theme, 18, false, this);
    lay->addWidget(m_searchIcon);

    m_edit = new QLineEdit(this);
    m_edit->setPlaceholderText(placeholder);
    m_edit->setFrame(false);
    m_edit->installEventFilter(this);
    lay->addWidget(m_edit, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->hide();
    lay->addWidget(m_statusLabel);

    m_clearBtn = new ArrisIconButton(ArrisIcon::Close, m_theme, 28, false, this);
    m_clearBtn->setStrokeWidth(2.0);
    m_clearBtn->setToolTip(QStringLiteral("清除"));
    m_clearBtn->hide();
    lay->addWidget(m_clearBtn);

    connect(m_edit, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_clearBtn->setVisible(!t.isEmpty());
        emit textChanged(t);
    });
    connect(m_edit, &QLineEdit::returnPressed, this, [this]() {
        emit submitted(m_edit->text().trimmed());
    });
    connect(m_clearBtn, &QPushButton::clicked, this, [this]() {
        m_edit->clear();
        m_edit->setFocus();
        emit cleared();
    });

    updateStyle();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &ArrisSearchField::updateStyle);
    }
}

QString ArrisSearchField::text() const { return m_edit->text(); }
void ArrisSearchField::setText(const QString& text) { m_edit->setText(text); }
void ArrisSearchField::setPlaceholderText(const QString& text) { m_edit->setPlaceholderText(text); }
void ArrisSearchField::setLoading(bool loading) {
    m_statusLabel->setText(loading ? QStringLiteral("…") : QString());
    m_statusLabel->setVisible(loading);
}

bool ArrisSearchField::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_edit && event) {
        if (event->type() == QEvent::FocusIn) {
            if (!m_focused) {
                m_focused = true;
                updateStyle();
            }
        } else if (event->type() == QEvent::FocusOut) {
            if (m_focused) {
                m_focused = false;
                updateStyle();
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ArrisSearchField::updateStyle() {
    if (!m_theme) return;
    const auto& pal = m_theme->palette();
    const QString borderColor = m_focused
        ? ThemeManager::withAlpha(pal.accentInk, 0.72).name(QColor::HexArgb)
        : pal.outlineVariant.name();
    setStyleSheet(QStringLiteral(
        "ArrisSearchField { background: %1; border: 1px solid %2; border-radius: %3px; }")
        .arg(pal.surface.name(), borderColor).arg(AppShapes::Large));
    m_edit->setStyleSheet(QStringLiteral(
        "QLineEdit { background: transparent; border: none; color: %1; font-size: 14px; padding: 8px 0; }"
        "QLineEdit:focus { border: none; }")
        .arg(pal.onSurface.name()));
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 14px; background: transparent;")
                                     .arg(pal.accentInk.name()));
}

// ---------------------------------------------------------------------------
// ArrisToggleSwitch
// ---------------------------------------------------------------------------
ArrisToggleSwitch::ArrisToggleSwitch(ThemeManager* theme, bool checked, QWidget* parent)
    : QAbstractButton(parent), m_theme(theme), m_thumbPos(checked ? 1.0 : 0.0) {
    setCheckable(true);
    setChecked(checked);
    setFixedSize(46, 26);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_anim) {
            m_anim->stop();
            m_anim->deleteLater();
            m_anim = nullptr;
        }
        auto* anim = new QVariantAnimation(this);
        anim->setDuration(180);
        anim->setStartValue(m_thumbPos);
        anim->setEndValue(on ? 1.0 : 0.0);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            m_thumbPos = v.toDouble();
            update();
        });
        connect(anim, &QVariantAnimation::finished, this, [this, anim]() {
            if (m_anim == anim) m_anim = nullptr;
            anim->deleteLater();
        });
        m_anim = anim;
        anim->start();
    });
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisToggleSwitch::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();
    const QRectF track = QRectF(rect()).adjusted(1, 1, -1, -1);
    const QColor trackCol = ThemeManager::lerpColor(pal.surfaceContainerHighest, pal.primary, m_thumbPos);
    p.setBrush(trackCol);
    p.setPen(m_thumbPos > 0.5 ? Qt::NoPen : QPen(pal.outlineVariant, 1.0));
    p.drawRoundedRect(track, track.height() * 0.5, track.height() * 0.5);

    const double thumbD = 18.0;
    const double minX = 4.0;
    const double maxX = width() - thumbD - 4.0;
    const double tx = minX + (maxX - minX) * m_thumbPos;
    const double ty = (height() - thumbD) * 0.5;
    const QColor thumbCol = ThemeManager::lerpColor(pal.onSurfaceVariant, pal.onPrimary, m_thumbPos);
    p.setBrush(thumbCol);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QRectF(tx, ty, thumbD, thumbD));
}

// ---------------------------------------------------------------------------
// SlimProgressBar
// ---------------------------------------------------------------------------
SlimProgressBar::SlimProgressBar(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFixedHeight(28);
    setCursor(Qt::PointingHandCursor);
    setMouseTracking(true);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void SlimProgressBar::setPositionMs(int64_t posMs) {
    if (!m_dragging && m_positionMs != posMs) {
        m_positionMs = std::max<int64_t>(0, posMs);
        update();
    }
}
void SlimProgressBar::setDurationMs(int64_t durMs) {
    m_durationMs = std::max<int64_t>(0, durMs);
    update();
}
void SlimProgressBar::setBuffering(bool buffering) {
    m_buffering = buffering;
    update();
}

double SlimProgressBar::ratioAtX(double x) const {
    const double pad = 6.0;
    const double w = std::max(1.0, width() - 2.0 * pad);
    return std::clamp((x - pad) / w, 0.0, 1.0);
}

void SlimProgressBar::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void SlimProgressBar::leaveEvent(QEvent*) { m_hovered = false; update(); }

void SlimProgressBar::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && m_durationMs > 0) {
        m_dragging = true;
        m_dragRatio = ratioAtX(e->position().x());
        update();
    }
}

void SlimProgressBar::mouseMoveEvent(QMouseEvent* e) {
    if (m_dragging) {
        m_dragRatio = ratioAtX(e->position().x());
        update();
    }
}

void SlimProgressBar::mouseReleaseEvent(QMouseEvent* e) {
    if (m_dragging && e->button() == Qt::LeftButton) {
        m_dragging = false;
        const double r = ratioAtX(e->position().x());
        m_positionMs = static_cast<int64_t>(r * static_cast<double>(m_durationMs));
        update();
        emit seekRequested(m_positionMs);
    }
}

void SlimProgressBar::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();

    const double pad = 6.0;
    const double trackH = (m_hovered || m_dragging) ? 4.0 : 2.5;
    const double cy = height() * 0.5;
    const QRectF track(pad, cy - trackH * 0.5, std::max(1.0, width() - 2.0 * pad), trackH);

    const QColor rail = ThemeManager::lerpColor(pal.outlineVariant, pal.onBackground, 0.22);
    p.setBrush(rail);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(track, trackH * 0.5, trackH * 0.5);

    const double ratio = m_dragging
                             ? m_dragRatio
                             : (m_durationMs > 0 ? std::clamp(static_cast<double>(m_positionMs) / static_cast<double>(m_durationMs), 0.0, 1.0) : 0.0);
    if (ratio > 0.0) {
        QRectF fill = track;
        fill.setWidth(std::max(trackH, track.width() * ratio));
        p.setBrush(pal.primary);
        p.drawRoundedRect(fill, trackH * 0.5, trackH * 0.5);
    }

    if (m_hovered || m_dragging) {
        const double tx = track.left() + track.width() * ratio;
        p.setBrush(ThemeManager::withAlpha(pal.primary, 0.24));
        p.drawEllipse(QPointF(tx, cy), 9.0, 9.0);
        p.setBrush(pal.onBackground);
        p.drawEllipse(QPointF(tx, cy), 5.0, 5.0);
    }
}

// ---------------------------------------------------------------------------
// SongRowWidget
// ---------------------------------------------------------------------------
SongRowWidget::SongRowWidget(const SongItem& song, ThemeManager* theme, Style style, bool active, QWidget* parent)
    : QWidget(parent), m_song(song), m_theme(theme), m_style(style), m_active(active) {
    setCursor(Qt::PointingHandCursor);
    buildUi();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &SongRowWidget::applyTheme);
    }
}

void SongRowWidget::buildUi() {
    auto* lay = new QHBoxLayout(this);
    const int coverEdge = (m_style == Style::Compact) ? 42 : (m_style == Style::Queue ? 44 : 48);
    if (m_style == Style::Queue) {
        setFixedHeight(60);
        lay->setContentsMargins(10, 6, 4, 6);
    } else if (m_style == Style::Compact) {
        setFixedHeight(58);
        lay->setContentsMargins(8, 6, 8, 6);
    } else {
        setFixedHeight(64);
        lay->setContentsMargins(12, 8, 10, 8);
    }
    lay->setSpacing(12);

    m_checkMark = new QPushButton(QStringLiteral("○"), this);
    m_checkMark->setFocusPolicy(Qt::NoFocus);
    m_checkMark->setFixedSize(26, 26);
    m_checkMark->hide();
    connect(m_checkMark, &QPushButton::clicked, this, [this]() { emit selectionToggled(m_song); });
    lay->addWidget(m_checkMark);

    m_indexLabel = new QLabel(this);
    m_indexLabel->setFixedWidth(24);
    m_indexLabel->setAlignment(Qt::AlignCenter);
    m_indexLabel->hide();
    lay->addWidget(m_indexLabel);

    m_cover = new RoundedCoverWidget(m_theme, coverEdge, false, this);
    m_cover->setFallbackTitle(m_song.nameQ());
    lay->addWidget(m_cover);

    auto* meta = new QVBoxLayout();
    meta->setContentsMargins(0, 0, 0, 0);
    meta->setSpacing(2);

    auto* titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(6);

    m_titleLabel = new QLabel(m_song.nameQ(), this);
    m_titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    titleRow->addWidget(m_titleLabel, 1);
    meta->addLayout(titleRow);

    QString sub = m_song.artistDisplay();
    if (m_style == Style::List && !m_song.albumDisplay().isEmpty()) {
        sub = sub.isEmpty() ? m_song.albumDisplay() : (sub + QStringLiteral(" · ") + m_song.albumDisplay());
    }
    m_subtitleLabel = new QLabel(sub.isEmpty() ? QStringLiteral("未知歌手") : sub, this);
    m_subtitleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    meta->addWidget(m_subtitleLabel);
    lay->addLayout(meta, 1);

    if (m_style != Style::Compact && m_song.isVipOnly()) {
        m_vipBadge = new QLabel(QStringLiteral("VIP"), this);
        m_vipBadge->setFixedHeight(20);
        m_vipBadge->setAlignment(Qt::AlignCenter);
        m_vipBadge->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        lay->addWidget(m_vipBadge, 0, Qt::AlignVCenter);
    }

    if (m_style == Style::List) {
        m_sourceBadge = new QLabel(sourceShortLabel(m_song.resolvedSource()), this);
        m_sourceBadge->setFixedHeight(20);
        m_sourceBadge->setAlignment(Qt::AlignCenter);
        m_sourceBadge->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        lay->addWidget(m_sourceBadge, 0, Qt::AlignVCenter);
    }

    if (m_style != Style::Compact && m_song.durationMs && *m_song.durationMs > 0) {
        m_durationLabel = new QLabel(formatDurationMs(*m_song.durationMs), this);
        m_durationLabel->setMinimumWidth(42);
        m_durationLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        lay->addWidget(m_durationLabel);
    }

    m_actionsWrap = new QWidget(this);
    auto* actLay = new QHBoxLayout(m_actionsWrap);
    actLay->setContentsMargins(0, 0, 0, 0);
    actLay->setSpacing(2);

    if (m_style == Style::Queue) {
        auto* upBtn = new ArrisIconButton(ArrisIcon::ArrowUp, m_theme, 28, false, m_actionsWrap);
        auto* downBtn = new ArrisIconButton(ArrisIcon::ArrowDown, m_theme, 28, false, m_actionsWrap);
        auto* rmBtn = new ArrisIconButton(ArrisIcon::Close, m_theme, 28, false, m_actionsWrap);
        upBtn->setToolTip(QStringLiteral("上移"));
        downBtn->setToolTip(QStringLiteral("下移"));
        rmBtn->setToolTip(QStringLiteral("移出队列"));
        connect(upBtn, &QPushButton::clicked, this, [this]() { emit moveUpClicked(m_song); });
        connect(downBtn, &QPushButton::clicked, this, [this]() { emit moveDownClicked(m_song); });
        connect(rmBtn, &QPushButton::clicked, this, [this]() { emit removeClicked(m_song); });
        actLay->addWidget(upBtn);
        actLay->addWidget(downBtn);
        actLay->addWidget(rmBtn);
        m_actionsWrap->setVisible(false);
    } else if (m_style == Style::List) {
        auto* nextBtn = new ArrisIconButton(ArrisIcon::Plus, m_theme, 30, false, m_actionsWrap);
        auto* moreBtn = new ArrisIconButton(ArrisIcon::MoreHorizontal, m_theme, 30, false, m_actionsWrap);
        nextBtn->setToolTip(QStringLiteral("下一首播放"));
        moreBtn->setToolTip(QStringLiteral("更多操作"));
        connect(nextBtn, &QPushButton::clicked, this, [this]() { emit playNextClicked(m_song); });
        connect(moreBtn, &QPushButton::clicked, this, [this, moreBtn]() {
            emit moreClicked(m_song, moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
        });
        actLay->addWidget(nextBtn);
        actLay->addWidget(moreBtn);
        m_actionsWrap->setVisible(false);
    }
    lay->addWidget(m_actionsWrap);
    applyTheme();
}

void SongRowWidget::setCoverPixmap(const QPixmap& pixmap) { if (m_cover) m_cover->setPixmap(pixmap); }

void SongRowWidget::setActive(bool active) {
    if (m_active == active) return;
    m_active = active;
    applyTheme();
}

void SongRowWidget::applyTheme() {
    if (!m_theme) return;
    const auto& pal = m_theme->palette();
    m_titleLabel->setStyleSheet(QStringLiteral("font-size: %1px; font-weight: %2; color: %3; background: transparent;")
        .arg(m_style == Style::Compact ? 13 : 14)
        .arg(m_active ? 600 : 400)
        .arg(m_active ? pal.accentInk.name() : pal.onSurface.name()));
    m_subtitleLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;")
        .arg(pal.onSurfaceVariant.name()));
    if (m_durationLabel) {
        m_durationLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;")
            .arg(pal.onSurfaceVariant.name()));
    }
    if (m_indexLabel) {
        m_indexLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;")
            .arg(m_active ? pal.accentInk.name() : pal.onSurfaceVariant.name()));
    }
    if (m_vipBadge) {
        m_vipBadge->setStyleSheet(QStringLiteral(
            "font-size: 10px; font-weight: 700; padding: 0px 7px; border-radius: 10px;"
            "background: %1; color: %2;")
            .arg(pal.isDark ? QStringLiteral("rgba(245,158,11,0.20)") : QStringLiteral("rgba(217,119,6,0.14)"),
                 pal.isDark ? QStringLiteral("#FBBF24") : QStringLiteral("#B45309")));
    }
    if (m_sourceBadge) {
        m_sourceBadge->setStyleSheet(QStringLiteral(
            "font-size: 10px; font-weight: 500; padding: 0px 8px; border-radius: 10px; background: %1; color: %2;")
            .arg(pal.surfaceVariant.name(), pal.onSurfaceVariant.name()));
    }
    if (m_checkMark) {
        m_checkMark->setStyleSheet(QStringLiteral("border: none; background: transparent; font-size: 16px; color: %1;")
            .arg(m_selected ? pal.accentInk.name() : pal.onSurfaceVariant.name()));
    }
    update();
}

void SongRowWidget::setIndexBadge(int oneBasedIndex) {
    m_indexLabel->setText(QString::number(oneBasedIndex));
    m_indexLabel->show();
}

void SongRowWidget::setSelectionMode(bool enabled) {
    m_selectionMode = enabled;
    if (m_checkMark) m_checkMark->setVisible(enabled);
    if (m_actionsWrap) m_actionsWrap->setVisible(!enabled && m_hovered && m_style != Style::Compact);
}

void SongRowWidget::setSelected(bool selected) {
    m_selected = selected;
    if (m_checkMark) {
        m_checkMark->setText(selected ? QStringLiteral("●") : QStringLiteral("○"));
        if (m_theme) {
            m_checkMark->setStyleSheet(QStringLiteral("border: none; background: transparent; font-size: 16px; color: %1;")
                                           .arg(selected ? m_theme->palette().accentInk.name()
                                                         : m_theme->palette().onSurfaceVariant.name()));
        }
    }
    update();
}

void SongRowWidget::enterEvent(QEnterEvent*) {
    m_hovered = true;
    if (m_actionsWrap && !m_selectionMode && m_style != Style::Compact) m_actionsWrap->setVisible(true);
    update();
}
void SongRowWidget::leaveEvent(QEvent*) {
    m_hovered = false;
    m_pressed = false;
    if (m_actionsWrap && m_style != Style::Compact) m_actionsWrap->setVisible(false);
    update();
}

void SongRowWidget::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
    } else {
        QWidget::mousePressEvent(e);
    }
}

void SongRowWidget::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        const bool wasPressed = m_pressed;
        m_pressed = false;
        update();
        if (wasPressed && rect().contains(e->position().toPoint())) {
            if (m_selectionMode) emit selectionToggled(m_song);
            else emit clicked(m_song);
        }
    } else {
        QWidget::mouseReleaseEvent(e);
    }
}

void SongRowWidget::contextMenuEvent(QContextMenuEvent* e) {
    emit moreClicked(m_song, e->globalPos());
}

void SongRowWidget::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();
    const int rad = (m_style == Style::Queue) ? AppShapes::Large : AppShapes::Small;
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

    if (m_active || m_selected) {
        p.setBrush(ThemeManager::withAlpha(pal.primary, m_pressed ? 0.18 : 0.13));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(r, rad, rad);
    } else if (m_hovered || m_pressed) {
        p.setBrush(ThemeManager::withAlpha(pal.onBackground, m_pressed ? 0.09 : 0.055));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(r, rad, rad);
    }
}

// ---------------------------------------------------------------------------
// PlaylistCardWidget
// ---------------------------------------------------------------------------
PlaylistCardWidget::PlaylistCardWidget(const Playlist& playlist, ThemeManager* theme, Mode mode, int coverSize, QWidget* parent)
    : QWidget(parent), m_playlist(playlist), m_theme(theme), m_mode(mode) {
    setCursor(Qt::PointingHandCursor);

    const bool compact = (m_mode == Mode::Card) && (coverSize <= 132);
    if (m_mode == Mode::Card) {
        const int playSize = compact ? 30 : 34;
        const int titleHeight = compact ? 38 : 44;
        setFixedSize(coverSize + 12, coverSize + titleHeight + 42);
        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(6, 6, 6, 8);
        lay->setSpacing(4);

        auto* artWrap = new QWidget(this);
        artWrap->setFixedSize(coverSize, coverSize);
        m_cover = new RoundedCoverWidget(m_theme, coverSize, false, artWrap);
        m_cover->setFallbackTitle(m_playlist.nameQ());
        m_cover->move(0, 0);

        m_playBtn = new ArrisIconButton(ArrisIcon::Play, m_theme, playSize, true, artWrap);
        m_playBtn->move(coverSize - playSize - 8, coverSize - playSize - 8);
        connect(m_playBtn, &QPushButton::clicked, this, [this]() { emit playClicked(m_playlist); });
        lay->addWidget(artWrap);
        lay->addSpacing(2);

        m_title = new QLabel(m_playlist.nameQ(), this);
        m_title->setWordWrap(true);
        m_title->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        m_title->setFixedHeight(titleHeight);
        lay->addWidget(m_title);

        m_subtitle = new QLabel(QStringLiteral("%1 首").arg(m_playlist.trackCount), this);
        m_subtitle->setFixedHeight(18);
        lay->addWidget(m_subtitle);
    } else {
        const int listCover = (coverSize > 0 && coverSize <= 96) ? coverSize : 52;
        setFixedHeight(std::max(72, listCover + 16));
        auto* lay = new QHBoxLayout(this);
        lay->setContentsMargins(10, 8, 12, 8);
        lay->setSpacing(12);

        m_cover = new RoundedCoverWidget(m_theme, listCover, false, this);
        m_cover->setFallbackTitle(m_playlist.nameQ());
        lay->addWidget(m_cover);

        auto* textCol = new QVBoxLayout();
        textCol->setSpacing(2);
        m_title = new QLabel(m_playlist.nameQ(), this);
        m_subtitle = new QLabel(QStringLiteral("%1 首").arg(m_playlist.trackCount), this);
        textCol->addWidget(m_title);
        textCol->addWidget(m_subtitle);
        lay->addLayout(textCol, 1);

        m_playBtn = new ArrisIconButton(ArrisIcon::Play, m_theme, 36, true, this);
        connect(m_playBtn, &QPushButton::clicked, this, [this]() { emit playClicked(m_playlist); });
        lay->addWidget(m_playBtn);
    }

    auto applyStyle = [this, compact]() {
        if (!m_theme) return;
        const auto& pal = m_theme->palette();
        const int titlePx = compact ? 13 : 14;
        const int subPx = compact ? 11 : 12;
        m_title->setStyleSheet(QStringLiteral("font-size: %1px; font-weight: 600; color: %2; background: transparent;")
                                   .arg(titlePx)
                                   .arg(pal.onSurface.name()));
        m_subtitle->setStyleSheet(QStringLiteral("font-size: %1px; color: %2; background: transparent;")
                                      .arg(subPx)
                                      .arg(pal.onSurfaceVariant.name()));
    };
    applyStyle();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, applyStyle);
    }
}

void PlaylistCardWidget::setCoverPixmap(const QPixmap& pixmap) { if (m_cover) m_cover->setPixmap(pixmap); }
void PlaylistCardWidget::setSubtitle(const QString& text) { if (m_subtitle) m_subtitle->setText(text); }
void PlaylistCardWidget::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void PlaylistCardWidget::leaveEvent(QEvent*) { m_hovered = false; m_pressed = false; update(); }
void PlaylistCardWidget::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
    } else {
        QWidget::mousePressEvent(e);
    }
}
void PlaylistCardWidget::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        const bool wasPressed = m_pressed;
        m_pressed = false;
        update();
        if (wasPressed && rect().contains(e->position().toPoint())) {
            emit opened(m_playlist);
        }
    } else {
        QWidget::mouseReleaseEvent(e);
    }
}
void PlaylistCardWidget::contextMenuEvent(QContextMenuEvent* e) {
    emit contextMenuRequested(m_playlist, e->globalPos());
    e->accept();
}
void PlaylistCardWidget::paintEvent(QPaintEvent*) {
    if (!m_theme || (!m_hovered && !m_pressed)) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(ThemeManager::withAlpha(m_theme->palette().onBackground, m_pressed ? 0.09 : 0.055));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), AppShapes::Large, AppShapes::Large);
}

// ---------------------------------------------------------------------------
// QrCodeWidget
// ---------------------------------------------------------------------------
QrCodeWidget::QrCodeWidget(int sizePx, QWidget* parent) : QWidget(parent), m_sizePx(sizePx) {
    setFixedSize(sizePx, sizePx);
}

void QrCodeWidget::setQrText(const QString& text) {
    m_fallbackText.clear();
    if (text.isEmpty()) { m_pixmap = QPixmap(); update(); return; }
    const QByteArray utf8 = text.toUtf8();
    QRcode* qr = QRcode_encodeString(utf8.constData(), 0, QR_ECLEVEL_M, QR_MODE_8, 1);
    if (!qr) {
        m_pixmap = QPixmap();
        m_fallbackText = QStringLiteral("二维码生成失败");
        update();
        return;
    }
    const int margin = 3;
    const int dim = qr->width + margin * 2;
    QImage img(dim, dim, QImage::Format_RGB32);
    img.fill(Qt::white);
    for (int y = 0; y < qr->width; ++y) {
        for (int x = 0; x < qr->width; ++x) {
            if (qr->data[y * qr->width + x] & 1) {
                img.setPixelColor(x + margin, y + margin, Qt::black);
            }
        }
    }
    QRcode_free(qr);
    m_pixmap = QPixmap::fromImage(img.scaled(m_sizePx, m_sizePx, Qt::KeepAspectRatio, Qt::FastTransformation));
    update();
}

void QrCodeWidget::setQrPixmap(const QPixmap& pixmap) {
    m_fallbackText.clear();
    m_pixmap = pixmap;
    update();
}

void QrCodeWidget::clearQr() {
    m_pixmap = QPixmap();
    m_fallbackText.clear();
    update();
}

void QrCodeWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::white);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(rect(), AppShapes::Medium, AppShapes::Medium);
    if (!m_pixmap.isNull()) {
        const QPixmap scaled = m_pixmap.scaled(width() - 16, height() - 16, Qt::KeepAspectRatio, Qt::FastTransformation);
        p.drawPixmap((width() - scaled.width()) / 2, (height() - scaled.height()) / 2, scaled);
    } else if (!m_fallbackText.isEmpty()) {
        p.setPen(Qt::black);
        p.drawText(rect(), Qt::AlignCenter, m_fallbackText);
    }
}

// ---------------------------------------------------------------------------
// ArrisBackButton — circular 42x42 MetroIconButtonSurface back button
// ---------------------------------------------------------------------------
ArrisBackButton::ArrisBackButton(ThemeManager* theme,
                                 const QString& tooltip,
                                 int sizePx,
                                 QWidget* parent)
    : QAbstractButton(parent), m_theme(theme), m_sizePx(sizePx) {
    setFixedSize(sizePx, sizePx);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setToolTip(tooltip);
    setAccessibleName(tooltip);
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
    }
}

void ArrisBackButton::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void ArrisBackButton::leaveEvent(QEvent*) { m_hovered = false; update(); }

void ArrisBackButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    const QRectF r = QRectF(rect()).adjusted(0.8, 0.8, -0.8, -0.8);

    QColor bg = ThemeManager::lerpColor(pal.surface, pal.primary, pal.isDark ? 0.02 : 0.01);
    if (isDown()) {
        bg = ThemeManager::lerpColor(bg, pal.onBackground, 0.12);
    } else if (m_hovered) {
        bg = ThemeManager::lerpColor(bg, pal.onBackground, 0.06);
    }

    p.setBrush(bg);
    p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, pal.isDark ? 0.09 : 0.08), 0.9));
    p.drawEllipse(r);

    const double iconPx = m_sizePx * 0.46;
    const QRectF iconRect(r.center().x() - iconPx * 0.5 - 0.8,
                          r.center().y() - iconPx * 0.5,
                          iconPx, iconPx);
    ArrisIcons::draw(p, ArrisIcon::ChevronLeft, iconRect, pal.onBackground, 2.0);
}

// ---------------------------------------------------------------------------
// ArrisSectionLabel
// ---------------------------------------------------------------------------
ArrisSectionLabel::ArrisSectionLabel(const QString& text, ThemeManager* theme, QWidget* parent)
    : QLabel(text, parent), m_theme(theme) {
    setContentsMargins(4, 8, 4, 2);
    applyTheme();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &ArrisSectionLabel::applyTheme);
    }
}

void ArrisSectionLabel::applyTheme() {
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    setStyleSheet(
        QStringLiteral("font-size: 12px; font-weight: 600; color: %1; background: transparent;")
            .arg(pal.onSurfaceVariant.name()));
}

// ---------------------------------------------------------------------------
// ArrisSettingsNavRow
// ---------------------------------------------------------------------------
ArrisSettingsNavRow::ArrisSettingsNavRow(ArrisIcon icon,
                                         const QString& title,
                                         const QString& subtitle,
                                         ThemeManager* theme,
                                         bool showDivider,
                                         QWidget* parent)
    : QWidget(parent), m_theme(theme), m_icon(icon), m_showDivider(showDivider) {
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(64);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(16, 13, 16, 13);
    row->setSpacing(14);

    m_iconBadge = new QWidget(this);
    m_iconBadge->setFixedSize(36, 36);
    m_iconBadge->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    auto* badgeLay = new QHBoxLayout(m_iconBadge);
    badgeLay->setContentsMargins(0, 0, 0, 0);
    m_iconWidget = new ArrisVectorIcon(m_icon, m_theme, 20, true, m_iconBadge);
    m_iconWidget->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    badgeLay->addWidget(m_iconWidget, 0, Qt::AlignCenter);

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);
    m_titleLabel = new QLabel(title, this);
    m_titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_titleLabel->setWordWrap(true);
    m_subtitleLabel = new QLabel(subtitle, this);
    m_subtitleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_subtitleLabel->setWordWrap(true);
    m_subtitleLabel->setVisible(!subtitle.trimmed().isEmpty());
    textCol->addWidget(m_titleLabel);
    textCol->addWidget(m_subtitleLabel);

    m_chevron = new ArrisVectorIcon(ArrisIcon::ChevronRight, m_theme, 18, false, this);
    m_chevron->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    row->addWidget(m_iconBadge, 0, Qt::AlignVCenter);
    row->addLayout(textCol, 1);
    row->addWidget(m_chevron, 0, Qt::AlignVCenter);

    applyTheme();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &ArrisSettingsNavRow::applyTheme);
    }
}

void ArrisSettingsNavRow::setTitle(const QString& title) { m_titleLabel->setText(title); }
void ArrisSettingsNavRow::setSubtitle(const QString& subtitle) {
    m_subtitleLabel->setText(subtitle);
    m_subtitleLabel->setVisible(!subtitle.trimmed().isEmpty());
}
void ArrisSettingsNavRow::setShowDivider(bool show) { m_showDivider = show; update(); }

void ArrisSettingsNavRow::applyTheme() {
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    if (m_iconBadge) {
        const QColor badgeBg = ThemeManager::withAlpha(pal.primary, pal.isDark ? 0.11 : 0.09);
        m_iconBadge->setStyleSheet(
            QStringLiteral("background: %1; border-radius: %2px;")
                .arg(badgeBg.name(QColor::HexArgb))
                .arg(AppShapes::Small));
    }
    if (m_iconWidget) m_iconWidget->setColor(pal.accentInk);
    if (m_titleLabel) {
        m_titleLabel->setStyleSheet(
            QStringLiteral("font-size: 15px; font-weight: 500; color: %1; background: transparent;")
                .arg(pal.onBackground.name()));
    }
    if (m_subtitleLabel) {
        m_subtitleLabel->setStyleSheet(
            QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                .arg(pal.onSurfaceVariant.name()));
    }
    if (m_chevron) {
        m_chevron->setColor(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.72));
    }
    update();
}

void ArrisSettingsNavRow::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void ArrisSettingsNavRow::leaveEvent(QEvent*) { m_hovered = false; m_pressed = false; update(); }
void ArrisSettingsNavRow::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
    } else {
        QWidget::mousePressEvent(e);
    }
}
void ArrisSettingsNavRow::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        const bool fire = m_pressed && rect().contains(e->position().toPoint());
        m_pressed = false;
        update();
        if (fire) emit clicked();
    } else {
        QWidget::mouseReleaseEvent(e);
    }
}

void ArrisSettingsNavRow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    if (m_hovered || m_pressed) {
        p.setPen(Qt::NoPen);
        p.setBrush(ThemeManager::withAlpha(pal.onBackground, m_pressed ? 0.08 : 0.04));
        p.drawRoundedRect(QRectF(rect()).adjusted(4.0, 2.0, -4.0, -2.0),
                          AppShapes::Medium, AppShapes::Medium);
    }
    if (m_showDivider) {
        p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.07), 0.75));
        p.drawLine(QPointF(66.0, height() - 0.5), QPointF(width() - 16.0, height() - 0.5));
    }
}

// ---------------------------------------------------------------------------
// ArrisSwitchRow
// ---------------------------------------------------------------------------
ArrisSwitchRow::ArrisSwitchRow(const QString& title,
                               const QString& description,
                               ThemeManager* theme,
                               bool checked,
                               QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(56);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 12, 16, 12);
    outer->setSpacing(4);

    auto* topRow = new QHBoxLayout();
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(16);

    m_titleLabel = new QLabel(title, this);
    m_titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_titleLabel->setWordWrap(true);

    m_switch = new ArrisToggleSwitch(m_theme, checked, this);
    connect(m_switch, &QAbstractButton::toggled, this, &ArrisSwitchRow::toggled);

    topRow->addWidget(m_titleLabel, 1);
    topRow->addWidget(m_switch, 0, Qt::AlignVCenter);
    outer->addLayout(topRow);

    m_descLabel = new QLabel(description, this);
    m_descLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_descLabel->setWordWrap(true);
    m_descLabel->setVisible(!description.trimmed().isEmpty());
    outer->addWidget(m_descLabel);

    applyTheme();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &ArrisSwitchRow::applyTheme);
    }
}

bool ArrisSwitchRow::isChecked() const noexcept { return m_switch && m_switch->isChecked(); }
void ArrisSwitchRow::setChecked(bool checked) {
    if (m_switch) m_switch->setChecked(checked);
}
void ArrisSwitchRow::setRowEnabled(bool enabled) {
    m_rowEnabled = enabled;
    setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (m_switch) m_switch->setEnabled(enabled);
    applyTheme();
}
void ArrisSwitchRow::setDescription(const QString& description) {
    m_descLabel->setText(description);
    m_descLabel->setVisible(!description.trimmed().isEmpty());
}
void ArrisSwitchRow::setShowDivider(bool show) { m_showDivider = show; update(); }

void ArrisSwitchRow::applyTheme() {
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    const QColor titleCol = m_rowEnabled ? pal.onBackground : pal.onSurfaceVariant;
    if (m_titleLabel) {
        m_titleLabel->setStyleSheet(
            QStringLiteral("font-size: 14px; font-weight: 500; color: %1; background: transparent;")
                .arg(titleCol.name()));
    }
    if (m_descLabel) {
        m_descLabel->setStyleSheet(
            QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                .arg(pal.onSurfaceVariant.name()));
    }
    update();
}

void ArrisSwitchRow::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void ArrisSwitchRow::leaveEvent(QEvent*) { m_hovered = false; m_pressed = false; update(); }
void ArrisSwitchRow::mousePressEvent(QMouseEvent* e) {
    if (m_rowEnabled && e->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
    } else {
        QWidget::mousePressEvent(e);
    }
}
void ArrisSwitchRow::mouseReleaseEvent(QMouseEvent* e) {
    if (m_rowEnabled && e->button() == Qt::LeftButton) {
        const bool fire = m_pressed && rect().contains(e->position().toPoint());
        m_pressed = false;
        update();
        if (fire && m_switch) {
            m_switch->setChecked(!m_switch->isChecked());
        }
    } else {
        QWidget::mouseReleaseEvent(e);
    }
}

void ArrisSwitchRow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    if (m_rowEnabled && (m_hovered || m_pressed)) {
        p.setPen(Qt::NoPen);
        p.setBrush(ThemeManager::withAlpha(pal.onBackground, m_pressed ? 0.075 : 0.035));
        p.drawRoundedRect(QRectF(rect()).adjusted(4.0, 2.0, -4.0, -2.0),
                          AppShapes::Small, AppShapes::Small);
    }
    if (m_showDivider) {
        p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.07), 0.75));
        p.drawLine(QPointF(16.0, height() - 0.5), QPointF(width() - 16.0, height() - 0.5));
    }
}

// ---------------------------------------------------------------------------
// ArrisActionRow
// ---------------------------------------------------------------------------
ArrisActionRow::ArrisActionRow(const QString& label,
                               const QString& subtitle,
                               const QString& trailingText,
                               bool accentLabel,
                               ThemeManager* theme,
                               bool showDivider,
                               QWidget* parent)
    : QWidget(parent),
      m_theme(theme),
      m_accentLabel(accentLabel),
      m_showDivider(showDivider) {
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(54);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(16, 12, 16, 12);
    row->setSpacing(12);

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(3);
    m_label = new QLabel(label, this);
    m_label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_label->setWordWrap(true);
    m_subtitle = new QLabel(subtitle, this);
    m_subtitle->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_subtitle->setWordWrap(true);
    m_subtitle->setVisible(!subtitle.trimmed().isEmpty());
    textCol->addWidget(m_label);
    textCol->addWidget(m_subtitle);

    m_trailing = new QLabel(trailingText, this);
    m_trailing->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_trailing->setVisible(!trailingText.isEmpty());

    m_chevron = new ArrisVectorIcon(ArrisIcon::ChevronRight, m_theme, 18, false, this);
    m_chevron->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_chevron->setVisible(trailingText.isEmpty());

    row->addLayout(textCol, 1);
    row->addWidget(m_trailing, 0, Qt::AlignVCenter);
    row->addWidget(m_chevron, 0, Qt::AlignVCenter);

    applyTheme();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &ArrisActionRow::applyTheme);
    }
}

void ArrisActionRow::setLabel(const QString& label) { m_label->setText(label); }
void ArrisActionRow::setSubtitle(const QString& subtitle) {
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.trimmed().isEmpty());
}
void ArrisActionRow::setTrailingText(const QString& trailing) {
    m_trailing->setText(trailing);
    const bool hasText = !trailing.isEmpty();
    m_trailing->setVisible(hasText);
    m_chevron->setVisible(!hasText);
}
void ArrisActionRow::setAccentLabel(bool accent) { m_accentLabel = accent; applyTheme(); }
void ArrisActionRow::setRowEnabled(bool enabled) {
    m_rowEnabled = enabled;
    setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
    applyTheme();
}
void ArrisActionRow::setShowDivider(bool show) { m_showDivider = show; update(); }

void ArrisActionRow::applyTheme() {
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    QColor labelCol = m_accentLabel ? pal.accentInk : pal.onBackground;
    if (!m_rowEnabled) labelCol = pal.onSurfaceVariant;
    if (m_label) {
        m_label->setStyleSheet(
            QStringLiteral("font-size: 14px; font-weight: 500; color: %1; background: transparent;")
                .arg(labelCol.name()));
    }
    if (m_subtitle) {
        m_subtitle->setStyleSheet(
            QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                .arg(pal.onSurfaceVariant.name()));
    }
    if (m_trailing) {
        m_trailing->setStyleSheet(
            QStringLiteral("font-size: 13px; font-weight: 500; color: %1; background: transparent;")
                .arg(m_rowEnabled ? pal.accentInk.name() : pal.onSurfaceVariant.name()));
    }
    if (m_chevron) {
        m_chevron->setColor(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.72));
    }
    update();
}

void ArrisActionRow::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void ArrisActionRow::leaveEvent(QEvent*) { m_hovered = false; m_pressed = false; update(); }
void ArrisActionRow::mousePressEvent(QMouseEvent* e) {
    if (m_rowEnabled && e->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
    } else {
        QWidget::mousePressEvent(e);
    }
}
void ArrisActionRow::mouseReleaseEvent(QMouseEvent* e) {
    if (m_rowEnabled && e->button() == Qt::LeftButton) {
        const bool fire = m_pressed && rect().contains(e->position().toPoint());
        m_pressed = false;
        update();
        if (fire) emit clicked();
    } else {
        QWidget::mouseReleaseEvent(e);
    }
}

void ArrisActionRow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    if (m_rowEnabled && (m_hovered || m_pressed)) {
        p.setPen(Qt::NoPen);
        p.setBrush(ThemeManager::withAlpha(pal.onBackground, m_pressed ? 0.075 : 0.035));
        p.drawRoundedRect(QRectF(rect()).adjusted(4.0, 2.0, -4.0, -2.0),
                          AppShapes::Small, AppShapes::Small);
    }
    if (m_showDivider) {
        p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.07), 0.75));
        p.drawLine(QPointF(16.0, height() - 0.5), QPointF(width() - 16.0, height() - 0.5));
    }
}

// ---------------------------------------------------------------------------
// ArrisCacheUsageLine
// ---------------------------------------------------------------------------
ArrisCacheUsageLine::ArrisCacheUsageLine(const QString& label,
                                         const QString& value,
                                         ThemeManager* theme,
                                         QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(32, 3, 16, 3);
    row->setSpacing(12);
    m_label = new QLabel(label, this);
    m_value = new QLabel(value, this);
    m_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    row->addWidget(m_label, 1);
    row->addWidget(m_value);
    applyTheme();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &ArrisCacheUsageLine::applyTheme);
    }
}

void ArrisCacheUsageLine::setValue(const QString& value) {
    if (m_value) m_value->setText(value);
}

void ArrisCacheUsageLine::applyTheme() {
    const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
    const QString st = QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                           .arg(pal.onSurfaceVariant.name());
    if (m_label) m_label->setStyleSheet(st);
    if (m_value) m_value->setStyleSheet(st);
}

} // namespace arris
