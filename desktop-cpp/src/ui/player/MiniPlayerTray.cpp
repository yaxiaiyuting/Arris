#include "ui/player/MiniPlayerTray.hpp"
#include "ui/widgets/ArrisIcons.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QAbstractButton>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace arris {

// ---------------------------------------------------------------------------
// PlayDiscButton — 38px circular primary Play/Pause disc with loading dots
// ---------------------------------------------------------------------------
class MiniPlayerTray::PlayDiscButton : public QAbstractButton {
public:
    PlayDiscButton(ThemeManager* theme, int sizePx, QWidget* parent = nullptr)
        : QAbstractButton(parent), m_theme(theme), m_sizePx(sizePx) {
        setFixedSize(sizePx, sizePx);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

    void setPlaybackState(PlaybackState state) {
        if (m_state == state) return;
        m_state = state;
        update();
    }

    QSize sizeHint() const override { return {m_sizePx, m_sizePx}; }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }

    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_theme->palette();

        const QRectF bounds = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        QColor bg = pal.primary;
        QColor fg = pal.onPrimary;
        if (m_hovered) bg = ThemeManager::lerpColor(bg, fg, 0.10);
        if (isDown()) bg = ThemeManager::lerpColor(bg, fg, 0.18);
        if (!isEnabled()) {
            bg = ThemeManager::withAlpha(bg, 0.45);
            fg = ThemeManager::withAlpha(fg, 0.50);
        }

        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawEllipse(bounds);

        if (m_state == PlaybackState::Loading) {
            p.setBrush(fg);
            const QPointF c = bounds.center();
            const double dotR = std::max(1.8, m_sizePx * 0.048);
            const double step = m_sizePx * 0.14;
            for (int i = -1; i <= 1; ++i) {
                p.drawEllipse(QPointF(c.x() + i * step, c.y()), dotR, dotR);
            }
            return;
        }

        const ArrisIcon icon = (m_state == PlaybackState::Playing) ? ArrisIcon::Pause : ArrisIcon::Play;
        const double edge = m_sizePx * 0.46;
        const double offsetX = (icon == ArrisIcon::Play) ? 0.8 : 0.0;
        const QRectF iconRect(bounds.center().x() - edge * 0.5 + offsetX,
                              bounds.center().y() - edge * 0.5,
                              edge, edge);
        ArrisIcons::draw(p, icon, iconRect, fg, 1.9);
    }

private:
    ThemeManager* m_theme = nullptr;
    int m_sizePx = 38;
    PlaybackState m_state = PlaybackState::Stopped;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// ClickableTitleLabel — elides smoothly while letting heart hug the title
// ---------------------------------------------------------------------------
class MiniPlayerTray::ClickableTitleLabel : public QWidget {
public:
    explicit ClickableTitleLabel(int pixelSize, QFont::Weight weight, QWidget* parent = nullptr)
        : QWidget(parent) {
        QFont f = font();
        f.setPixelSize(pixelSize);
        f.setWeight(weight);
        setFont(f);
        setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        setFixedHeight(QFontMetrics(f).height() + 4);
        setCursor(Qt::PointingHandCursor);
    }

    void setText(const QString& text) {
        if (m_text == text) return;
        m_text = text;
        updateGeometry();
        update();
    }

    void setColor(const QColor& color) {
        if (m_color == color) return;
        m_color = color;
        update();
    }

    void setOnClick(std::function<void()> cb) {
        m_onClick = std::move(cb);
    }

    QSize sizeHint() const override {
        const QFontMetrics fm(font());
        return {std::max(36, fm.horizontalAdvance(m_text) + 2), height()};
    }

    QSize minimumSizeHint() const override {
        return {36, height()};
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            m_pressed = true;
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        const bool wasPressed = m_pressed;
        m_pressed = false;
        if (wasPressed && m_onClick && event->button() == Qt::LeftButton && rect().contains(event->pos())) {
            m_onClick();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void paintEvent(QPaintEvent*) override {
        if (m_text.isEmpty() || width() <= 4) return;
        QPainter p(this);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        QFont f = font();
        if (m_hovered) f.setUnderline(true);
        p.setFont(f);
        p.setPen(m_color);
        const QFontMetrics fm(f);
        p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                   fm.elidedText(m_text, Qt::ElideRight, width()));
    }

private:
    QString m_text;
    QColor m_color = Qt::white;
    bool m_hovered = false;
    bool m_pressed = false;
    std::function<void()> m_onClick;
};

// ---------------------------------------------------------------------------
// ArtistLyricLine — "Artist · <live lyric snippet in accentInk>" on one line
// ---------------------------------------------------------------------------
class MiniPlayerTray::ArtistLyricLine : public QWidget {
public:
    explicit ArtistLyricLine(QWidget* parent = nullptr) : QWidget(parent) {
        QFont f = font();
        f.setPixelSize(12);
        f.setWeight(QFont::Normal);
        setFont(f);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(QFontMetrics(f).height() + 4);
    }

    void setContent(const QString& artist, const QString& lyric) {
        if (m_artist == artist && m_lyric == lyric) return;
        m_artist = artist;
        m_lyric = lyric;
        setCursor(m_lyric.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
        update();
    }

    void setColors(const QColor& artistColor, const QColor& lyricColor) {
        m_artistColor = artistColor;
        m_lyricColor = lyricColor;
        update();
    }

    void setOnLyricClick(std::function<void()> cb) {
        m_onClick = std::move(cb);
    }

    QSize minimumSizeHint() const override { return {40, height()}; }

protected:
    void enterEvent(QEnterEvent*) override {
        if (!m_lyric.isEmpty()) {
            m_hovered = true;
            update();
        }
    }

    void leaveEvent(QEvent*) override {
        if (m_hovered) {
            m_hovered = false;
            update();
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (!m_lyric.isEmpty() && event->button() == Qt::LeftButton) {
            m_pressed = true;
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        const bool wasPressed = m_pressed;
        m_pressed = false;
        if (wasPressed && !m_lyric.isEmpty() && m_onClick &&
            event->button() == Qt::LeftButton && rect().contains(event->pos())) {
            m_onClick();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void paintEvent(QPaintEvent*) override {
        if (width() <= 4 || (m_artist.isEmpty() && m_lyric.isEmpty())) return;
        QPainter p(this);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const QFont baseFont = font();
        const QFontMetrics fm(baseFont);
        const int avail = width();
        double x = 0.0;

        if (m_lyric.isEmpty()) {
            p.setFont(baseFont);
            p.setPen(m_artistColor);
            p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                       fm.elidedText(m_artist, Qt::ElideRight, avail));
            return;
        }

        const QString sep = QStringLiteral(" · ");
        const int sepW = fm.horizontalAdvance(sep);

        if (!m_artist.isEmpty()) {
            const int maxArtistW = std::max(44, std::min(fm.horizontalAdvance(m_artist), avail * 42 / 100));
            const QString drawnArtist = fm.elidedText(m_artist, Qt::ElideRight, maxArtistW);
            const int drawnArtistW = fm.horizontalAdvance(drawnArtist);
            p.setFont(baseFont);
            p.setPen(m_artistColor);
            p.drawText(QRectF(x, 0.0, drawnArtistW + 2, height()),
                       Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, drawnArtist);
            x += drawnArtistW;

            if (avail - x > sepW + 18) {
                p.setPen(ThemeManager::withAlpha(m_artistColor, 0.60));
                p.drawText(QRectF(x, 0.0, sepW + 2, height()),
                           Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, sep);
                x += sepW;
            } else {
                return;
            }
        }

        const int remW = std::max(0, static_cast<int>(avail - x));
        if (remW <= 8) return;

        QFont lf = baseFont;
        lf.setWeight(QFont::Medium);
        if (m_hovered) lf.setUnderline(true);
        const QFontMetrics lfm(lf);
        p.setFont(lf);
        p.setPen(m_lyricColor);
        p.drawText(QRectF(x, 0.0, remW, height()),
                   Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                   lfm.elidedText(m_lyric, Qt::ElideRight, remW));
    }

private:
    QString m_artist;
    QString m_lyric;
    QColor m_artistColor = Qt::gray;
    QColor m_lyricColor = Qt::white;
    bool m_hovered = false;
    bool m_pressed = false;
    std::function<void()> m_onClick;
};

// ---------------------------------------------------------------------------
// MiniPlayerTray — flagship 3-column desktop bar (82px)
// ---------------------------------------------------------------------------
MiniPlayerTray::MiniPlayerTray(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setFixedHeight(82);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(14, 8, 14, 8);
    root->setSpacing(12);

    // ── Left column (stretch 3, min 188px): 54x54 cover + Title+Heart / Artist · Lyric
    auto* leftWrap = new QWidget(this);
    leftWrap->setMinimumWidth(188);
    leftWrap->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* leftLay = new QHBoxLayout(leftWrap);
    leftLay->setContentsMargins(0, 0, 0, 0);
    leftLay->setSpacing(10);

    m_cover = new RoundedCoverWidget(m_theme, 54, false, leftWrap);
    m_cover->setCursor(Qt::PointingHandCursor);
    m_cover->setToolTip(QStringLiteral("展开正在播放"));
    m_cover->installEventFilter(this);
    leftLay->addWidget(m_cover, 0, Qt::AlignVCenter);

    auto* infoCol = new QVBoxLayout();
    infoCol->setContentsMargins(0, 0, 0, 0);
    infoCol->setSpacing(2);

    auto* titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(4);

    m_titleLabel = new ClickableTitleLabel(14, QFont::DemiBold, leftWrap);
    m_titleLabel->setToolTip(QStringLiteral("展开正在播放"));
    m_titleLabel->setText(QStringLiteral("未在播放"));
    m_titleLabel->setOnClick([this]() { emit expandRequested(false); });

    m_likeBtn = new ArrisIconButton(ArrisIcon::HeartOutline, m_theme, 26, false, leftWrap);
    m_likeBtn->setFocusPolicy(Qt::NoFocus);
    m_likeBtn->setStrokeWidth(1.85);
    m_likeBtn->setToolTip(QStringLiteral("喜欢"));
    connect(m_likeBtn, &QPushButton::clicked, this, &MiniPlayerTray::likeToggleRequested);

    titleRow->addWidget(m_titleLabel, 0);
    titleRow->addWidget(m_likeBtn, 0, Qt::AlignVCenter);
    titleRow->addStretch(1);

    m_artistLyricLabel = new ArtistLyricLine(leftWrap);
    m_artistLyricLabel->setToolTip(QStringLiteral("点击展开歌词"));
    m_artistLyricLabel->setContent(QStringLiteral("选择一首歌曲开始聆听"), QString());
    m_artistLyricLabel->setOnLyricClick([this]() { emit expandRequested(true); });

    infoCol->addStretch(1);
    infoCol->addLayout(titleRow);
    infoCol->addWidget(m_artistLyricLabel);
    infoCol->addStretch(1);
    leftLay->addLayout(infoCol, 1);

    root->addWidget(leftWrap, 3);

    // ── Center column (stretch 4, max 460px): Transport row + [00:18] [Bar] [04:29]
    auto* centerOuter = new QWidget(this);
    centerOuter->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* centerOuterLay = new QHBoxLayout(centerOuter);
    centerOuterLay->setContentsMargins(0, 0, 0, 0);
    centerOuterLay->setSpacing(0);

    auto* centerWrap = new QWidget(centerOuter);
    centerWrap->setMinimumWidth(210);
    centerWrap->setMaximumWidth(460);
    centerWrap->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* centerLay = new QVBoxLayout(centerWrap);
    centerLay->setContentsMargins(0, 0, 0, 0);
    centerLay->setSpacing(3);

    auto* transportRow = new QHBoxLayout();
    transportRow->setContentsMargins(0, 0, 0, 0);
    transportRow->setSpacing(12);
    transportRow->setAlignment(Qt::AlignCenter);

    m_prevBtn = new ArrisIconButton(ArrisIcon::Previous, m_theme, 32, false, centerWrap);
    m_prevBtn->setFocusPolicy(Qt::NoFocus);
    m_prevBtn->setToolTip(QStringLiteral("上一首"));
    connect(m_prevBtn, &QPushButton::clicked, this, &MiniPlayerTray::previousRequested);

    m_playBtn = new PlayDiscButton(m_theme, 38, centerWrap);
    m_playBtn->setToolTip(QStringLiteral("播放 / 暂停"));
    connect(m_playBtn, &QAbstractButton::clicked, this, &MiniPlayerTray::togglePlayPauseRequested);

    m_nextBtn = new ArrisIconButton(ArrisIcon::Next, m_theme, 32, false, centerWrap);
    m_nextBtn->setFocusPolicy(Qt::NoFocus);
    m_nextBtn->setToolTip(QStringLiteral("下一首"));
    connect(m_nextBtn, &QPushButton::clicked, this, &MiniPlayerTray::nextRequested);

    transportRow->addWidget(m_prevBtn);
    transportRow->addWidget(m_playBtn);
    transportRow->addWidget(m_nextBtn);

    auto* progressRow = new QHBoxLayout();
    progressRow->setContentsMargins(0, 0, 0, 0);
    progressRow->setSpacing(6);

    m_posLabel = new QLabel(QStringLiteral("00:00"), centerWrap);
    m_durLabel = new QLabel(QStringLiteral("00:00"), centerWrap);
    QFont tf = m_posLabel->font();
    tf.setPixelSize(11);
    m_posLabel->setFont(tf);
    m_durLabel->setFont(tf);
    m_posLabel->setMinimumWidth(34);
    m_durLabel->setMinimumWidth(34);
    m_posLabel->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    m_durLabel->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    m_posLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_durLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_progress = new SlimProgressBar(m_theme, centerWrap);
    m_progress->setFixedHeight(20);
    connect(m_progress, &SlimProgressBar::seekRequested, this, &MiniPlayerTray::seekRequested);

    progressRow->addWidget(m_posLabel);
    progressRow->addWidget(m_progress, 1);
    progressRow->addWidget(m_durLabel);

    centerLay->addLayout(transportRow);
    centerLay->addLayout(progressRow);

    centerOuterLay->addStretch(1);
    centerOuterLay->addWidget(centerWrap, 1);
    centerOuterLay->addStretch(1);
    root->addWidget(centerOuter, 4);

    // ── Right column (stretch 3): EQ, DesktopLyrics, Lyrics, Queue, Volume + Slider(72px), Expand
    auto* rightWrap = new QWidget(this);
    rightWrap->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto* rightLay = new QHBoxLayout(rightWrap);
    rightLay->setContentsMargins(0, 0, 0, 0);
    rightLay->setSpacing(2);
    rightLay->addStretch(1);

    m_eqBtn = new ArrisIconButton(ArrisIcon::Equalizer, m_theme, 32, false, rightWrap);
    m_eqBtn->setFocusPolicy(Qt::NoFocus);
    m_eqBtn->setToolTip(QStringLiteral("均衡器"));
    connect(m_eqBtn, &QPushButton::clicked, this, &MiniPlayerTray::equalizerRequested);

    m_desktopLyricsBtn = new ArrisIconButton(ArrisIcon::DesktopLyrics, m_theme, 32, false, rightWrap);
    m_desktopLyricsBtn->setFocusPolicy(Qt::NoFocus);
    m_desktopLyricsBtn->setToolTip(QStringLiteral("桌面歌词"));
    connect(m_desktopLyricsBtn, &QPushButton::clicked, this, &MiniPlayerTray::desktopLyricsToggleRequested);

    m_lyricsBtn = new ArrisIconButton(ArrisIcon::Lyrics, m_theme, 32, false, rightWrap);
    m_lyricsBtn->setFocusPolicy(Qt::NoFocus);
    m_lyricsBtn->setToolTip(QStringLiteral("歌词"));
    connect(m_lyricsBtn, &QPushButton::clicked, this, [this]() {
        emit expandRequested(true);
    });

    m_queueBtn = new ArrisIconButton(ArrisIcon::Queue, m_theme, 32, false, rightWrap);
    m_queueBtn->setFocusPolicy(Qt::NoFocus);
    m_queueBtn->setToolTip(QStringLiteral("播放队列"));
    connect(m_queueBtn, &QPushButton::clicked, this, &MiniPlayerTray::queueToggleRequested);

    m_volumeBtn = new ArrisIconButton(ArrisIcon::VolumeHigh, m_theme, 30, false, rightWrap);
    m_volumeBtn->setFocusPolicy(Qt::NoFocus);
    m_volumeBtn->setToolTip(QStringLiteral("静音 / 取消静音"));
    connect(m_volumeBtn, &QPushButton::clicked, this, [this]() {
        if (m_volumePercent > 0) {
            if (m_volumePercent >= 5) {
                m_lastNonZeroVolume = m_volumePercent;
            }
            setVolume(0);
            emit volumeChanged(0);
        } else {
            const int restore = m_lastNonZeroVolume >= 5 ? m_lastNonZeroVolume : 60;
            setVolume(restore);
            emit volumeChanged(restore);
        }
    });

    m_volumeSlider = new QSlider(Qt::Horizontal, rightWrap);
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setValue(m_volumePercent);
    m_volumeSlider->setFixedWidth(72);
    m_volumeSlider->setCursor(Qt::PointingHandCursor);
    m_volumeSlider->setFocusPolicy(Qt::NoFocus);
    m_volumeSlider->setToolTip(QStringLiteral("音量"));
    connect(m_volumeSlider, &QSlider::valueChanged, this, [this](int val) {
        m_volumePercent = std::clamp(val, 0, 100);
        if (m_volumePercent >= 5) {
            m_lastNonZeroVolume = m_volumePercent;
        }
        updateVolumeIcon();
        emit volumeChanged(m_volumePercent);
    });
    connect(m_volumeSlider, &QSlider::sliderReleased, this, [this]() {
        if (m_volumePercent > 0) {
            m_lastNonZeroVolume = m_volumePercent;
        }
    });

    m_expandBtn = new ArrisIconButton(ArrisIcon::Expand, m_theme, 32, false, rightWrap);
    m_expandBtn->setFocusPolicy(Qt::NoFocus);
    m_expandBtn->setToolTip(QStringLiteral("展开正在播放"));
    connect(m_expandBtn, &QPushButton::clicked, this, [this]() {
        emit expandRequested(false);
    });

    rightLay->addWidget(m_eqBtn);
#ifdef Q_OS_MACOS
    m_eqBtn->hide();
#endif
    rightLay->addWidget(m_desktopLyricsBtn);
    rightLay->addWidget(m_lyricsBtn);
    rightLay->addWidget(m_queueBtn);
    rightLay->addSpacing(2);
    rightLay->addWidget(m_volumeBtn);
    rightLay->addWidget(m_volumeSlider);
    rightLay->addSpacing(2);
    rightLay->addWidget(m_expandBtn);

    root->addWidget(rightWrap, 3);

    applyTheme();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &MiniPlayerTray::applyTheme);
    }
}

void MiniPlayerTray::setSong(const std::optional<SongItem>& song) {
    m_song = song;
    m_lyricSnippet.clear();
    if (!song.has_value()) {
        m_titleLabel->setText(QStringLiteral("未在播放"));
        m_cover->setFallbackTitle(QString());
        m_cover->clearImage();
        updateArtistLyricLine();
        return;
    }

    const SongItem& s = *song;
    const QString title = s.nameQ().isEmpty() ? QStringLiteral("未知歌曲") : s.nameQ();
    m_titleLabel->setText(title);
    m_cover->setFallbackTitle(title);
    updateArtistLyricLine();
}

void MiniPlayerTray::setCoverPixmap(const QPixmap& pixmap) {
    if (pixmap.isNull()) {
        m_cover->clearImage();
    } else {
        m_cover->setPixmap(pixmap);
    }
}

void MiniPlayerTray::setLyricLine(const QString& line) {
    m_lyricSnippet = line.trimmed();
    updateArtistLyricLine();
}

void MiniPlayerTray::updateArtistLyricLine() {
    if (!m_artistLyricLabel) return;
    if (!m_song.has_value()) {
        m_artistLyricLabel->setContent(QStringLiteral("选择一首歌曲开始聆听"), QString());
        return;
    }
    const QString artist = m_song->artistDisplay().isEmpty()
                               ? QStringLiteral("未知歌手")
                               : m_song->artistDisplay();
    m_artistLyricLabel->setContent(artist, m_lyricSnippet);
}

void MiniPlayerTray::setPlaybackState(PlaybackState state) {
    m_state = state;
    m_progress->setBuffering(state == PlaybackState::Loading);
    m_playBtn->setPlaybackState(state);
    switch (state) {
        case PlaybackState::Playing:
            m_playBtn->setToolTip(QStringLiteral("暂停"));
            break;
        case PlaybackState::Loading:
            m_playBtn->setToolTip(QStringLiteral("缓冲中…"));
            break;
        case PlaybackState::Stopped:
        case PlaybackState::Paused:
        case PlaybackState::Error:
            m_playBtn->setToolTip(QStringLiteral("播放"));
            break;
    }
}

void MiniPlayerTray::setPosition(int64_t posMs, int64_t durMs) {
    m_posMs = std::max<int64_t>(0, posMs);
    m_durMs = std::max<int64_t>(0, durMs);
    m_progress->setPositionMs(m_posMs);
    m_progress->setDurationMs(m_durMs);
    updateTimeText();
}

void MiniPlayerTray::setVolume(int percent) {
    m_volumePercent = std::clamp(percent, 0, 100);
    if (m_volumePercent >= 5) {
        m_lastNonZeroVolume = m_volumePercent;
    }
    const QSignalBlocker blocker(m_volumeSlider);
    m_volumeSlider->setValue(m_volumePercent);
    updateVolumeIcon();
}

void MiniPlayerTray::setLiked(bool liked) {
    m_liked = liked;
    m_likeBtn->setIconGlyph(liked ? ArrisIcon::HeartFilled : ArrisIcon::HeartOutline);
    m_likeBtn->setActive(liked);
    m_likeBtn->setToolTip(liked ? QStringLiteral("取消喜欢") : QStringLiteral("喜欢"));
}

void MiniPlayerTray::setDesktopLyricsActive(bool active) {
    if (m_desktopLyricsActive == active) return;
    m_desktopLyricsActive = active;
    if (m_desktopLyricsBtn) {
        m_desktopLyricsBtn->setActive(active);
        m_desktopLyricsBtn->setToolTip(active ? QStringLiteral("关闭桌面歌词") : QStringLiteral("桌面歌词"));
    }
}

void MiniPlayerTray::updateTimeText() {
    m_posLabel->setText(formatDurationMs(m_posMs));
    m_durLabel->setText(formatDurationMs(m_durMs));
}

void MiniPlayerTray::updateVolumeIcon() {
    if (m_volumePercent <= 0) {
        m_volumeBtn->setIconGlyph(ArrisIcon::VolumeMute);
    } else if (m_volumePercent < 45) {
        m_volumeBtn->setIconGlyph(ArrisIcon::VolumeLow);
    } else {
        m_volumeBtn->setIconGlyph(ArrisIcon::VolumeHigh);
    }
}

void MiniPlayerTray::applyTheme() {
    if (!m_theme) return;
    const auto& pal = m_theme->palette();

    m_titleLabel->setColor(pal.onSurface);
    m_artistLyricLabel->setColors(pal.onSurfaceVariant, pal.accentInk);

    const QString timeStyle = QStringLiteral("color: %1; background: transparent;")
                                  .arg(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.85).name(QColor::HexArgb));
    m_posLabel->setStyleSheet(timeStyle);
    m_durLabel->setStyleSheet(timeStyle);

    m_volumeSlider->setStyleSheet(QStringLiteral(
        "QSlider { background: transparent; height: 22px; }"
        "QSlider::groove:horizontal { height: 3px; border-radius: 1px; background: %1; }"
        "QSlider::sub-page:horizontal { height: 3px; border-radius: 1px; background: %2; }"
        "QSlider::handle:horizontal { width: 10px; height: 10px; margin: -4px 0;"
        " border-radius: 5px; background: %3; border: 1px solid %4; }"
        "QSlider::handle:horizontal:hover { width: 12px; height: 12px; margin: -5px 0; border-radius: 6px; }")
        .arg(ThemeManager::withAlpha(pal.onBackground, pal.isDark ? 0.20 : 0.16).name(QColor::HexArgb),
             pal.accentInk.name(),
             pal.onBackground.name(),
             ThemeManager::withAlpha(pal.background, 0.5).name(QColor::HexArgb)));

    update();
}

void MiniPlayerTray::paintEvent(QPaintEvent*) {
    if (!m_theme) return;
    QPainter p(this);
    const auto& pal = m_theme->palette();

    const QColor leftColor = ThemeManager::lerpColor(pal.surface, pal.primary, 0.065);
    QLinearGradient bg(0.0, 0.0, width(), 0.0);
    bg.setColorAt(0.0, leftColor);
    bg.setColorAt(0.55, pal.surface);
    bg.setColorAt(1.0, pal.surface);
    p.fillRect(rect(), bg);

    // Subtle 0.8px top hairline border
    const QColor hairline = ThemeManager::withAlpha(pal.onBackground, pal.isDark ? 0.10 : 0.08);
    p.setPen(QPen(hairline, 0.8));
    p.drawLine(QPointF(0.0, 0.4), QPointF(static_cast<double>(width()), 0.4));
}

bool MiniPlayerTray::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_cover) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                m_coverPressed = true;
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            auto* me = static_cast<QMouseEvent*>(event);
            const bool wasPressed = m_coverPressed;
            m_coverPressed = false;
            if (wasPressed && me->button() == Qt::LeftButton && m_cover->rect().contains(me->pos())) {
                emit expandRequested(false);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace arris
