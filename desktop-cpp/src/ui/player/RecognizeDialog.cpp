#include "ui/player/RecognizeDialog.hpp"
#include "core/AudioFingerprint.hpp"
#include "providers/ArtworkCache.hpp"
#include "providers/ProviderManager.hpp"
#include "ui/widgets/ArrisIcons.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QRadialGradient>
#include <QScrollArea>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace arris {

namespace {

constexpr int kMaxCaptureSeconds = 15;
constexpr double kTwoPi = 6.28318530717958647692;

} // namespace

// ---------------------------------------------------------------------------
// AcousticPulseWidget — concentric live RMS pulse rings + AudioWave/Mic orb
// ---------------------------------------------------------------------------
class RecognizeDialog::AcousticPulseWidget : public QWidget {
public:
    explicit AcousticPulseWidget(ThemeManager* theme, QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme) {
        setFixedHeight(176);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        m_timer = new QTimer(this);
        m_timer->setInterval(24);
        connect(m_timer, &QTimer::timeout, this, [this]() {
            m_phase += 0.045;
            if (m_phase >= kTwoPi) m_phase -= kTwoPi;
            m_displayLevel += (m_targetLevel - m_displayLevel) * 0.25;
            update();
        });

        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

    void setIcon(ArrisIcon icon) {
        if (m_icon == icon) return;
        m_icon = icon;
        update();
    }

    void setActive(bool active) {
        if (m_active == active) return;
        m_active = active;
        if (m_active) {
            if (!m_timer->isActive()) m_timer->start();
        } else {
            m_timer->stop();
            m_targetLevel = 0.0;
            m_displayLevel = 0.0;
        }
        update();
    }

    void setLevel(double rms01) {
        m_targetLevel = std::clamp(rms01, 0.0, 1.0);
    }

    void setCompact(bool compact) {
        const int h = compact ? 116 : 176;
        if (height() != h) {
            setFixedHeight(h);
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_theme->palette();

        const QPointF center(width() * 0.5, height() * 0.5);
        const double maxR = std::min(width(), height()) * 0.46;
        const double orbR = std::clamp(maxR * 0.46, 26.0, 38.0);
        const double levelBoost = m_active ? (0.18 + m_displayLevel * 0.82) : 0.0;

        // Soft radial ambient backdrop behind orb
        QRadialGradient bgGlow(center, maxR);
        bgGlow.setColorAt(0.0, ThemeManager::withAlpha(pal.primary, m_active ? 0.24 : 0.10));
        bgGlow.setColorAt(0.6, ThemeManager::withAlpha(pal.primary, m_active ? 0.08 : 0.03));
        bgGlow.setColorAt(1.0, Qt::transparent);
        p.setPen(Qt::NoPen);
        p.setBrush(bgGlow);
        p.drawEllipse(center, maxR, maxR);

        // 3 animated concentric acoustic pulse rings
        if (m_active) {
            for (int i = 0; i < 3; ++i) {
                const double t = std::fmod((m_phase / kTwoPi) + i / 3.0, 1.0);
                const double r = orbR + t * (maxR - orbR) * (0.72 + 0.28 * levelBoost);
                const double alpha = (1.0 - t) * (0.34 + 0.34 * levelBoost);
                p.setPen(QPen(ThemeManager::withAlpha(pal.primary, alpha), 1.6 + (1.0 - t) * 1.0));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(center, r, r);
            }
        } else {
            // Subtle idle halo ring
            p.setPen(QPen(ThemeManager::withAlpha(pal.primary, 0.18), 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(center, orbR + 12.0, orbR + 12.0);
        }

        // Central luminous disc
        const double dynamicOrbR = orbR * (1.0 + (m_active ? m_displayLevel * 0.10 : 0.0));
        QRadialGradient discGrad(center - QPointF(dynamicOrbR * 0.25, dynamicOrbR * 0.25), dynamicOrbR * 1.4);
        discGrad.setColorAt(0.0, ThemeManager::lerpColor(pal.primary, pal.onPrimary, 0.12));
        discGrad.setColorAt(1.0, pal.primary);

        p.setPen(Qt::NoPen);
        p.setBrush(discGrad);
        p.drawEllipse(center, dynamicOrbR, dynamicOrbR);

        const double iconEdge = dynamicOrbR * 0.92;
        const QRectF iconRect(center.x() - iconEdge * 0.5, center.y() - iconEdge * 0.5, iconEdge, iconEdge);
        ArrisIcons::draw(p, m_icon, iconRect, pal.onPrimary, 2.0);
    }

private:
    ThemeManager* m_theme = nullptr;
    QTimer* m_timer = nullptr;
    ArrisIcon m_icon = ArrisIcon::AudioWave;
    bool m_active = false;
    double m_phase = 0.0;
    double m_targetLevel = 0.0;
    double m_displayLevel = 0.0;
};

// ---------------------------------------------------------------------------
// RecognizeDialog
// ---------------------------------------------------------------------------
RecognizeDialog::RecognizeDialog(ThemeManager* theme,
                                 ProviderManager* providers,
                                 ArtworkCache* artwork,
                                 QWidget* parent)
    : QDialog(parent),
      m_theme(theme),
      m_providers(providers),
      m_artwork(artwork),
      m_capture(new AudioCapture(this)) {
    setWindowTitle(QStringLiteral("听歌识曲"));
    setMinimumSize(520, 560);
    resize(548, 600);

    buildUi();
    updateThemeStyles();

    connect(m_capture, &AudioCapture::levelChanged, this, [this](double rms) {
        if (m_pulseWidget) m_pulseWidget->setLevel(rms);
    });
    connect(m_capture, &AudioCapture::progressChanged, this, [this](double sec) {
        m_elapsedSec = sec;
        if (!m_foundMatch) {
            if (m_source == CaptureSource::AudioFile) {
                setStatusText(QStringLiteral("正在解码音频片段 · %1s").arg(sec, 0, 'f', 1));
            } else if (m_matchInFlight) {
                setStatusText(QStringLiteral("正在聆听 · %1s · 正在比对指纹…").arg(sec, 0, 'f', 1));
            } else {
                setStatusText(QStringLiteral("正在聆听 · %1s").arg(sec, 0, 'f', 1));
            }
        }
    });
    connect(m_capture, &AudioCapture::checkpointReady, this,
            [this](const QByteArray& pcm, double sec) {
                if (m_foundMatch || m_matchInFlight) return;
                submitPcmForRecognition(pcm, sec, false);
            });
    connect(m_capture, &AudioCapture::captureFinished, this,
            [this](const QByteArray& pcm, double sec) {
                if (m_foundMatch) {
                    if (m_pulseWidget) m_pulseWidget->setActive(false);
                    updatePrimaryButton();
                    return;
                }
                if (m_matchInFlight) {
                    m_pendingFinalPcm = pcm;
                    m_pendingFinalSec = sec;
                    return;
                }
                submitPcmForRecognition(pcm, sec, true);
            });
    connect(m_capture, &AudioCapture::errorOccurred, this, [this](const QString& msg) {
        if (m_pulseWidget) m_pulseWidget->setActive(false);
        m_matchInFlight = false;
        m_pendingFinalPcm.clear();
        setStatusText(msg.isEmpty() ? QStringLiteral("音频采集失败") : msg, true);
        updatePrimaryButton();
    });

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &RecognizeDialog::updateThemeStyles);
    }
}

RecognizeDialog::~RecognizeDialog() {
    ++m_sessionGen;
    if (m_capture) {
        m_capture->stop();
    }
}

void RecognizeDialog::closeEvent(QCloseEvent* event) {
    ++m_sessionGen;
    if (m_capture) {
        m_capture->stop();
    }
    if (m_pulseWidget) {
        m_pulseWidget->setActive(false);
    }
    QDialog::closeEvent(event);
}

void RecognizeDialog::done(int r) {
    ++m_sessionGen;
    if (m_capture) {
        m_capture->stop();
    }
    if (m_pulseWidget) {
        m_pulseWidget->setActive(false);
    }
    QDialog::done(r);
}

void RecognizeDialog::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 20, 24, 20);
    root->setSpacing(14);

    // Header
    auto* titleCol = new QVBoxLayout();
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(3);
    m_titleLabel = new QLabel(QStringLiteral("听歌识曲"), this);
    m_subtitleLabel = new QLabel(QStringLiteral("捕捉系统声音、麦克风或本地音频片段，快速识别歌曲"), this);
    titleCol->addWidget(m_titleLabel);
    titleCol->addWidget(m_subtitleLabel);
    root->addLayout(titleCol);

    // Source segmented tabs
    m_sourceTabs = new ArrisSegmentedTabs(
        {QStringLiteral("系统声音"), QStringLiteral("麦克风"), QStringLiteral("本地音频文件")},
        m_theme, 0, this);
    connect(m_sourceTabs, &ArrisSegmentedTabs::currentChanged,
            this, &RecognizeDialog::onSourceTabChanged);
    root->addWidget(m_sourceTabs, 0, Qt::AlignLeft);

    // Center pulse visualizer + live status + primary toggle button
    m_pulseWidget = new AcousticPulseWidget(m_theme, this);
    root->addWidget(m_pulseWidget);

    m_statusLabel = new QLabel(QStringLiteral("点击下方按钮开始聆听系统播放的声音"), this);
    m_statusLabel->setAlignment(Qt::AlignCenter);
    m_statusLabel->setWordWrap(true);
    root->addWidget(m_statusLabel);

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    m_actionBtn = new ArrisButton(QStringLiteral("开始识别"), m_theme, ArrisButton::Style::Primary, this);
    m_actionBtn->setFocusPolicy(Qt::NoFocus);
    m_actionBtn->setMinimumWidth(148);
    connect(m_actionBtn, &QPushButton::clicked, this, &RecognizeDialog::onPrimaryActionClicked);
    btnRow->addWidget(m_actionBtn);
    btnRow->addStretch(1);
    root->addLayout(btnRow);

    // Scrollable results list (hidden until matches arrive)
    m_resultsScroll = new QScrollArea(this);
    m_resultsScroll->setWidgetResizable(true);
    m_resultsScroll->setFrameShape(QFrame::NoFrame);
    m_resultsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_resultsScroll->setFocusPolicy(Qt::NoFocus);

    m_resultsContainer = new QWidget(m_resultsScroll);
    m_resultsContainer->setStyleSheet(QStringLiteral("background: transparent;"));
    m_resultsLayout = new QVBoxLayout(m_resultsContainer);
    m_resultsLayout->setContentsMargins(0, 4, 4, 4);
    m_resultsLayout->setSpacing(10);
    m_resultsScroll->setWidget(m_resultsContainer);
    m_resultsScroll->hide();

    root->addWidget(m_resultsScroll, 1);
}

void RecognizeDialog::updateThemeStyles() {
    if (!m_theme) return;
    const auto& pal = m_theme->palette();

    setStyleSheet(QStringLiteral("QDialog { background: %1; color: %2; }")
                      .arg(pal.background.name(), pal.onBackground.name()));

    m_titleLabel->setStyleSheet(QStringLiteral(
        "font-size: 22px; font-weight: 700; color: %1; background: transparent;")
        .arg(pal.onBackground.name()));
    m_subtitleLabel->setStyleSheet(QStringLiteral(
        "font-size: 12px; color: %1; background: transparent;")
        .arg(pal.onSurfaceVariant.name()));

    m_statusLabel->setStyleSheet(QStringLiteral(
        "font-size: 13px; font-weight: 500; color: %1; background: transparent;")
        .arg(m_statusIsError ? QStringLiteral("#EF4444") : pal.onSurfaceVariant.name()));

    if (m_resultsScroll) {
        m_resultsScroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background: transparent; border: none; }"
            "QScrollBar:vertical { background: transparent; width: 6px; margin: 2px 0; }"
            "QScrollBar::handle:vertical { background: %1; border-radius: 3px; min-height: 24px; }"
            "QScrollBar::handle:vertical:hover { background: %2; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }")
            .arg(ThemeManager::withAlpha(pal.onBackground, 0.16).name(QColor::HexArgb),
                 ThemeManager::withAlpha(pal.onBackground, 0.28).name(QColor::HexArgb)));
    }
}

void RecognizeDialog::setStatusText(const QString& text, bool isError) {
    m_statusIsError = isError;
    if (!m_statusLabel) return;
    m_statusLabel->setText(text);
    if (m_theme) {
        const auto& pal = m_theme->palette();
        m_statusLabel->setStyleSheet(QStringLiteral(
            "font-size: 13px; font-weight: 500; color: %1; background: transparent;")
            .arg(isError ? QStringLiteral("#EF4444") : pal.onSurfaceVariant.name()));
    }
}

void RecognizeDialog::updatePrimaryButton() {
    if (!m_actionBtn) return;
    const bool busy = (m_capture && m_capture->isCapturing()) || m_matchInFlight;
    if (busy) {
        m_actionBtn->setText(QStringLiteral("停止识别"));
        m_actionBtn->setButtonStyle(ArrisButton::Style::Secondary);
    } else if (m_source == CaptureSource::AudioFile) {
        m_actionBtn->setText(QStringLiteral("选择文件并识别"));
        m_actionBtn->setButtonStyle(ArrisButton::Style::Primary);
    } else {
        m_actionBtn->setText(QStringLiteral("开始识别"));
        m_actionBtn->setButtonStyle(ArrisButton::Style::Primary);
    }
}

void RecognizeDialog::onSourceTabChanged(int index) {
    stopListening(false);
    switch (index) {
        case 0:
            m_source = CaptureSource::SystemLoopback;
            if (m_pulseWidget) m_pulseWidget->setIcon(ArrisIcon::AudioWave);
            setStatusText(QStringLiteral("点击下方按钮开始聆听系统播放的声音"));
            break;
        case 1:
            m_source = CaptureSource::Microphone;
            if (m_pulseWidget) m_pulseWidget->setIcon(ArrisIcon::Mic);
            setStatusText(QStringLiteral("将设备靠近音源，点击下方按钮通过麦克风识别"));
            break;
        case 2:
        default:
            m_source = CaptureSource::AudioFile;
            if (m_pulseWidget) m_pulseWidget->setIcon(ArrisIcon::AudioWave);
            setStatusText(QStringLiteral("选择本地音频文件（MP3 / FLAC / WAV / M4A / OGG / OPUS）进行识别"));
            break;
    }
    updatePrimaryButton();
}

void RecognizeDialog::onPrimaryActionClicked() {
    const bool busy = (m_capture && m_capture->isCapturing()) || m_matchInFlight;
    if (busy) {
        stopListening(true);
        return;
    }

    if (m_source == CaptureSource::AudioFile) {
        const QString path = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("选择本地音频文件"),
            {},
            QStringLiteral("音频文件 (*.mp3 *.flac *.wav *.m4a *.ogg *.opus *.aac);;所有文件 (*)"));
        if (path.isEmpty()) return;
        startListening(path);
        return;
    }

    startListening();
}

void RecognizeDialog::startListening(const QString& filePath) {
    if (!m_providers) {
        setStatusText(QStringLiteral("识别服务未就绪"), true);
        return;
    }

    ++m_sessionGen;
    m_matchInFlight = false;
    m_foundMatch = false;
    m_elapsedSec = 0.0;
    m_pendingFinalPcm.clear();
    m_pendingFinalSec = 0.0;
    clearResults();

    if (m_pulseWidget) {
        m_pulseWidget->setCompact(false);
        m_pulseWidget->setActive(true);
    }

    if (m_source == CaptureSource::AudioFile) {
        const QString fname = QFileInfo(filePath).fileName();
        setStatusText(QStringLiteral("正在分析「%1」…").arg(fname));
    } else {
        setStatusText(QStringLiteral("正在聆听 · 0.0s"));
    }

    const bool started = m_capture->startCapture(m_source, kMaxCaptureSeconds, filePath);
    if (!started) {
        if (m_pulseWidget) m_pulseWidget->setActive(false);
        // Error signal from AudioCapture may already have updated status
        if (!m_statusIsError) {
            setStatusText(QStringLiteral("无法启动音频采集"), true);
        }
    }
    updatePrimaryButton();
}

void RecognizeDialog::stopListening(bool clearStatus) {
    ++m_sessionGen;
    m_matchInFlight = false;
    m_pendingFinalPcm.clear();
    m_pendingFinalSec = 0.0;
    if (m_capture) {
        m_capture->stop();
    }
    if (m_pulseWidget) {
        m_pulseWidget->setActive(false);
    }
    if (clearStatus) {
        setStatusText(QStringLiteral("已停止识别"));
    }
    updatePrimaryButton();
}

void RecognizeDialog::submitPcmForRecognition(const QByteArray& pcm, double durationSec, bool isFinal) {
    if (!m_providers) return;
    if (pcm.isEmpty()) {
        if (isFinal) {
            if (m_pulseWidget) m_pulseWidget->setActive(false);
            setStatusText(QStringLiteral("未采集到有效音频数据，请检查音源或系统音量"), true);
            updatePrimaryButton();
        }
        return;
    }

    m_matchInFlight = true;
    const uint64_t gen = m_sessionGen;
    if (isFinal) {
        setStatusText(QStringLiteral("正在提取音频指纹并比对…"));
    } else {
        setStatusText(QStringLiteral("正在聆听 · %1s · 正在比对指纹…").arg(m_elapsedSec, 0, 'f', 1));
    }
    updatePrimaryButton();

    QPointer<RecognizeDialog> safeSelf(this);
    QThreadPool::globalInstance()->start([safeSelf, pcm, durationSec, gen, isFinal]() {
        const FingerprintResult fp = AudioFingerprint::generateFrom8kF32Bytes(pcm, durationSec);
        QMetaObject::invokeMethod(
            safeSelf.data(),
            [safeSelf, fp, gen, isFinal]() {
                if (!safeSelf || safeSelf->m_sessionGen != gen || safeSelf->m_foundMatch) {
                    return;
                }
                if (!fp.ok || fp.audioFP.isEmpty()) {
                    safeSelf->m_matchInFlight = false;
                    if (isFinal) {
                        if (safeSelf->m_pulseWidget) safeSelf->m_pulseWidget->setActive(false);
                        safeSelf->setStatusText(
                            fp.errorMessage.isEmpty() ? QStringLiteral("音频指纹生成失败") : fp.errorMessage,
                            true);
                        safeSelf->updatePrimaryButton();
                    }
                    return;
                }

                safeSelf->m_providers->recognizeAudio(
                    fp.audioFP,
                    fp.durationSec,
                    [safeSelf, gen, isFinal](const std::vector<RecognizeMatch>& matches, const QString& err) {
                        if (!safeSelf || safeSelf->m_sessionGen != gen || safeSelf->m_foundMatch) {
                            return;
                        }
                        safeSelf->handleMatches(matches, err, isFinal);
                    });
            },
            Qt::QueuedConnection);
    });
}

void RecognizeDialog::handleMatches(const std::vector<RecognizeMatch>& matches,
                                    const QString& error,
                                    bool isFinal) {
    m_matchInFlight = false;

    if (!matches.empty()) {
        m_foundMatch = true;
        m_pendingFinalPcm.clear();
        if (m_capture && m_capture->isCapturing()) {
            m_capture->stop();
        }
        if (m_pulseWidget) {
            m_pulseWidget->setActive(false);
            m_pulseWidget->setCompact(true);
        }
        populateResults(matches);
        setStatusText(QStringLiteral("识别成功 · 找到 %1 首匹配歌曲").arg(matches.size()));
        updatePrimaryButton();
        return;
    }

    if (!isFinal && !m_pendingFinalPcm.isEmpty()) {
        QByteArray finalPcm = std::move(m_pendingFinalPcm);
        const double finalSec = m_pendingFinalSec;
        m_pendingFinalPcm.clear();
        m_pendingFinalSec = 0.0;
        submitPcmForRecognition(finalPcm, finalSec, true);
        return;
    }

    if (isFinal) {
        if (m_pulseWidget) m_pulseWidget->setActive(false);
        setStatusText(error.isEmpty()
                          ? QStringLiteral("未找到匹配的歌曲，请靠近音源或重试")
                          : error,
                      true);
        updatePrimaryButton();
    } else if (m_capture && m_capture->isCapturing()) {
        setStatusText(QStringLiteral("正在聆听 · %1s").arg(m_elapsedSec, 0, 'f', 1));
    }
}

void RecognizeDialog::clearResults() {
    if (!m_resultsLayout) return;
    while (auto* item = m_resultsLayout->takeAt(0)) {
        if (auto* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }
    if (m_resultsScroll) {
        m_resultsScroll->hide();
    }
}

void RecognizeDialog::populateResults(const std::vector<RecognizeMatch>& matches) {
    clearResults();
    if (matches.empty() || !m_theme) return;

    const auto& pal = m_theme->palette();
    const uint64_t gen = m_sessionGen;

    for (size_t i = 0; i < matches.size(); ++i) {
        const RecognizeMatch& match = matches[i];
        const SongItem& song = match.song;
        const bool isTop = (i == 0);

        auto* card = new ArrisSurface(m_theme, AppShapes::Large, isTop, m_resultsContainer);
        auto* cardLay = new QHBoxLayout(card);
        cardLay->setContentsMargins(12, 10, 12, 10);
        cardLay->setSpacing(12);

        auto* cover = new RoundedCoverWidget(m_theme, 56, false, card);
        const QString title = song.nameQ().isEmpty() ? QStringLiteral("未知歌曲") : song.nameQ();
        cover->setFallbackTitle(title);
        cardLay->addWidget(cover, 0, Qt::AlignVCenter);

        const QString coverUrl = song.coverUrl();
        if (m_artwork && !coverUrl.isEmpty()) {
            QPointer<RecognizeDialog> safeSelf(this);
            QPointer<RoundedCoverWidget> safeCover(cover);
            m_artwork->loadImage(coverUrl, 128, [safeSelf, safeCover, gen](const QPixmap& pm) {
                if (!safeSelf || !safeCover || safeSelf->m_sessionGen != gen || pm.isNull()) return;
                safeCover->setPixmap(pm);
            });
        }

        auto* infoCol = new QVBoxLayout();
        infoCol->setContentsMargins(0, 0, 0, 0);
        infoCol->setSpacing(4);

        auto* titleRow = new QHBoxLayout();
        titleRow->setContentsMargins(0, 0, 0, 0);
        titleRow->setSpacing(8);

        auto* titleLbl = new QLabel(title, card);
        titleLbl->setStyleSheet(QStringLiteral(
            "font-size: 14px; font-weight: 700; color: %1; background: transparent;")
            .arg(pal.onSurface.name()));
        titleLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        titleRow->addWidget(titleLbl, 1);

        QString badgeText;
        if (match.score > 0.0) {
            const int pct = match.score <= 1.0
                                ? static_cast<int>(std::lround(match.score * 100.0))
                                : static_cast<int>(std::lround(std::min(100.0, match.score)));
            badgeText = QStringLiteral("匹配 %1%").arg(std::clamp(pct, 1, 100));
        } else if (isTop) {
            badgeText = QStringLiteral("最佳匹配");
        }
        if (!badgeText.isEmpty()) {
            auto* scorePill = new QLabel(badgeText, card);
            scorePill->setStyleSheet(QStringLiteral(
                "font-size: 11px; font-weight: 600; color: %1; background: %2;"
                " border-radius: 9px; padding: 2px 8px;")
                .arg(pal.accentInk.name(),
                     ThemeManager::withAlpha(pal.primary, pal.isDark ? 0.20 : 0.14).name(QColor::HexArgb)));
            titleRow->addWidget(scorePill, 0, Qt::AlignVCenter);
        }

        const QString artist = song.artistDisplay().isEmpty() ? QStringLiteral("未知歌手") : song.artistDisplay();
        const QString album = song.albumDisplay();
        const QString sub = album.isEmpty() ? artist : QStringLiteral("%1 · %2").arg(artist, album);
        auto* subLbl = new QLabel(sub, card);
        subLbl->setStyleSheet(QStringLiteral(
            "font-size: 12px; color: %1; background: transparent;")
            .arg(pal.onSurfaceVariant.name()));
        subLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

        auto* actionsRow = new QHBoxLayout();
        actionsRow->setContentsMargins(0, 2, 0, 0);
        actionsRow->setSpacing(6);

        auto* playBtn = new ArrisButton(QStringLiteral("立即播放"), m_theme, ArrisButton::Style::Primary, card);
        auto* nextBtn = new ArrisButton(QStringLiteral("下一首"), m_theme, ArrisButton::Style::Secondary, card);
        auto* searchBtn = new ArrisButton(QStringLiteral("搜索"), m_theme, ArrisButton::Style::Ghost, card);
        for (auto* b : {playBtn, nextBtn, searchBtn}) {
            b->setFocusPolicy(Qt::NoFocus);
            b->setFixedHeight(28);
        }

        connect(playBtn, &QPushButton::clicked, this, [this, song]() {
            emit playSongRequested(song);
        });
        connect(nextBtn, &QPushButton::clicked, this, [this, song]() {
            emit insertNextRequested(song);
        });
        connect(searchBtn, &QPushButton::clicked, this, [this, title, artist]() {
            const QString q = artist.isEmpty() ? title : QStringLiteral("%1 %2").arg(title, artist);
            emit searchQueryRequested(q.trimmed());
            accept();
        });

        actionsRow->addWidget(playBtn);
        actionsRow->addWidget(nextBtn);
        actionsRow->addWidget(searchBtn);
        actionsRow->addStretch(1);

        infoCol->addLayout(titleRow);
        infoCol->addWidget(subLbl);
        infoCol->addLayout(actionsRow);
        cardLay->addLayout(infoCol, 1);

        m_resultsLayout->addWidget(card);
    }

    m_resultsLayout->addStretch(1);
    m_resultsScroll->show();
}

} // namespace arris
