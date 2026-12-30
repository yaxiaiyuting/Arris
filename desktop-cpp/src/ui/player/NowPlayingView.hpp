#pragma once

#include "audio/IAudioEngine.hpp"
#include "core/Models.hpp"
#include "core/QueueEngine.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisIcons.hpp"

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QSize>
#include <QString>
#include <QWidget>

#include <cstdint>
#include <optional>
#include <string_view>

class QBoxLayout;
class QLabel;
class QPushButton;
class QSlider;
class QStackedWidget;

namespace arris {

class ArrisIconButton;
class ArrisSegmentedTabs;
class LyricsCanvasWidget;
class QueuePanel;
class RoundedCoverWidget;
class SlimProgressBar;

class NowPlayingView : public QWidget {
    Q_OBJECT
public:
    explicit NowPlayingView(ThemeManager* theme, QWidget* parent = nullptr);

    void setSong(const std::optional<SongItem>& song);
    void setCoverPixmap(const QPixmap& pixmap);
    void setCoverImage(const QImage& image);
    void setPlaybackState(PlaybackState state);
    void setPosition(int64_t posMs, int64_t durMs);
    void setUrlInfo(const SongUrlResult& info);
    void setPreferredQuality(const QString& level);
    void setQueueMode(QueueMode mode);
    void setVolume(int percent);
    void setLiked(bool liked);
    void showQueueTab();
    void showLyricsTab();

    LyricsCanvasWidget* lyricsCanvas() const noexcept { return m_lyricsCanvas; }
    QueuePanel* queuePanel() const noexcept { return m_queuePanel; }

signals:
    void dismissRequested();
    void togglePlayPauseRequested();
    void previousRequested();
    void nextRequested();
    void seekRequested(qint64 posMs);
    void volumeChanged(int percent);
    void likeToggleRequested();
    void cycleModeRequested();
    void qualitySelected(const QString& level);
    void equalizerRequested();
    void bigScreenToggled(bool bigScreen);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    class PlayDiscButton;
    class CoverGlowFrame;
    class ElidedLabel;

    void applyTheme();
    void updateBackdropSource(const QImage& image);
    void rebuildBackdropCache();
    void updateResponsiveLayout();
    void updateQualityChip();
    void updateContextLabel();
    void updateModeButton();
    void updateVolumeIcon();
    void showQualityMenu();
    void toggleBigScreen();
    static QImage buildBlurredBackdrop(const QImage& source);
    static uint64_t imageFingerprint(const QImage& image) noexcept;
    static QString compactQualityLabel(std::string_view level);
    static ArrisIcon modeIcon(QueueMode mode);
    static QString modeTooltip(QueueMode mode);

    ThemeManager* m_theme = nullptr;
    std::optional<SongItem> m_song;
    SongUrlResult m_urlInfo;
    QString m_preferredQuality;
    PlaybackState m_state = PlaybackState::Stopped;
    QueueMode m_mode = QueueMode::Cycle;
    int64_t m_posMs = 0;
    int64_t m_durMs = 0;
    int m_volumePercent = 80;
    int m_lastNonZeroVolume = 80;
    bool m_liked = false;
    bool m_bigScreen = false;
    bool m_narrowLayout = false;

    QImage m_coverImage;
    QImage m_blurredBackdrop;
    QColor m_coverAccent;

    // Cover deduplication & O(1) pre-composited backdrop cache
    qint64 m_lastCoverPixmapKey = 0;
    qint64 m_lastCoverImageKey = 0;
    uint64_t m_lastCoverFingerprint = 0;
    uint64_t m_coverGen = 0;
    uint64_t m_themeGen = 0;
    QPixmap m_cachedBackdrop;
    QSize m_cachedBackdropSize;
    qreal m_cachedBackdropDpr = 0.0;
    uint64_t m_cachedCoverGen = 0;
    uint64_t m_cachedThemeGen = 0;
    bool m_cachedBackdropDark = false;

    // Top bar
    QWidget* m_topBar = nullptr;
    ArrisIconButton* m_eqBtn = nullptr;
    ElidedLabel* m_contextLabel = nullptr;
    ArrisIconButton* m_bigScreenBtn = nullptr;
    ArrisIconButton* m_dismissBtn = nullptr;

    // Body layout (switches LeftToRight <-> TopToBottom at 760px)
    QBoxLayout* m_bodyLayout = nullptr;

    // Left pane (44%)
    QWidget* m_leftPane = nullptr;
    CoverGlowFrame* m_coverFrame = nullptr;
    RoundedCoverWidget* m_cover = nullptr;
    QWidget* m_infoBlock = nullptr;
    ElidedLabel* m_titleLabel = nullptr;
    ElidedLabel* m_metaLabel = nullptr;
    QLabel* m_sourceBadge = nullptr;
    ArrisIconButton* m_likeBtn = nullptr;

    SlimProgressBar* m_progress = nullptr;
    QLabel* m_posLabel = nullptr;
    QLabel* m_durLabel = nullptr;

    ArrisIconButton* m_modeBtn = nullptr;
    ArrisIconButton* m_prevBtn = nullptr;
    PlayDiscButton* m_playBtn = nullptr;
    ArrisIconButton* m_nextBtn = nullptr;
    QPushButton* m_qualityBtn = nullptr;

    ArrisIconButton* m_volumeBtn = nullptr;
    QSlider* m_volumeSlider = nullptr;

    // Right pane (56%)
    QWidget* m_rightPane = nullptr;
    ArrisSegmentedTabs* m_tabs = nullptr;
    QStackedWidget* m_stack = nullptr;
    LyricsCanvasWidget* m_lyricsCanvas = nullptr;
    QueuePanel* m_queuePanel = nullptr;
};

} // namespace arris
