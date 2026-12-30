#pragma once

#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QRectF>
#include <QWidget>

#include <cstdint>

namespace arris {

class ThemeManager;

enum class ArrisIcon : uint8_t {
    None = 0,
    Home,
    Library,
    Search,
    Stats,
    Together,
    Settings,
    Play,
    Pause,
    Previous,
    Next,
    Shuffle,
    RepeatAll,
    RepeatOne,
    RepeatLine,
    InfinityFm,
    HeartOutline,
    HeartFilled,
    Lyrics,
    Queue,
    Equalizer,
    VolumeHigh,
    VolumeLow,
    VolumeMute,
    Expand,
    Collapse,
    BigScreen,
    Plus,
    MoreHorizontal,
    Trash,
    Close,
    Check,
    ChevronRight,
    ChevronDown,
    ChevronLeft,
    FolderMusic,
    Refresh,
    Copy,
    Download,
    Disc,
    ListView,
    GridView,
    ArrowUp,
    ArrowDown,
    Sun,
    Moon,
    RadioWave,
    Headphones,
    Sparkles,
    DesktopLyrics,
    Lock,
    Unlock,
    Mic,
    AudioWave,
    User,
    Palette,
    PlayCircle,
    Storage,
    Info,
    Tune,
    ArrowRight,
    Edit,
    ClearAll,
    MusicNote,
};

namespace ArrisIcons {

/// Draws a crisp vector icon scaled inside `rect` on a normalized 24x24 grid
/// (1.75 stroke weight, RoundCap & RoundJoin).
void draw(QPainter& p,
          ArrisIcon icon,
          const QRectF& rect,
          const QColor& color,
          double strokeWidth = 1.75);

/// Renders an ArrisIcon into a crisp 2x HiDPI QIcon for QMenu actions.
QIcon toQIcon(ArrisIcon icon,
              const QColor& color,
              int sizePx = 16,
              double strokeWidth = 1.75);

} // namespace ArrisIcons

/// Lightweight widget rendering a single ArrisIcon vector glyph.
class ArrisVectorIcon : public QWidget {
    Q_OBJECT
public:
    explicit ArrisVectorIcon(ArrisIcon icon,
                             ThemeManager* theme,
                             int sizePx = 20,
                             bool accent = false,
                             QWidget* parent = nullptr);

    void setIcon(ArrisIcon icon);
    void setColor(const QColor& color);
    void setUseAccent(bool accent);
    void setStrokeWidth(double width);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ArrisIcon m_icon = ArrisIcon::None;
    ThemeManager* m_theme = nullptr;
    QColor m_explicitColor;
    int m_sizePx = 20;
    bool m_useAccent = false;
    double m_strokeWidth = 1.75;
};

/// Dual overlapping vinyl discs editorial graphic matching Arris Android PairedRecords.
class ArrisPairedRecordsWidget : public QWidget {
    Q_OBJECT
public:
    explicit ArrisPairedRecordsWidget(ThemeManager* theme,
                                      int widthPx = 68,
                                      int heightPx = 44,
                                      QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
};

/// Tinted 44x44 rounded icon badge with multi-bar wave glyph for Private FM.
class ArrisFmWaveBadge : public QWidget {
    Q_OBJECT
public:
    explicit ArrisFmWaveBadge(ThemeManager* theme,
                              int sizePx = 44,
                              QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    int m_sizePx = 44;
};

/// Subtle 3-bar equalizer indicator drawn on the currently playing track row.
class PlayingBarsIndicator : public QWidget {
    Q_OBJECT
public:
    explicit PlayingBarsIndicator(ThemeManager* theme,
                                  int sizePx = 18,
                                  QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
};

/// Static 22-bar sound-wave graphic matching mobile RecordArt.kt:SoundBars.
class ArrisSoundBarsWidget : public QWidget {
    Q_OBJECT
public:
    explicit ArrisSoundBarsWidget(ThemeManager* theme,
                                  int widthPx = 62,
                                  int heightPx = 20,
                                  QWidget* parent = nullptr);

    void setColor(const QColor& color);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    QColor m_explicitColor;
};

/// Static 8-ribbon cubic Bézier wave matching mobile RecordArt.kt:SoundWaves.
class ArrisSoundWavesWidget : public QWidget {
    Q_OBJECT
public:
    explicit ArrisSoundWavesWidget(ThemeManager* theme,
                                   int widthPx = 120,
                                   int heightPx = 36,
                                   QWidget* parent = nullptr);

    void setColor(const QColor& color);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    QColor m_explicitColor;
};

/// Original static RecordSleeve illustration ported from mobile RecordArt.kt.
/// Day scene (sunset + river + pine trees + terracotta vinyl) in Light Mode;
/// Night scene (starry moonlit sky + mint vinyl) in Dark Mode.
class ArrisRecordSleeveWidget : public QWidget {
    Q_OBJECT
public:
    explicit ArrisRecordSleeveWidget(ThemeManager* theme,
                                     int widthPx = 112,
                                     QWidget* parent = nullptr);

    void setWidthPx(int widthPx);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    int m_widthPx = 112;
};

} // namespace arris
