#pragma once

#include "audio/IAudioEngine.hpp"
#include "core/LyricsEngine.hpp"
#include "core/Models.hpp"
#include "ui/ThemeManager.hpp"

#include <QElapsedTimer>
#include <QImage>
#include <QPointF>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <cstdint>
#include <memory>
#include <vector>

class QPushButton;
class QTextLayout;

namespace arris {

class LyricsCanvasWidget : public QWidget {
    Q_OBJECT
public:
    enum WordAnimMode : int {
        GradientSweep = 0,
        HardCut = 1,
        Off = 2,
    };

    explicit LyricsCanvasWidget(ThemeManager* theme, QWidget* parent = nullptr);
    ~LyricsCanvasWidget() override;

    void setLyricBundle(const LyricBundle& bundle);
    void setPositionMs(int64_t posMs);
    void setPlaybackState(PlaybackState state);
    void setShowTranslation(bool show);
    void setShowRomanization(bool show);
    void setFontScale(double scale);
    void setWordAnimMode(int mode);
    void setEmptyMessage(const QString& msg);
    QString copyLyricsText() const;

    bool showTranslation() const noexcept { return m_showTranslation; }
    bool showRomanization() const noexcept { return m_showRomanization; }
    double fontScale() const noexcept { return m_fontScale; }
    int wordAnimMode() const noexcept { return m_wordAnimMode; }

signals:
    void seekRequested(qint64 timeMs);
    void fontScaleChanged(double scale);
    void translationToggled(bool enabled);
    void romanizationToggled(bool enabled);
    void focusToggleRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    class ToolbarIconButton;

    struct LineLayout {
        int lineIndex = 0;
        int64_t timeMs = 0;
        QString text;
        QString roman;
        QString translation;
        std::unique_ptr<QTextLayout> mainLayout;
        std::unique_ptr<QTextLayout> romanLayout;
        std::unique_ptr<QTextLayout> transLayout;
        double topY = 0.0;
        double mainTopY = 0.0;
        double mainHeight = 0.0;
        double romanTopY = 0.0;
        double romanHeight = 0.0;
        double transTopY = 0.0;
        double transHeight = 0.0;
        double totalHeight = 0.0;
        double breakSpaceAbove = 0.0;
    };

    void buildToolbar();
    void updateToolbarStyle();
    void positionFloatingControls();
    void rebuildLayout();
    void updateTargetScroll(bool immediate = false);
    void updateAnimTimerState();
    void onAnimTick();
    void drawBreakDots(QPainter& p,
                       const KaraokeTimeline::BreakSpan& span,
                       double centerY,
                       double leftX,
                       int64_t displayPosMs,
                       const ArrisPalette& pal) const;
    void drawActiveLineMain(QPainter& p,
                            const LineLayout& entry,
                            const LrcLine& sourceLine,
                            double leftX,
                            double mainY,
                            int64_t displayPosMs,
                            const ArrisPalette& pal) const;
    int hitTestLine(double widgetY) const;
    int64_t currentDisplayPosMs() const noexcept;
    double clampScroll(double y) const noexcept;
    bool hasLiveSweepOrBreak() const noexcept;
    bool activeLineHasWords() const noexcept;
    bool isInActiveBreak(int64_t displayPosMs) const noexcept;

    ThemeManager* m_theme = nullptr;
    LyricBundle m_bundle;
    std::vector<int64_t> m_lineStarts;
    std::vector<KaraokeTimeline::BreakSpan> m_breaks;
    std::vector<LineLayout> m_layouts;
    bool m_layoutDirty = true;

    PlaybackState m_playbackState = PlaybackState::Stopped;
    int64_t m_posMs = 0;
    int m_activeLine = -1;
    int m_hoveredLine = -1;
    bool m_showTranslation = true;
    bool m_showRomanization = false;
    double m_fontScale = 1.0;
    int m_wordAnimMode = GradientSweep;
    QString m_emptyMessage;

    // Click-vs-drag tracking
    QPointF m_pressPos;
    bool m_pressValid = false;

    // Reusable offscreen compositing buffers (zero per-frame heap allocation)
    mutable QImage m_layerBuf;
    mutable QImage m_lineBuf;

    // Smooth scroll & light animation state
    double m_scrollY = 0.0;
    double m_targetScrollY = 0.0;
    double m_contentHeight = 0.0;
    double m_fadeAlpha = 1.0;
    bool m_userScrolling = false;
    bool m_hasActivePosAdvance = false;

    QElapsedTimer m_frameClock;
    QElapsedTimer m_posClock;
    QTimer* m_animTimer = nullptr;
    QTimer* m_resumeTimer = nullptr;
    QTimer* m_copyFeedbackTimer = nullptr;

    // Floating chrome
    QWidget* m_toolbar = nullptr;
    QPushButton* m_scaleDownBtn = nullptr;
    QPushButton* m_scaleUpBtn = nullptr;
    QPushButton* m_transBtn = nullptr;
    QPushButton* m_romanBtn = nullptr;
    ToolbarIconButton* m_copyBtn = nullptr;
    QPushButton* m_returnBtn = nullptr;
    bool m_copiedFlash = false;
};

} // namespace arris
