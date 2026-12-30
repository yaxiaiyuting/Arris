#include "ui/player/EqualizerDialog.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollArea>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace arris {

namespace {

constexpr double kMinLogFreq = 31.0;
constexpr double kMaxLogFreq = 16000.0;
constexpr int kEmitDebounceMs = 40;

QString formatGainDbShort(int gainMb) {
    const double db = static_cast<double>(gainMb) / 100.0;
    if (std::abs(db) < 0.05) return QStringLiteral("0.0");
    return (db > 0.0 ? QStringLiteral("+") : QString()) + QString::number(db, 'f', 1);
}

QString formatFreqLabel(int hz) {
    if (hz >= 1000) {
        return QStringLiteral("%1k").arg(hz / 1000);
    }
    return QString::number(hz);
}

// Monotone cubic Hermite spline (Fritsch-Carlson) so the EQ curve stays smooth
// without overshooting past ±12 dB.
std::vector<double> computeMonotoneTangents(const std::vector<double>& xs,
                                            const std::vector<double>& ys) {
    const size_t n = xs.size();
    std::vector<double> tangents(n, 0.0);
    if (n < 2) return tangents;

    std::vector<double> slopes(n - 1, 0.0);
    for (size_t i = 0; i + 1 < n; ++i) {
        const double dx = std::max(1e-6, xs[i + 1] - xs[i]);
        slopes[i] = (ys[i + 1] - ys[i]) / dx;
    }

    tangents[0] = slopes[0];
    tangents[n - 1] = slopes[n - 2];
    for (size_t i = 1; i + 1 < n; ++i) {
        if (slopes[i - 1] * slopes[i] <= 0.0) {
            tangents[i] = 0.0;
        } else {
            tangents[i] = 0.5 * (slopes[i - 1] + slopes[i]);
        }
    }

    for (size_t i = 0; i + 1 < n; ++i) {
        if (std::abs(slopes[i]) < 1e-9) {
            tangents[i] = 0.0;
            tangents[i + 1] = 0.0;
            continue;
        }
        const double a = tangents[i] / slopes[i];
        const double b = tangents[i + 1] / slopes[i];
        const double s = a * a + b * b;
        if (s > 9.0) {
            const double t = 3.0 / std::sqrt(s);
            tangents[i] = t * a * slopes[i];
            tangents[i + 1] = t * b * slopes[i];
        }
    }
    return tangents;
}

double evalHermite(double x0, double y0, double m0,
                   double x1, double y1, double m1,
                   double x) {
    const double h = std::max(1e-6, x1 - x0);
    const double t = std::clamp((x - x0) / h, 0.0, 1.0);
    const double t2 = t * t;
    const double t3 = t2 * t;
    const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
    const double h10 = t3 - 2.0 * t2 + t;
    const double h01 = -2.0 * t3 + 3.0 * t2;
    const double h11 = t3 - t2;
    return h00 * y0 + h10 * h * m0 + h01 * y1 + h11 * h * m1;
}

} // namespace

// ---------------------------------------------------------------------------
// FrequencyCurveWidget — logarithmic 31Hz..16kHz smooth EQ response curve
// ---------------------------------------------------------------------------
class FrequencyCurveWidget : public QWidget {
    Q_OBJECT
public:
    explicit FrequencyCurveWidget(ThemeManager* theme, QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme) {
        setMinimumHeight(184);
        setMouseTracking(true);
        setFocusPolicy(Qt::NoFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

    void setGains(const EqualizerModel::GainsArray& gainsMb) {
        m_gainsMb = gainsMb;
        update();
    }

    void setEqEnabled(bool enabled) {
        if (m_eqEnabled == enabled) return;
        m_eqEnabled = enabled;
        update();
    }

signals:
    void bandDragged(int bandIndex, int gainMb);
    void dragFinished();

protected:
    QRectF plotRect() const {
        return QRectF(42.0, 16.0, std::max(60.0, width() - 62.0), std::max(60.0, height() - 48.0));
    }

    double xForFreq(double hz, const QRectF& pr) const {
        const double ratio = std::log(hz / kMinLogFreq) / std::log(kMaxLogFreq / kMinLogFreq);
        return pr.left() + std::clamp(ratio, 0.0, 1.0) * pr.width();
    }

    double yForGain(int gainMb, const QRectF& pr) const {
        const double ratio = static_cast<double>(EqualizerModel::MAX_GAIN_MB - gainMb) /
                             static_cast<double>(EqualizerModel::MAX_GAIN_MB - EqualizerModel::MIN_GAIN_MB);
        return pr.top() + std::clamp(ratio, 0.0, 1.0) * pr.height();
    }

    int gainForY(double y, const QRectF& pr) const {
        const double ratio = std::clamp((y - pr.top()) / pr.height(), 0.0, 1.0);
        const double raw = EqualizerModel::MAX_GAIN_MB -
                           ratio * (EqualizerModel::MAX_GAIN_MB - EqualizerModel::MIN_GAIN_MB);
        // Snap smoothly to 25 mb (0.25 dB) increments
        const int snapped = static_cast<int>(std::lround(raw / 25.0)) * 25;
        return EqualizerModel::clampGainMb(snapped);
    }

    int hitBand(const QPointF& pos) const {
        const QRectF pr = plotRect();
        int best = -1;
        double bestDist = 18.0;
        for (int i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
            const QPointF pt(xForFreq(EqualizerModel::BAND_FREQUENCIES_HZ[static_cast<size_t>(i)], pr),
                             yForGain(m_gainsMb[static_cast<size_t>(i)], pr));
            const double d = std::hypot(pos.x() - pt.x(), pos.y() - pt.y());
            if (d < bestDist) {
                bestDist = d;
                best = i;
            }
        }
        return best;
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            const int band = hitBand(event->position());
            if (band >= 0) {
                m_dragBand = band;
                const int gain = gainForY(event->position().y(), plotRect());
                m_gainsMb[static_cast<size_t>(band)] = gain;
                update();
                emit bandDragged(band, gain);
                event->accept();
                return;
            }
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (m_dragBand >= 0) {
            const int gain = gainForY(event->position().y(), plotRect());
            if (m_gainsMb[static_cast<size_t>(m_dragBand)] != gain) {
                m_gainsMb[static_cast<size_t>(m_dragBand)] = gain;
                update();
                emit bandDragged(m_dragBand, gain);
            }
            return;
        }
        const int hovered = hitBand(event->position());
        if (hovered != m_hoverBand) {
            m_hoverBand = hovered;
            setCursor(hovered >= 0 ? Qt::SizeVerCursor : Qt::ArrowCursor);
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (m_dragBand >= 0 && event->button() == Qt::LeftButton) {
            m_dragBand = -1;
            update();
            emit dragFinished();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        if (m_hoverBand != -1 && m_dragBand < 0) {
            m_hoverBand = -1;
            setCursor(Qt::ArrowCursor);
            update();
        }
        QWidget::leaveEvent(event);
    }

    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        const auto& pal = m_theme->palette();
        const QRectF pr = plotRect();
        const double zeroY = yForGain(0, pr);

        QFont axisFont = font();
        axisFont.setPixelSize(10);
        p.setFont(axisFont);

        // Horizontal dB gridlines (-12, -6, 0, +6, +12)
        constexpr std::array<int, 5> kGridDb = {1200, 600, 0, -600, -1200};
        for (int mb : kGridDb) {
            const double y = yForGain(mb, pr);
            if (mb == 0) {
                QPen zeroPen(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.42), 1.1, Qt::DashLine);
                p.setPen(zeroPen);
            } else {
                p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.08), 0.9));
            }
            p.drawLine(QPointF(pr.left(), y), QPointF(pr.right(), y));

            p.setPen(ThemeManager::withAlpha(pal.onSurfaceVariant, mb == 0 ? 0.9 : 0.65));
            const QString label = mb > 0 ? QStringLiteral("+%1").arg(mb / 100) : QString::number(mb / 100);
            p.drawText(QRectF(0.0, y - 8.0, pr.left() - 8.0, 16.0),
                       Qt::AlignRight | Qt::AlignVCenter, label);
        }

        // Subtle vertical frequency ticks
        for (int i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
            const int hz = EqualizerModel::BAND_FREQUENCIES_HZ[static_cast<size_t>(i)];
            const double x = xForFreq(hz, pr);
            p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.05), 0.8));
            p.drawLine(QPointF(x, pr.top()), QPointF(x, pr.bottom()));
            p.setPen(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.68));
            p.drawText(QRectF(x - 18.0, pr.bottom() + 6.0, 36.0, 16.0),
                       Qt::AlignCenter, formatFreqLabel(hz));
        }

        // Build smooth curve points
        std::vector<double> xs(EqualizerModel::BAND_COUNT);
        std::vector<double> ys(EqualizerModel::BAND_COUNT);
        for (size_t i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
            xs[i] = xForFreq(EqualizerModel::BAND_FREQUENCIES_HZ[i], pr);
            ys[i] = yForGain(m_gainsMb[i], pr);
        }
        const auto tangents = computeMonotoneTangents(xs, ys);

        QPainterPath curve;
        curve.moveTo(xs.front(), ys.front());
        constexpr int kStepsPerSegment = 18;
        for (size_t i = 0; i + 1 < EqualizerModel::BAND_COUNT; ++i) {
            for (int s = 1; s <= kStepsPerSegment; ++s) {
                const double t = static_cast<double>(s) / kStepsPerSegment;
                const double x = xs[i] + (xs[i + 1] - xs[i]) * t;
                const double y = evalHermite(xs[i], ys[i], tangents[i],
                                             xs[i + 1], ys[i + 1], tangents[i + 1], x);
                curve.lineTo(x, std::clamp(y, pr.top(), pr.bottom()));
            }
        }

        const QColor lineColor = m_eqEnabled ? pal.primary
                                             : ThemeManager::withAlpha(pal.onSurfaceVariant, 0.55);

        // Filled gradient under curve relative to 0 dB baseline
        QPainterPath fillPath = curve;
        fillPath.lineTo(xs.back(), zeroY);
        fillPath.lineTo(xs.front(), zeroY);
        fillPath.closeSubpath();

        QLinearGradient fillGrad(0.0, pr.top(), 0.0, pr.bottom());
        fillGrad.setColorAt(0.0, ThemeManager::withAlpha(lineColor, m_eqEnabled ? 0.30 : 0.12));
        fillGrad.setColorAt(0.5, ThemeManager::withAlpha(lineColor, m_eqEnabled ? 0.06 : 0.02));
        fillGrad.setColorAt(1.0, ThemeManager::withAlpha(lineColor, m_eqEnabled ? 0.24 : 0.10));
        p.fillPath(fillPath, fillGrad);

        // Crisp curve stroke
        p.setPen(QPen(lineColor, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(curve);

        // Draggable live dot markers
        for (int i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
            const QPointF pt(xs[static_cast<size_t>(i)], ys[static_cast<size_t>(i)]);
            const bool active = (i == m_dragBand);
            const bool hover = (i == m_hoverBand);

            if (active || hover) {
                p.setBrush(ThemeManager::withAlpha(lineColor, active ? 0.28 : 0.18));
                p.setPen(Qt::NoPen);
                p.drawEllipse(pt, active ? 11.0 : 9.0, active ? 11.0 : 9.0);
            }

            p.setBrush(pal.surface);
            p.setPen(QPen(lineColor, 2.0));
            p.drawEllipse(pt, active ? 5.5 : 4.5, active ? 5.5 : 4.5);

            if (active) {
                const QString readout = formatGainDbShort(m_gainsMb[static_cast<size_t>(i)]) + QStringLiteral(" dB");
                const double tipY = pt.y() > pr.top() + 26.0 ? pt.y() - 24.0 : pt.y() + 12.0;
                const QRectF tipRect(std::clamp(pt.x() - 28.0, pr.left(), pr.right() - 56.0),
                                     tipY, 56.0, 18.0);
                p.setBrush(pal.surfaceContainerHighest);
                p.setPen(QPen(ThemeManager::withAlpha(pal.outlineVariant, 0.7), 0.8));
                p.drawRoundedRect(tipRect, 6.0, 6.0);
                p.setPen(pal.onSurface);
                p.drawText(tipRect, Qt::AlignCenter, readout);
            }
        }
    }

private:
    ThemeManager* m_theme = nullptr;
    EqualizerModel::GainsArray m_gainsMb{};
    bool m_eqEnabled = false;
    int m_hoverBand = -1;
    int m_dragBand = -1;
};

// ---------------------------------------------------------------------------
// EqualizerDialog
// ---------------------------------------------------------------------------
EqualizerDialog::EqualizerDialog(ThemeManager* theme,
                                 bool enabled,
                                 const QString& presetName,
                                 const EqualizerModel::GainsArray& gainsMb,
                                 const QJsonArray& customPresets,
                                 QWidget* parent)
    : QDialog(parent),
      m_theme(theme),
      m_enabled(enabled),
      m_presetName(presetName),
      m_gainsMb(EqualizerModel::clampedGains(gainsMb)),
      m_customPresets(customPresets) {
    setWindowTitle(QStringLiteral("均衡器"));
    setMinimumSize(700, 540);
    resize(760, 580);

    m_emitDebounceTimer = new QTimer(this);
    m_emitDebounceTimer->setSingleShot(true);
    m_emitDebounceTimer->setInterval(kEmitDebounceMs);
    connect(m_emitDebounceTimer, &QTimer::timeout, this, &EqualizerDialog::flushEmitChanged);

    if (m_presetName.isEmpty()) {
        m_presetName = matchPresetName(m_gainsMb);
    }

    buildUi();
    updateThemeStyles();
    rebuildPresetChips();
    syncControlsFromState();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            updateThemeStyles();
        });
    }
}

void EqualizerDialog::done(int r) {
    flushEmitChanged();
    QDialog::done(r);
}

void EqualizerDialog::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 22, 24, 18);
    root->setSpacing(14);

    // Header
    auto* header = new QHBoxLayout();
    header->setSpacing(12);
    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(2);
    m_titleLabel = new QLabel(QStringLiteral("均衡器"), this);
    m_subtitleLabel = new QLabel(QStringLiteral("10 段参数均衡 · 拖动曲线节点或滑块实时调整"), this);
    titleCol->addWidget(m_titleLabel);
    titleCol->addWidget(m_subtitleLabel);
    header->addLayout(titleCol, 1);

    m_enableLabel = new QLabel(QStringLiteral("启用均衡器"), this);
    m_enableSwitch = new ArrisToggleSwitch(m_theme, m_enabled, this);
    m_enableSwitch->setFocusPolicy(Qt::NoFocus);
    connect(m_enableSwitch, &QAbstractButton::toggled, this, [this](bool checked) {
        if (m_updatingControls) return;
        m_enabled = checked;
        if (m_curveWidget) m_curveWidget->setEqEnabled(m_enabled);
        emitChanged();
    });
    header->addWidget(m_enableLabel);
    header->addWidget(m_enableSwitch);
    root->addLayout(header);

    // Curve card
    auto* curveCard = new ArrisSurface(m_theme, AppShapes::Large, true, this);
    auto* curveLay = new QVBoxLayout(curveCard);
    curveLay->setContentsMargins(12, 10, 12, 10);
    m_curveWidget = new FrequencyCurveWidget(m_theme, curveCard);
    m_curveWidget->setMinimumHeight(200);
    m_curveWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_curveWidget, &FrequencyCurveWidget::bandDragged, this,
            [this](int bandIndex, int gainMb) {
                onBandGainChanged(bandIndex, gainMb);
            });
    connect(m_curveWidget, &FrequencyCurveWidget::dragFinished, this,
            &EqualizerDialog::flushEmitChanged);
    curveLay->addWidget(m_curveWidget);
    root->addWidget(curveCard);

    // Sliders card
    auto* sliderCard = new ArrisSurface(m_theme, AppShapes::Large, false, this);
    sliderCard->setMinimumHeight(200);
    auto* grid = new QGridLayout(sliderCard);
    grid->setContentsMargins(16, 16, 16, 16);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);

    for (int i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
        auto* dbLbl = new QLabel(formatDb(m_gainsMb[static_cast<size_t>(i)]), sliderCard);
        dbLbl->setAlignment(Qt::AlignCenter);
        m_dbLabels[static_cast<size_t>(i)] = dbLbl;
        grid->addWidget(dbLbl, 0, i, Qt::AlignHCenter);

        auto* slider = new QSlider(Qt::Vertical, sliderCard);
        slider->setRange(EqualizerModel::MIN_GAIN_MB, EqualizerModel::MAX_GAIN_MB);
        slider->setSingleStep(50);
        slider->setPageStep(100);
        slider->setFixedSize(28, 128);
        slider->setCursor(Qt::PointingHandCursor);
        slider->setFocusPolicy(Qt::NoFocus);
        slider->setValue(m_gainsMb[static_cast<size_t>(i)]);
        connect(slider, &QSlider::valueChanged, this, [this, i](int val) {
            if (m_updatingControls) return;
            onBandGainChanged(i, val);
        });
        connect(slider, &QSlider::sliderReleased, this, &EqualizerDialog::flushEmitChanged);
        m_sliders[static_cast<size_t>(i)] = slider;
        grid->addWidget(slider, 1, i, Qt::AlignHCenter);

        auto* freqLbl = new QLabel(
            formatBandFreq(EqualizerModel::BAND_FREQUENCIES_HZ[static_cast<size_t>(i)]),
            sliderCard);
        freqLbl->setAlignment(Qt::AlignCenter);
        freqLbl->setFixedHeight(18);
        m_freqLabels[static_cast<size_t>(i)] = freqLbl;
        grid->addWidget(freqLbl, 2, i, Qt::AlignHCenter);

        grid->setColumnStretch(i, 1);
    }
    root->addWidget(sliderCard);

    // Preset chips inside a clean horizontal scroll container so 3+ custom presets never overflow
    m_presetsScroll = new QScrollArea(this);
    m_presetsScroll->setWidgetResizable(true);
    m_presetsScroll->setFrameShape(QFrame::NoFrame);
    m_presetsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_presetsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_presetsScroll->setFixedHeight(44);
    m_presetsScroll->setFocusPolicy(Qt::NoFocus);

    auto* presetsInner = new QWidget(m_presetsScroll);
    presetsInner->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* presetsRow = new QHBoxLayout(presetsInner);
    presetsRow->setContentsMargins(0, 2, 0, 2);
    presetsRow->setSpacing(8);

    m_builtInChipsWrap = new QWidget(presetsInner);
    m_builtInChipsLayout = new QHBoxLayout(m_builtInChipsWrap);
    m_builtInChipsLayout->setContentsMargins(0, 0, 0, 0);
    m_builtInChipsLayout->setSpacing(8);
    presetsRow->addWidget(m_builtInChipsWrap);

    m_customChipsWrap = new QWidget(presetsInner);
    m_customChipsLayout = new QHBoxLayout(m_customChipsWrap);
    m_customChipsLayout->setContentsMargins(0, 0, 0, 0);
    m_customChipsLayout->setSpacing(8);
    presetsRow->addWidget(m_customChipsWrap);
    presetsRow->addStretch(1);

    m_presetsScroll->setWidget(presetsInner);
    root->addWidget(m_presetsScroll);

    // Actions row
    auto* actionsRow = new QHBoxLayout();
    actionsRow->setSpacing(8);

    auto* saveBtn = new ArrisButton(QStringLiteral("保存预设"), m_theme, ArrisButton::Style::Secondary, this);
    auto* importBtn = new ArrisButton(QStringLiteral("导入 JSON"), m_theme, ArrisButton::Style::Secondary, this);
    auto* exportBtn = new ArrisButton(QStringLiteral("导出 JSON"), m_theme, ArrisButton::Style::Secondary, this);
    auto* resetBtn = new ArrisButton(QStringLiteral("重置"), m_theme, ArrisButton::Style::Ghost, this);
    auto* doneBtn = new ArrisButton(QStringLiteral("完成"), m_theme, ArrisButton::Style::Primary, this);

    for (auto* b : {saveBtn, importBtn, exportBtn, resetBtn, doneBtn}) {
        b->setFocusPolicy(Qt::NoFocus);
    }

    connect(saveBtn, &QPushButton::clicked, this, &EqualizerDialog::onSaveCustomPreset);
    connect(importBtn, &QPushButton::clicked, this, &EqualizerDialog::onImportPreset);
    connect(exportBtn, &QPushButton::clicked, this, &EqualizerDialog::onExportPreset);
    connect(resetBtn, &QPushButton::clicked, this, &EqualizerDialog::onReset);
    connect(doneBtn, &QPushButton::clicked, this, &QDialog::accept);

    actionsRow->addWidget(saveBtn);
    actionsRow->addWidget(importBtn);
    actionsRow->addWidget(exportBtn);
    actionsRow->addWidget(resetBtn);
    actionsRow->addStretch(1);

    m_statusLabel = new QLabel(this);
    actionsRow->addWidget(m_statusLabel);
    actionsRow->addSpacing(8);
    actionsRow->addWidget(doneBtn);
    root->addLayout(actionsRow);
}

void EqualizerDialog::updateThemeStyles() {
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
    m_enableLabel->setStyleSheet(QStringLiteral(
        "font-size: 13px; font-weight: 600; color: %1; background: transparent;")
        .arg(pal.onSurface.name()));

    const QString statusColor = m_statusIsError
                                    ? QStringLiteral("#EF4444")
                                    : (m_statusLabel->text().isEmpty()
                                           ? pal.onSurfaceVariant.name()
                                           : pal.accentInk.name());
    m_statusLabel->setStyleSheet(QStringLiteral(
        "font-size: 12px; color: %1; background: transparent;")
        .arg(statusColor));

    if (m_presetsScroll) {
        m_presetsScroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background: transparent; border: none; }"
            "QScrollBar:horizontal { background: transparent; height: 4px; margin: 0; }"
            "QScrollBar::handle:horizontal { background: %1; border-radius: 2px; min-width: 24px; }"
            "QScrollBar::handle:horizontal:hover { background: %2; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }")
            .arg(ThemeManager::withAlpha(pal.onBackground, 0.16).name(QColor::HexArgb),
                 ThemeManager::withAlpha(pal.onBackground, 0.28).name(QColor::HexArgb)));
    }

    const QString sliderCss = QStringLiteral(
        "QSlider { background: transparent; padding: 0px; margin: 0px; }"
        "QSlider::groove:vertical { background: %1; width: 4px; border-radius: 2px; top: 8px; bottom: 8px; }"
        "QSlider::sub-page:vertical { background: %1; border-radius: 2px; }"
        "QSlider::add-page:vertical { background: %2; border-radius: 2px; }"
        "QSlider::handle:vertical { background: %3; border: 2px solid %2; height: 14px; width: 14px;"
        " margin: -7px -7px; border-radius: 9px; }"
        "QSlider::handle:vertical:hover { background: %2; }")
        .arg(ThemeManager::withAlpha(pal.onBackground, 0.14).name(QColor::HexArgb),
             pal.primary.name(),
             pal.surface.name());

    for (size_t i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
        if (m_sliders[i]) m_sliders[i]->setStyleSheet(sliderCss);
        if (m_dbLabels[i]) {
            m_dbLabels[i]->setStyleSheet(QStringLiteral(
                "font-size: 11px; font-weight: 600; color: %1; background: transparent;")
                .arg(pal.onSurface.name()));
        }
        if (m_freqLabels[i]) {
            m_freqLabels[i]->setStyleSheet(QStringLiteral(
                "font-size: 11px; color: %1; background: transparent;")
                .arg(pal.onSurfaceVariant.name()));
        }
    }
}

std::vector<EqualizerModel::Preset> EqualizerDialog::decodedCustomPresets() const {
    if (m_customPresets.isEmpty()) return {};
    const QByteArray bytes = QJsonDocument(m_customPresets).toJson(QJsonDocument::Compact);
    return EqualizerModel::decodeStoredPresets(bytes);
}

void EqualizerDialog::setDecodedCustomPresets(const std::vector<EqualizerModel::Preset>& presets) {
    const QByteArray bytes = EqualizerModel::encodeStoredPresets(presets);
    const QJsonDocument doc = QJsonDocument::fromJson(bytes);
    m_customPresets = doc.isArray() ? doc.array() : QJsonArray{};
}

QString EqualizerDialog::matchPresetName(const EqualizerModel::GainsArray& gains) const {
    for (const auto& p : EqualizerModel::builtInPresets()) {
        if (p.gainsMb == gains) return p.name;
    }
    for (const auto& p : decodedCustomPresets()) {
        if (p.gainsMb == gains) return p.name;
    }
    return QStringLiteral("自定义");
}

void EqualizerDialog::rebuildPresetChips() {
    m_presetChips.clear();
    auto clearLayout = [](QHBoxLayout* lay) {
        while (auto* item = lay->takeAt(0)) {
            if (auto* w = item->widget()) {
                w->hide();
                w->setParent(nullptr);
                w->deleteLater();
            }
            delete item;
        }
    };
    clearLayout(m_builtInChipsLayout);
    clearLayout(m_customChipsLayout);

    for (const auto& preset : EqualizerModel::builtInPresets()) {
        auto* chip = new ArrisChip(preset.name, m_theme, m_presetName == preset.name, m_builtInChipsWrap);
        chip->setFocusPolicy(Qt::NoFocus);
        connect(chip, &QPushButton::clicked, this, [this, preset]() {
            applyPreset(preset.name, preset.gainsMb);
        });
        m_builtInChipsLayout->addWidget(chip);
        m_presetChips.emplace_back(preset.name, chip);
    }

    const auto customs = decodedCustomPresets();
    for (size_t idx = 0; idx < customs.size(); ++idx) {
        const auto preset = customs[idx];
        auto* chip = new ArrisChip(preset.name, m_theme, m_presetName == preset.name, m_customChipsWrap);
        chip->setFocusPolicy(Qt::NoFocus);
        chip->setToolTip(QStringLiteral("点击应用 · 右键删除"));
        chip->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(chip, &QPushButton::clicked, this, [this, preset]() {
            applyPreset(preset.name, preset.gainsMb);
        });
        connect(chip, &QWidget::customContextMenuRequested, this, [this, preset, chip](const QPoint& pos) {
            auto* menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose, true);
            if (m_theme) {
                const auto& pal = m_theme->palette();
                menu->setStyleSheet(QStringLiteral(
                    "QMenu { background: %1; color: %2; border: 1px solid %3;"
                    " border-radius: 10px; padding: 5px; font-size: 13px; }"
                    "QMenu::item { padding: 6px 14px; border-radius: 6px; }"
                    "QMenu::item:selected { background: %4; color: %5; }")
                    .arg(pal.surfaceContainerHigh.name(),
                         pal.onSurface.name(),
                         pal.outlineVariant.name(),
                         ThemeManager::withAlpha(pal.primary, 0.16).name(QColor::HexArgb),
                         pal.accentInk.name()));
            }
            QAction* delAct = menu->addAction(QStringLiteral("删除预设「%1」").arg(preset.name));
            QPointer<EqualizerDialog> safeSelf(this);
            connect(delAct, &QAction::triggered, menu, [safeSelf, presetName = preset.name]() {
                if (!safeSelf) return;
                auto list = safeSelf->decodedCustomPresets();
                list.erase(std::remove_if(list.begin(), list.end(),
                                          [&](const EqualizerModel::Preset& p) { return p.name == presetName; }),
                           list.end());
                safeSelf->setDecodedCustomPresets(list);
                if (safeSelf->m_presetName == presetName) {
                    safeSelf->m_presetName = safeSelf->matchPresetName(safeSelf->m_gainsMb);
                }
                safeSelf->rebuildPresetChips();
                safeSelf->emitChanged();
                safeSelf->showStatus(QStringLiteral("已删除预设「%1」").arg(presetName));
            });
            menu->popup(chip->mapToGlobal(pos));
        });
        m_customChipsLayout->addWidget(chip);
        m_presetChips.emplace_back(preset.name, chip);
    }
}

void EqualizerDialog::syncControlsFromState() {
    m_updatingControls = true;
    m_enableSwitch->setChecked(m_enabled);
    m_curveWidget->setEqEnabled(m_enabled);
    m_curveWidget->setGains(m_gainsMb);

    for (size_t i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
        m_sliders[i]->setValue(m_gainsMb[i]);
        m_dbLabels[i]->setText(formatDb(m_gainsMb[i]));
    }
    for (const auto& [name, chip] : m_presetChips) {
        chip->setSelected(name == m_presetName);
    }
    m_updatingControls = false;
}

void EqualizerDialog::applyPreset(const QString& name, const EqualizerModel::GainsArray& gains) {
    m_presetName = name;
    m_gainsMb = EqualizerModel::clampedGains(gains);
    syncControlsFromState();
    emitChanged();
}

void EqualizerDialog::onBandGainChanged(int bandIndex, int gainMb) {
    if (bandIndex < 0 || bandIndex >= EqualizerModel::BAND_COUNT) return;
    const int clamped = EqualizerModel::clampGainMb(gainMb);
    m_gainsMb[static_cast<size_t>(bandIndex)] = clamped;
    m_presetName = matchPresetName(m_gainsMb);

    m_updatingControls = true;
    m_sliders[static_cast<size_t>(bandIndex)]->setValue(clamped);
    m_dbLabels[static_cast<size_t>(bandIndex)]->setText(formatDb(clamped));
    m_curveWidget->setGains(m_gainsMb);
    for (const auto& [name, chip] : m_presetChips) {
        chip->setSelected(name == m_presetName);
    }
    m_updatingControls = false;

    scheduleEmitChanged();
}

bool EqualizerDialog::containsControlChars(const QString& text) noexcept {
    for (const QChar c : text) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7F || c.category() == QChar::Other_Control) {
            return true;
        }
    }
    return false;
}

QString EqualizerDialog::sanitizeExportFilename(const QString& name) {
    QString out = name.trimmed();
    if (out.isEmpty()) return QStringLiteral("arris-eq");
    for (QChar& c : out) {
        if (c == QLatin1Char('/') || c == QLatin1Char('\\') || c == QLatin1Char(':') ||
            c == QLatin1Char('*') || c == QLatin1Char('?') || c == QLatin1Char('"') ||
            c == QLatin1Char('<') || c == QLatin1Char('>') || c == QLatin1Char('|') ||
            c.unicode() < 0x20 || c.unicode() == 0x7F) {
            c = QLatin1Char('_');
        }
    }
    out = out.trimmed();
    return out.isEmpty() ? QStringLiteral("arris-eq") : out;
}

void EqualizerDialog::onSaveCustomPreset() {
    bool ok = false;
    const QString suggested = (m_presetName == QStringLiteral("自定义") ||
                               EqualizerModel::findBuiltInPreset(m_presetName).has_value())
                                  ? QStringLiteral("我的均衡")
                                  : m_presetName;
    const QString rawName = QInputDialog::getText(
        this, QStringLiteral("保存预设"), QStringLiteral("输入预设名称 (1–48 字符)："),
        QLineEdit::Normal, suggested, &ok);
    if (!ok) return;
    const QString trimmed = rawName.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > EqualizerModel::MAX_PRESET_NAME_LENGTH) {
        showStatus(QStringLiteral("预设名称需为 1–48 个字符"), true);
        return;
    }
    if (containsControlChars(trimmed)) {
        showStatus(QStringLiteral("预设名称不能包含控制字符"), true);
        return;
    }

    auto existing = decodedCustomPresets();
    std::vector<EqualizerModel::Preset> allPresets = EqualizerModel::builtInPresets();
    allPresets.insert(allPresets.end(), existing.begin(), existing.end());

    EqualizerModel::Preset p{trimmed, m_gainsMb};
    const QString resolvedName = EqualizerModel::nameForImport(p, allPresets);
    p.name = resolvedName;

    if (EqualizerModel::findBuiltInPreset(resolvedName).has_value()) {
        // Exact same name and gains as a built-in preset — select it without duplicating.
        m_presetName = resolvedName;
        syncControlsFromState();
        emitChanged();
        showStatus(QStringLiteral("已匹配内置预设「%1」").arg(resolvedName));
        return;
    }

    auto it = std::find_if(existing.begin(), existing.end(),
                           [&](const EqualizerModel::Preset& item) { return item.name == resolvedName; });
    if (it != existing.end()) {
        *it = p;
    } else {
        if (existing.size() >= EqualizerModel::MAX_IMPORTED_PRESETS) {
            showStatus(QStringLiteral("自定义预设数量已达上限 (64)"), true);
            return;
        }
        existing.push_back(p);
    }

    setDecodedCustomPresets(existing);
    m_presetName = resolvedName;
    rebuildPresetChips();
    syncControlsFromState();
    emitChanged();
    showStatus(QStringLiteral("已保存预设「%1」").arg(resolvedName));
}

void EqualizerDialog::onImportPreset() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("导入均衡器预设"), {},
        QStringLiteral("JSON 预设 (*.json);;所有文件 (*)"));
    if (path.isEmpty()) return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        showStatus(QStringLiteral("无法读取文件"), true);
        return;
    }
    const QByteArray data = file.read(EqualizerModel::MAX_PRESET_FILE_BYTES + 1);
    QString err;
    const auto imported = EqualizerModel::importPresetJson(data, &err);
    if (!imported) {
        showStatus(err.isEmpty() ? QStringLiteral("预设格式无效") : err, true);
        return;
    }
    if (containsControlChars(imported->name)) {
        showStatus(QStringLiteral("导入预设名称包含非法控制字符"), true);
        return;
    }

    auto existing = decodedCustomPresets();
    std::vector<EqualizerModel::Preset> allPresets = EqualizerModel::builtInPresets();
    allPresets.insert(allPresets.end(), existing.begin(), existing.end());

    EqualizerModel::Preset p = *imported;
    p.name = EqualizerModel::nameForImport(p, allPresets);

    if (!EqualizerModel::findBuiltInPreset(p.name).has_value()) {
        auto it = std::find_if(existing.begin(), existing.end(),
                               [&](const EqualizerModel::Preset& item) { return item.name == p.name; });
        if (it == existing.end()) {
            if (existing.size() >= EqualizerModel::MAX_IMPORTED_PRESETS) {
                showStatus(QStringLiteral("自定义预设数量已达上限 (64)"), true);
                return;
            }
            existing.push_back(p);
        } else {
            *it = p;
        }
        setDecodedCustomPresets(existing);
    }

    m_presetName = p.name;
    m_gainsMb = p.gainsMb;
    rebuildPresetChips();
    syncControlsFromState();
    emitChanged();
    showStatus(QStringLiteral("已导入「%1」").arg(p.name));
}

void EqualizerDialog::onExportPreset() {
    const QString base = sanitizeExportFilename(
        m_presetName.isEmpty() ? QStringLiteral("arris-eq") : m_presetName);
    const QString suggested = base + QStringLiteral(".json");
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出均衡器预设"), suggested,
        QStringLiteral("JSON 预设 (*.json);;所有文件 (*)"));
    if (path.isEmpty()) return;

    const EqualizerModel::Preset preset{
        m_presetName.isEmpty() ? QStringLiteral("自定义") : m_presetName,
        m_gainsMb,
    };
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        showStatus(QStringLiteral("无法写入文件"), true);
        return;
    }
    const QByteArray payload = EqualizerModel::exportPresetJson(preset);
    if (file.write(payload) != payload.size()) {
        showStatus(QStringLiteral("写入预设文件失败"), true);
        return;
    }
    showStatus(QStringLiteral("已导出预设"));
}

void EqualizerDialog::onReset() {
    EqualizerModel::GainsArray flat{};
    applyPreset(QStringLiteral("平直"), flat);
    showStatus(QStringLiteral("已重置为平直"));
}

void EqualizerDialog::scheduleEmitChanged() {
    m_pendingEmit = true;
    if (m_emitDebounceTimer) {
        m_emitDebounceTimer->start();
    }
}

void EqualizerDialog::flushEmitChanged() {
    if (m_emitDebounceTimer && m_emitDebounceTimer->isActive()) {
        m_emitDebounceTimer->stop();
    }
    if (!m_pendingEmit) return;
    m_pendingEmit = false;
    emit equalizerChanged(m_enabled, m_presetName, m_gainsMb, m_customPresets);
}

void EqualizerDialog::emitChanged() {
    if (m_emitDebounceTimer && m_emitDebounceTimer->isActive()) {
        m_emitDebounceTimer->stop();
    }
    m_pendingEmit = false;
    emit equalizerChanged(m_enabled, m_presetName, m_gainsMb, m_customPresets);
}

void EqualizerDialog::showStatus(const QString& text, bool isError) {
    m_statusIsError = isError;
    if (!m_statusLabel || !m_theme) return;
    const auto& pal = m_theme->palette();
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(QStringLiteral(
        "font-size: 12px; color: %1; background: transparent;")
        .arg(isError ? QStringLiteral("#EF4444") : pal.accentInk.name()));
}

QString EqualizerDialog::formatBandFreq(int hz) {
    return formatFreqLabel(hz);
}

QString EqualizerDialog::formatDb(int gainMb) {
    return formatGainDbShort(gainMb);
}

} // namespace arris

#include "EqualizerDialog.moc"
