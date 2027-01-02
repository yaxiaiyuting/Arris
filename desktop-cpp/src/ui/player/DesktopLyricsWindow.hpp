#pragma once

#include "audio/IAudioEngine.hpp"
#include "core/LyricsEngine.hpp"
#include "core/Models.hpp"
#include "ui/ThemeManager.hpp"

#include <QElapsedTimer>
#include <QMetaObject>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <cstdint>
#include <optional>
#include <vector>

class QPushButton;
class QScreen;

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
    void restorePlacementOrDefault(double ratioX,
                                   double ratioY,
                                   int fallbackX,
                                   int fallbackY,
                                   int width,
                                   const QString& screenName = {});
    double ratioX() const noexcept { return m_ratioX; }
    double ratioY() const noexcept { return m_ratioY; }
    QString targetScreenName() const { return m_screenName; }
    QWidget* lockHandleWidget() const noexcept;
    QPoint lockHandleOffset() const noexcept;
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
    void placementPersisted(double ratioX, double ratioY, int x, int y, int width, const QString& screenName);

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
    void closeEvent(QCloseEvent* event) override;

private:
    class OverlayIconButton;
    class LockHandleWindow;

    void buildToolbar();
    void updateToolbarVisibility();
    void updateToolbarStyles();
    void updateWindowHeight();
    void applyInitialWindowFlags();
    void applyInputPassThrough(bool locked);
    void syncLockHandle();
    void requestUnlockFromHandle();
    void updateAnimTimerState();
    void schedulePersistGeometry();
    bool isWaylandLayerShell() const noexcept;
    QScreen* resolveTargetScreen(const QString& screenName, const QPoint& fallbackPoint = {}) const;
    void connectScreenSignals(QScreen* scr);
    void configureWaylandLayerShell(QScreen* scr);
    void updateWaylandMargins(QScreen* scr);
    void applyPlacementFromRatios();
    void syncRatiosFromCurrentPosition();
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
    QPoint m_dragStartLocal;
    bool m_layerDragCommitPending = false;
    QPoint m_resizeStartGlobal;
    QRect m_resizeStartGeom;
    bool m_suppressPersist = false;
    bool m_hasExplicitGeometry = false;

    // Resolution/DPI-independent normalized placement
    double m_ratioX = 0.50;
    double m_ratioY = 0.92;
    int m_desiredWidth = 740;
    QString m_screenName;
    int m_layerMarginLeft = 0;
    int m_layerMarginTop = 0;
    QScreen* m_connectedScreen = nullptr;
    QMetaObject::Connection m_screenGeomConn;

    QElapsedTimer m_posClock;
    QTimer* m_animTimer = nullptr;
    QTimer* m_hoverLeaveTimer = nullptr;
    QTimer* m_persistTimer = nullptr;
    QTimer* m_dragCommitTimer = nullptr;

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
    QPointer<LockHandleWindow> m_lockHandle;
};

} // namespace arris
