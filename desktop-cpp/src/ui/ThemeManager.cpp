#include "ui/ThemeManager.hpp"

#include <QApplication>
#include <QFontDatabase>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleHints>
#include <QStyleOption>

#include <algorithm>
#include <cmath>

namespace arris {

namespace {

class ArrisNoFocusStyle final : public QProxyStyle {
public:
    explicit ArrisNoFocusStyle(const QString& key = {}) : QProxyStyle(key) {}

    void drawPrimitive(PrimitiveElement element,
                       const QStyleOption* option,
                       QPainter* painter,
                       const QWidget* widget = nullptr) const override {
        if (element == PE_FrameFocusRect) return;
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
};

double linearize(double channel) noexcept {
    return (channel <= 0.03928)
        ? (channel / 12.92)
        : std::pow((channel + 0.055) / 1.055, 2.4);
}

QColor argb(uint32_t hex) noexcept {
    return QColor(static_cast<int>((hex >> 16) & 0xFF),
                  static_cast<int>((hex >> 8) & 0xFF),
                  static_cast<int>(hex & 0xFF),
                  static_cast<int>((hex >> 24) & 0xFF));
}

} // namespace

ThemeManager::ThemeManager(QObject* parent) : QObject(parent) {
#ifdef Q_OS_MACOS
    m_fontFamilies = QStringLiteral(R"("PingFang SC", "Helvetica Neue", sans-serif)");
#elif defined(Q_OS_WIN)
    // Resolve the CJK face during theme setup so the first painted playlist
    // does not have to discover the font database and substitute missing faces.
    m_fontFamilies = QStringLiteral(R"("Segoe UI", sans-serif)");
    for (const auto& family : {QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Microsoft YaHei"),
                               QStringLiteral("Noto Sans CJK SC"), QStringLiteral("Source Han Sans SC"),
                               QStringLiteral("DengXian"), QStringLiteral("MiSans")}) {
        if (QFontDatabase::hasFamily(family)) {
            m_fontFamilies.prepend(QStringLiteral("\"%1\", ").arg(family));
            break;
        }
    }
#else
    m_fontFamilies = QStringLiteral(R"("Noto Sans CJK SC", "Source Han Sans SC", "MiSans", "WenQuanYi Micro Hei", sans-serif)");
#endif
    recomputePalette();
}

const std::array<AccentPreset, 6>& ThemeManager::accentPresets() {
    static const std::array<AccentPreset, 6> presets = {{
        {QStringLiteral("云杉"), argb(0xFF274B36), argb(0xFF8DE2BF)},
        {QStringLiteral("钴蓝"), argb(0xFF3B82F6), argb(0xFF3B82F6)},
        {QStringLiteral("绯红"), argb(0xFFEF4444), argb(0xFFEF4444)},
        {QStringLiteral("琥珀"), argb(0xFFF59E0B), argb(0xFFF59E0B)},
        {QStringLiteral("堇紫"), argb(0xFF8B5CF6), argb(0xFF8B5CF6)},
        {QStringLiteral("素白"), argb(0xFF202A23), argb(0xFFFFFFFF)},
    }};
    return presets;
}

double ThemeManager::relativeLuminance(const QColor& c) noexcept {
    return 0.2126 * linearize(c.redF())
         + 0.7152 * linearize(c.greenF())
         + 0.0722 * linearize(c.blueF());
}

double ThemeManager::contrastRatio(const QColor& fg, const QColor& bg) noexcept {
    const double l1 = relativeLuminance(fg);
    const double l2 = relativeLuminance(bg);
    const double hi = std::max(l1, l2);
    const double lo = std::min(l1, l2);
    return (hi + 0.05) / (lo + 0.05);
}

QColor ThemeManager::lerpColor(const QColor& a, const QColor& b, double t) noexcept {
    const double k = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(
        static_cast<float>(a.redF()   + (b.redF()   - a.redF())   * k),
        static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * k),
        static_cast<float>(a.blueF()  + (b.blueF()  - a.blueF())  * k),
        static_cast<float>(a.alphaF() + (b.alphaF() - a.alphaF()) * k)
    );
}

QColor ThemeManager::withAlpha(const QColor& c, double alpha) noexcept {
    QColor out = c;
    out.setAlphaF(static_cast<float>(std::clamp(alpha, 0.0, 1.0)));
    return out;
}

QColor ThemeManager::onAccentColor(const QColor& accent) noexcept {
    const QColor white(255, 255, 255);
    const QColor black(0, 0, 0);
    return (contrastRatio(white, accent) >= contrastRatio(black, accent)) ? white : black;
}

QColor ThemeManager::computeAccentInk(const QColor& primary,
                                      const QColor& bg,
                                      const QColor& surface,
                                      const QColor& surfaceHighest,
                                      const QColor& onBg) noexcept {
    constexpr double kMinContrast = 4.5;
    if (contrastRatio(primary, bg) >= kMinContrast &&
        contrastRatio(primary, surface) >= kMinContrast &&
        contrastRatio(primary, surfaceHighest) >= kMinContrast) {
        return primary;
    }
    return onBg;
}

QColor ThemeManager::processAccentColor(const QColor& raw, bool isDark) noexcept {
    if (!raw.isValid()) return {};
    float h = 0.0f, s = 0.0f, v = 0.0f;
    raw.getHsvF(&h, &s, &v);
    if (s < 0.08f) return {}; // grayscale fallback to preset
    s = std::min(s, 0.60f);
    if (isDark) {
        v = std::clamp(v, 0.55f, 0.85f); // legible on dark charcoal
    } else {
        v = std::clamp(v, 0.35f, 0.55f);
    }
    if (h < 0.0f) h = 0.0f;
    return QColor::fromHsvF(h, s, v);
}

QColor ThemeManager::extractCoverAccent(const QImage& img, bool isDark) noexcept {
    if (img.isNull()) return {};
    const QImage scaled = img.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGB32);
    double sumR = 0.0, sumG = 0.0, sumB = 0.0, weightSum = 0.0;
    for (int y = 0; y < scaled.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(scaled.constScanLine(y));
        for (int x = 0; x < scaled.width(); ++x) {
            const QColor c(row[x]);
            const float sat = c.hsvSaturationF();
            const float val = c.valueF();
            if (sat < 0.12f || val < 0.12f || val > 0.96f) continue;
            const double w = static_cast<double>(sat * sat) * (1.0 - std::abs(val - 0.55));
            sumR += c.redF() * w;
            sumG += c.greenF() * w;
            sumB += c.blueF() * w;
            weightSum += w;
        }
    }
    if (weightSum < 1e-4) return {};
    const QColor avg = QColor::fromRgbF(
        static_cast<float>(sumR / weightSum),
        static_cast<float>(sumG / weightSum),
        static_cast<float>(sumB / weightSum)
    );
    return processAccentColor(avg, isDark);
}

QColor ThemeManager::vinylLabelColor(const QString& title) noexcept {
    static constexpr std::array<uint32_t, 4> labels = {
        0xFFFFB887,
        0xFFC4B0EF,
        0xFF9FCFE6,
        0xFF8EDABE,
    };
    uint32_t hash = 2166136261u;
    for (const QChar ch : title) {
        hash ^= static_cast<uint32_t>(ch.unicode());
        hash *= 16777619u;
    }
    return argb(labels[hash & 3u]);
}

bool ThemeManager::resolveDarkMode() const {
    if (m_themeMode == ThemeMode::Dark) return true;
    if (m_themeMode == ThemeMode::Light) return false;
    if (auto* hints = QGuiApplication::styleHints()) {
        return hints->colorScheme() != Qt::ColorScheme::Light;
    }
    return true;
}

void ThemeManager::setThemeMode(ThemeMode mode) {
    if (m_themeMode == mode) return;
    m_themeMode = mode;
    recomputePalette();
    applyToApplication();
    emit themeChanged();
}

void ThemeManager::setAccentIndex(int index) {
    const int clamped = std::clamp(index, 0, 5);
    if (m_accentIndex == clamped && m_accentSource == AccentSource::Preset) return;
    m_accentIndex = clamped;
    recomputePalette();
    applyToApplication();
    emit themeChanged();
}

void ThemeManager::setAccentSource(AccentSource source) {
    if (m_accentSource == source) return;
    m_accentSource = source;
    recomputePalette();
    applyToApplication();
    emit themeChanged();
}

void ThemeManager::setCoverImage(const QImage& img) {
    m_coverAccent = extractCoverAccent(img, resolveDarkMode());
    if (m_accentSource == AccentSource::Cover) {
        recomputePalette();
        applyToApplication();
        emit themeChanged();
    }
}

void ThemeManager::recomputePalette() {
    const bool dark = resolveDarkMode();
    ArrisPalette p;
    p.isDark = dark;

    if (dark) {
        p.background              = argb(0xFF0C1114);
        p.surface                 = argb(0xFF182125);
        p.surfaceVariant          = argb(0xFF222F33);
        p.onBackground            = argb(0xFFF1F6F5);
        p.onSurface               = argb(0xFFF1F6F5);
        p.onSurfaceVariant        = argb(0xFFAFBEBF);
        p.surfaceContainerLowest  = argb(0xFF0C1114);
        p.surfaceContainerLow     = argb(0xFF11191C);
        p.surfaceContainerHigh    = argb(0xFF202C30);
        p.surfaceContainerHighest = argb(0xFF2B383C);
        p.outline                 = argb(0xFF778988);
        p.outlineVariant          = argb(0xFF314043);
        p.pressTint               = argb(0x22FFFFFF);
    } else {
        p.background              = argb(0xFFF5F5F0);
        p.surface                 = argb(0xFFFFFEFA);
        p.surfaceVariant          = argb(0xFFECEFE5);
        p.onBackground            = argb(0xFF202A23);
        p.onSurface               = argb(0xFF202A23);
        p.onSurfaceVariant        = argb(0xFF606A5D);
        p.surfaceContainerLowest  = argb(0xFFF5F5F0);
        p.surfaceContainerLow     = argb(0xFFF0F1EA);
        p.surfaceContainerHigh    = argb(0xFFEEF0E7);
        p.surfaceContainerHighest = argb(0xFFE5E9DD);
        p.outline                 = argb(0xFF87917F);
        p.outlineVariant          = argb(0xFFD9DED2);
        p.pressTint               = argb(0x14000000);
    }

    const auto& preset = accentPresets()[static_cast<size_t>(std::clamp(m_accentIndex, 0, 5))];
    QColor primary = dark ? preset.darkHex : preset.lightHex;
    if (m_accentSource == AccentSource::Cover && m_coverAccent.isValid()) {
        primary = m_coverAccent;
    } else if (m_accentSource == AccentSource::System && qApp) {
        const QColor sys = processAccentColor(qApp->palette().color(QPalette::Highlight), dark);
        if (sys.isValid()) primary = sys;
    }

    p.primary = primary;
    p.onPrimary = onAccentColor(primary);
    p.accentInk = computeAccentInk(primary, p.background, p.surface, p.surfaceContainerHighest, p.onBackground);
    p.pine = lerpColor(argb(0xFF113C31), primary, 0.19);
    m_palette = p;
}

void ThemeManager::applyToApplication() {
    auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (!app) return;

    if (!app->property("_arris_no_focus_style").toBool() &&
        dynamic_cast<ArrisNoFocusStyle*>(app->style()) == nullptr) {
        const QString baseKey = app->style() ? app->style()->name() : QString();
        app->setProperty("_arris_no_focus_style", true);
        app->setStyle(new ArrisNoFocusStyle(baseKey));
    }

    QPalette qp;
    qp.setColor(QPalette::Window, m_palette.background);
    qp.setColor(QPalette::WindowText, m_palette.onBackground);
    qp.setColor(QPalette::Base, m_palette.surface);
    qp.setColor(QPalette::AlternateBase, m_palette.surfaceContainerLow);
    qp.setColor(QPalette::Text, m_palette.onSurface);
    qp.setColor(QPalette::Button, m_palette.surfaceVariant);
    qp.setColor(QPalette::ButtonText, m_palette.onSurface);
    qp.setColor(QPalette::Highlight, m_palette.primary);
    qp.setColor(QPalette::HighlightedText, m_palette.onPrimary);
    qp.setColor(QPalette::ToolTipBase, m_palette.surfaceContainerHighest);
    qp.setColor(QPalette::ToolTipText, m_palette.onSurface);
    qp.setColor(QPalette::PlaceholderText, m_palette.onSurfaceVariant);
    app->setPalette(qp);
    app->setStyleSheet(buildStylesheet());
}

QString ThemeManager::buildStylesheet() const {
    const auto& p = m_palette;
    const QString scrollHandle = withAlpha(p.onSurfaceVariant, 0.32).name(QColor::HexArgb);
    const QString scrollHover  = withAlpha(p.onSurfaceVariant, 0.52).name(QColor::HexArgb);
    const QString borderCol    = p.outlineVariant.name();
    const QString menuBg       = p.surfaceContainerHighest.name();

    return QStringLiteral(R"(
        QWidget {
            color: %1;
            font-family: %11;
            font-size: 14px;
        }
        QPushButton, QAbstractButton, QSlider, QCheckBox, QScrollArea, QListView {
            outline: none;
        }
        QToolTip {
            background-color: %2;
            color: %1;
            border: 1px solid %3;
            border-radius: 8px;
            padding: 6px 10px;
        }
        QMenu {
            background-color: %2;
            color: %1;
            border: 1px solid %3;
            border-radius: 12px;
            padding: 6px;
        }
        QMenu::item {
            padding: 8px 18px 8px 14px;
            border-radius: 8px;
        }
        QMenu::item:selected {
            background-color: %4;
            color: %5;
        }
        QMenu::separator {
            height: 1px;
            background-color: %3;
            margin: 4px 10px;
        }
        QScrollArea {
            background: transparent;
            border: none;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 8px;
            margin: 4px 2px 4px 0px;
        }
        QScrollBar::handle:vertical {
            background: %6;
            border-radius: 3px;
            min-height: 28px;
        }
        QScrollBar::handle:vertical:hover {
            background: %7;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
            background: transparent;
            height: 0px;
        }
        QScrollBar:horizontal {
            background: transparent;
            height: 8px;
            margin: 0px 4px 2px 4px;
        }
        QScrollBar::handle:horizontal {
            background: %6;
            border-radius: 3px;
            min-width: 28px;
        }
        QScrollBar::handle:horizontal:hover {
            background: %7;
        }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
            background: transparent;
            width: 0px;
        }
        QLineEdit, QTextEdit, QPlainTextEdit {
            background-color: %8;
            color: %1;
            border: 1px solid %3;
            border-radius: 12px;
            padding: 8px 12px;
            selection-background-color: %4;
            selection-color: %5;
        }
        QLineEdit:focus, QTextEdit:focus, QPlainTextEdit:focus {
            border: 1.5px solid %9;
        }
        QComboBox {
            background-color: %8;
            color: %1;
            border: 1px solid %3;
            border-radius: 10px;
            padding: 6px 12px;
            min-height: 24px;
        }
        QComboBox::drop-down {
            border: none;
            width: 24px;
        }
        QComboBox QAbstractItemView {
            background-color: %2;
            color: %1;
            border: 1px solid %3;
            border-radius: 10px;
            selection-background-color: %4;
            selection-color: %5;
            outline: none;
        }
        QDialog, QMessageBox {
            background-color: %10;
            color: %1;
        }
        QCheckBox {
            spacing: 8px;
        }
        QSlider::groove:horizontal {
            height: 4px;
            border-radius: 2px;
            background: %3;
        }
        QSlider::sub-page:horizontal {
            border-radius: 2px;
            background: %4;
        }
        QSlider::handle:horizontal {
            width: 14px;
            height: 14px;
            margin: -5px 0;
            border-radius: 7px;
            background: %1;
            border: 2px solid %4;
        }
    )")
        .arg(p.onSurface.name())
        .arg(menuBg)
        .arg(borderCol)
        .arg(p.primary.name())
        .arg(p.onPrimary.name())
        .arg(scrollHandle)
        .arg(scrollHover)
        .arg(p.surface.name())
        .arg(p.accentInk.name())
        .arg(p.surfaceContainerHigh.name())
        .arg(m_fontFamilies);
}

} // namespace arris
