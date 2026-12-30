#pragma once

#include <QColor>
#include <QImage>
#include <QObject>
#include <QString>

#include <array>

namespace arris {

enum class ThemeMode : int {
    System = 0,
    Dark = 1,
    Light = 2,
};

enum class AccentSource : int {
    Preset = 0,
    Cover = 1,
    System = 2,
};

struct AppShapes {
    static constexpr int ExtraSmall = 4;
    static constexpr int Small = 8;
    static constexpr int Medium = 12;
    static constexpr int Large = 16;
    static constexpr int ExtraLarge = 28;
    static int coverRadius(int edgePx) noexcept { return edgePx >= 160 ? Large : Small; }
};

struct AccentPreset {
    QString name;
    QColor lightHex;
    QColor darkHex;
};

struct ArrisPalette {
    bool isDark = true;
    QColor primary;
    QColor onPrimary;
    QColor background;
    QColor surface;
    QColor surfaceVariant;
    QColor onBackground;
    QColor onSurface;
    QColor onSurfaceVariant;
    QColor surfaceContainerLowest;
    QColor surfaceContainerLow;
    QColor surfaceContainerHigh;
    QColor surfaceContainerHighest;
    QColor outline;
    QColor outlineVariant;
    QColor pressTint;
    QColor accentInk; // guaranteed WCAG >= 4.5 against bg/surface/surfaceContainerHighest
    QColor pine;      // lerp(#113C31, primary, 0.19)
};

class ThemeManager : public QObject {
    Q_OBJECT
public:
    explicit ThemeManager(QObject* parent = nullptr);

    static const std::array<AccentPreset, 6>& accentPresets();

    ThemeMode themeMode() const noexcept { return m_themeMode; }
    int accentIndex() const noexcept { return m_accentIndex; }
    AccentSource accentSource() const noexcept { return m_accentSource; }
    bool isDark() const noexcept { return m_palette.isDark; }
    const ArrisPalette& palette() const noexcept { return m_palette; }

    void setThemeMode(ThemeMode mode);
    void setAccentIndex(int index);
    void setAccentSource(AccentSource source);
    void setCoverImage(const QImage& img);
    void applyToApplication();

    // Pure color math helpers (verified against Arris NcrustColors / ArrisPage.kt)
    static double relativeLuminance(const QColor& c) noexcept;
    static double contrastRatio(const QColor& fg, const QColor& bg) noexcept;
    static QColor lerpColor(const QColor& a, const QColor& b, double t) noexcept;
    static QColor withAlpha(const QColor& c, double alpha) noexcept;
    static QColor onAccentColor(const QColor& accent) noexcept;
    static QColor computeAccentInk(const QColor& primary,
                                   const QColor& bg,
                                   const QColor& surface,
                                   const QColor& surfaceHighest,
                                   const QColor& onBg) noexcept;
    static QColor processAccentColor(const QColor& raw, bool isDark) noexcept;
    static QColor extractCoverAccent(const QImage& img, bool isDark) noexcept;
    static QColor vinylLabelColor(const QString& title) noexcept;

    QString buildStylesheet() const;

signals:
    void themeChanged();

private:
    bool resolveDarkMode() const;
    void recomputePalette();

    ThemeMode m_themeMode = ThemeMode::Dark;
    int m_accentIndex = 0;
    AccentSource m_accentSource = AccentSource::Preset;
    QColor m_coverAccent;
    QString m_fontFamilies;
    ArrisPalette m_palette;
};

} // namespace arris
