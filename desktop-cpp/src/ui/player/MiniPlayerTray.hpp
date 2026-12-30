#pragma once

#include "audio/IAudioEngine.hpp"
#include "core/Models.hpp"
#include "ui/ThemeManager.hpp"

#include <QPixmap>
#include <QString>
#include <QWidget>

#include <cstdint>
#include <optional>

class QLabel;
class QSlider;

namespace arris {

class ArrisIconButton;
class RoundedCoverWidget;
class SlimProgressBar;

class MiniPlayerTray : public QWidget {
    Q_OBJECT
public:
    explicit MiniPlayerTray(ThemeManager* theme, QWidget* parent = nullptr);

    void setSong(const std::optional<SongItem>& song);
    void setCoverPixmap(const QPixmap& pixmap);
    void setLyricLine(const QString& line);
    void setPlaybackState(PlaybackState state);
    void setPosition(int64_t posMs, int64_t durMs);
    void setVolume(int percent);
    void setLiked(bool liked);
    void setDesktopLyricsActive(bool active);

signals:
    void expandRequested(bool openLyrics);
    void togglePlayPauseRequested();
    void previousRequested();
    void nextRequested();
    void seekRequested(qint64 posMs);
    void volumeChanged(int percent);
    void queueToggleRequested();
    void likeToggleRequested();
    void equalizerRequested();
    void desktopLyricsToggleRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    class PlayDiscButton;
    class ClickableTitleLabel;
    class ArtistLyricLine;

    void applyTheme();
    void updateTimeText();
    void updateVolumeIcon();
    void updateArtistLyricLine();

    ThemeManager* m_theme = nullptr;
    std::optional<SongItem> m_song;
    QString m_lyricSnippet;
    PlaybackState m_state = PlaybackState::Stopped;
    int64_t m_posMs = 0;
    int64_t m_durMs = 0;
    int m_volumePercent = 80;
    int m_lastNonZeroVolume = 80;
    bool m_liked = false;
    bool m_desktopLyricsActive = false;
    bool m_coverPressed = false;

    RoundedCoverWidget* m_cover = nullptr;
    ClickableTitleLabel* m_titleLabel = nullptr;
    ArrisIconButton* m_likeBtn = nullptr;
    ArtistLyricLine* m_artistLyricLabel = nullptr;

    PlayDiscButton* m_playBtn = nullptr;
    ArrisIconButton* m_prevBtn = nullptr;
    ArrisIconButton* m_nextBtn = nullptr;
    SlimProgressBar* m_progress = nullptr;
    QLabel* m_posLabel = nullptr;
    QLabel* m_durLabel = nullptr;

    ArrisIconButton* m_eqBtn = nullptr;
    ArrisIconButton* m_desktopLyricsBtn = nullptr;
    ArrisIconButton* m_lyricsBtn = nullptr;
    ArrisIconButton* m_queueBtn = nullptr;
    ArrisIconButton* m_volumeBtn = nullptr;
    QSlider* m_volumeSlider = nullptr;
    ArrisIconButton* m_expandBtn = nullptr;
};

} // namespace arris
