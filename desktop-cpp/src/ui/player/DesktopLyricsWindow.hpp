#pragma once

#include "audio/IAudioEngine.hpp"
#include "core/LyricsEngine.hpp"
#include "core/Models.hpp"
#include "ui/ThemeManager.hpp"

#include <QElapsedTimer>
#include <QPoint>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <cstdint>
#include <optional>
#include <vector>

class QPushButton;

namespace arris {

class DesktopLyricsWindow : public QWidget {
    Q_OBJECT
public:
    explicit DesktopLyricsWindow(ThemeManager* theme, QWidget* parent = nullptr);
    ~DesktopLyricsWindow() override;

    void setSong(const std::optional<SongItem>& song);
    void setLyricBundle(const LyricBundle& bundle);
    void setPositionMs(int64_t posMs);
    void setPlaybackState(PlaybackState state);

    void setLocked(bool locked);
    bool isLocked() const noexcept { return m_locked; }
    void setFontSizePx(int px);
    void setShowTranslation(bool show);
    void restoreGeometryOrCenter(int x, int y, int width);
    void persistGeometryNow();
    void resetPosition();

signals:
    void togglePlayPauseRequested();
    void previousRequested();
    void nextRequested();
    void lockToggled(bool locked);
    void fontSizeChanged(int px);
    void showTranslationChanged(bool show);
    void closedByUser();
    void geometryPersisted(int x, int y, int width);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void moveEvent(QMoveEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    class OverlayIconButton;

    void buildToolbar();
    void updateToolbarVisibility();
    void updateToolbarStyles();
    void updateWindowHeight();
    void applyWindowFlags(bool locked);
    void updateAnimTimerState();
    void schedulePersistGeometry();
    int64_t currentDisplayPosMs() const noexcept;
    bool activeLineHasWords() const noexcept;
    QString fallbackText() const;

    ThemeManager* m_theme = nullptr;
    std::optional<SongItem> m_song;
    LyricBundle m_bundle;
    std::vector<int64_t> m_lineStarts;
    std::vector<QString> m_mappedTranslations;

    PlaybackState m_playbackState = PlaybackState::Stopped;
    int64_t m_posMs = 0;
    int m_activeLine = -1;
    bool m_hasActivePosAdvance = false;
    bool m_locked = false;
    bool m_hovered = false;
    bool m_showTranslation = true;
    int m_fontSizePx = 28;

    // Drag / edge-resize state
    bool m_dragging = false;
    bool m_resizingLeft = false;
    bool m_resizingRight = false;
    QPoint m_dragOffset;
    QPoint m_resizeStartGlobal;
    QRect m_resizeStartGeom;
    bool m_suppressPersist = false;
    bool m_hasExplicitGeometry = false;

    QElapsedTimer m_posClock;
    QTimer* m_animTimer = nullptr;
    QTimer* m_hoverLeaveTimer = nullptr;
    QTimer* m_persistTimer = nullptr;

    // Compact top hover toolbar
    QWidget* m_toolbar = nullptr;
    OverlayIconButton* m_prevBtn = nullptr;
    OverlayIconButton* m_playPauseBtn = nullptr;
    OverlayIconButton* m_nextBtn = nullptr;
    QPushButton* m_fontDownBtn = nullptr;
    QPushButton* m_fontUpBtn = nullptr;
    QPushButton* m_transBtn = nullptr;
    OverlayIconButton* m_lockBtn = nullptr;
    OverlayIconButton* m_closeBtn = nullptr;
};

} // namespace arris
