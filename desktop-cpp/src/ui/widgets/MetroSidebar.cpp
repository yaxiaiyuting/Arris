#include "ui/widgets/MetroSidebar.hpp"

#include "ui/widgets/ArrisWidgets.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QVariantAnimation>
#include <QVBoxLayout>

namespace arris {

namespace {

class SidebarNavButton final : public QAbstractButton {
public:
    SidebarNavButton(ArrisIcon icon, const QString& label, ThemeManager* theme, QWidget* parent)
        : QAbstractButton(parent), m_icon(icon), m_theme(theme) {
        setText(label);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedHeight(44);
    }

    void setActive(bool active) {
        if (m_active != active) { m_active = active; update(); }
    }
    void setIconGlyph(ArrisIcon icon) { m_icon = icon; update(); }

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
            p.setBrush(ThemeManager::withAlpha(pal.primary, pal.isDark ? 0.14 : 0.12));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(r, 10.0, 10.0);
        } else if (m_hovered || isDown()) {
            p.setBrush(ThemeManager::withAlpha(pal.onBackground, isDown() ? 0.08 : 0.048));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(r, 10.0, 10.0);
        }

        const QColor fg = m_active ? pal.accentInk : (m_hovered ? pal.onSurface : pal.onSurfaceVariant);
        const QRectF iconRect(14.0, (height() - 19.0) * 0.5, 19.0, 19.0);
        ArrisIcons::draw(p, m_icon, iconRect, fg, m_active ? 2.0 : 1.7);

        QFont f = font();
        f.setPixelSize(14);
        f.setWeight(m_active ? QFont::DemiBold : QFont::Medium);
        p.setFont(f);
        p.setPen(fg);
        p.drawText(QRectF(44.0, 0.0, width() - 52.0, height()), Qt::AlignLeft | Qt::AlignVCenter, text());
    }

private:
    ArrisIcon m_icon;
    ThemeManager* m_theme = nullptr;
    bool m_active = false;
    bool m_hovered = false;
};

} // namespace

MetroSidebar::MetroSidebar(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFixedWidth(204);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 18, 12, 14);
    root->setSpacing(4);

    // Clean brand header (Tux + Arris only — no debug subtitle)
    auto* brandRow = new QHBoxLayout();
    brandRow->setContentsMargins(10, 2, 8, 18);
    brandRow->setSpacing(10);
    auto* tux = new TuxSvgWidget(QStringLiteral(":/icons/tux-launcher.svg"), 30, this);
    auto* appName = new QLabel(QStringLiteral("Arris"), this);
    QFont af = appName->font();
    af.setPixelSize(19);
    af.setWeight(QFont::Bold);
    af.setLetterSpacing(QFont::AbsoluteSpacing, -0.3);
    appName->setFont(af);
    brandRow->addWidget(tux);
    brandRow->addWidget(appName, 1);
    root->addLayout(brandRow);

    struct NavItem { ArrisIcon icon; const char* label; };
    static constexpr NavItem kItems[] = {
        {ArrisIcon::Home,     "发现音乐"},
        {ArrisIcon::Library,  "音乐库"},
        {ArrisIcon::Search,   "搜索"},
        {ArrisIcon::Stats,    "统计"},
        {ArrisIcon::Together, "一起听"},
        {ArrisIcon::Settings, "我的"},
    };

    for (int i = 0; i < 6; ++i) {
        auto* btn = new SidebarNavButton(kItems[i].icon, QString::fromUtf8(kItems[i].label), m_theme, this);
        connect(btn, &QAbstractButton::clicked, this, [this, i]() {
            setCurrentIndex(i, true);
        });
        root->addWidget(btn);
        m_navButtons.push_back(btn);
    }

    root->addStretch(1);

    // Subtle dark/light quick-toggle replacing the old shortcut cheat-sheet
    auto* toggleBtn = new SidebarNavButton(ArrisIcon::Sun, QStringLiteral("浅色外观"), m_theme, this);
    toggleBtn->setFixedHeight(38);
    connect(toggleBtn, &QAbstractButton::clicked, this, &MetroSidebar::themeToggleRequested);
    m_themeToggleBtn = toggleBtn;
    root->addWidget(m_themeToggleBtn);

    auto applyBrand = [this, appName, toggleBtn]() {
        if (!m_theme) return;
        const auto& pal = m_theme->palette();
        appName->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.onSurface.name()));
        toggleBtn->setIconGlyph(pal.isDark ? ArrisIcon::Sun : ArrisIcon::Moon);
        toggleBtn->setText(pal.isDark ? QStringLiteral("浅色外观") : QStringLiteral("暗色外观"));
        updateVisuals();
        update();
    };
    applyBrand();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, applyBrand);
    }
}

double MetroSidebar::targetIndicatorY() const {
    if (m_currentIndex < 0 || m_currentIndex >= static_cast<int>(m_navButtons.size())) return 0.0;
    return m_navButtons[static_cast<size_t>(m_currentIndex)]->geometry().top() + 11.0;
}

void MetroSidebar::snapIndicator() {
    if (m_indicatorAnim) {
        m_indicatorAnim->stop();
        m_indicatorAnim->deleteLater();
        m_indicatorAnim = nullptr;
    }
    m_indicatorY = targetIndicatorY();
    m_indicatorInitialized = true;
    update();
}

void MetroSidebar::setCurrentIndex(int index, bool emitSignal, bool animate) {
    if (index < 0 || index >= static_cast<int>(m_navButtons.size())) return;
    if (m_currentIndex == index) {
        if (!animate) snapIndicator();
        return;
    }
    if (m_indicatorAnim) {
        m_indicatorAnim->stop();
        m_indicatorAnim->deleteLater();
        m_indicatorAnim = nullptr;
    }
    const double startY = m_indicatorInitialized ? m_indicatorY : targetIndicatorY();
    m_currentIndex = index;
    updateVisuals();

    const double endY = targetIndicatorY();
    if (animate && m_indicatorInitialized && isVisible()) {
        auto* anim = new QVariantAnimation(this);
        anim->setDuration(200);
        anim->setStartValue(startY);
        anim->setEndValue(endY);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            m_indicatorY = v.toDouble();
            update();
        });
        connect(anim, &QVariantAnimation::finished, this, [this, anim]() {
            if (m_indicatorAnim == anim) m_indicatorAnim = nullptr;
            anim->deleteLater();
        });
        m_indicatorAnim = anim;
        anim->start();
    } else {
        m_indicatorY = endY;
        m_indicatorInitialized = true;
        update();
    }

    if (emitSignal) emit navigationRequested(m_currentIndex);
}

void MetroSidebar::updateVisuals() {
    for (size_t i = 0; i < m_navButtons.size(); ++i) {
        if (auto* nb = static_cast<SidebarNavButton*>(m_navButtons[i])) {
            nb->setActive(static_cast<int>(i) == m_currentIndex);
        }
    }
}

void MetroSidebar::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = m_theme->palette();
    p.fillRect(rect(), pal.surface);
    p.setPen(QPen(ThemeManager::withAlpha(pal.outlineVariant, 0.72), 0.8));
    p.drawLine(width() - 1, 0, width() - 1, height());

    if (m_currentIndex >= 0 && m_currentIndex < static_cast<int>(m_navButtons.size())) {
        const double y = m_indicatorInitialized ? m_indicatorY : targetIndicatorY();
        if (!m_indicatorInitialized && m_navButtons[static_cast<size_t>(m_currentIndex)]->geometry().top() > 0) {
            m_indicatorY = y;
            m_indicatorInitialized = true;
        }
        const QRectF bar(5.0, y, 3.0, 22.0);
        p.setBrush(pal.accentInk);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(bar, 1.5, 1.5);
    }
}

} // namespace arris
