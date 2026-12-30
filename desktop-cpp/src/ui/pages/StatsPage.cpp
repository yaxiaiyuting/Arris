#include "ui/pages/StatsPage.hpp"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QToolTip>

#include <algorithm>

namespace arris {

// ---------------------------------------------------------------------------
// FourteenDayBarChartWidget
// ---------------------------------------------------------------------------
FourteenDayBarChartWidget::FourteenDayBarChartWidget(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    setMouseTracking(true);
    setMinimumHeight(200);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void FourteenDayBarChartWidget::setPoints(const std::vector<DayPoint>& points) {
    m_points = points;
    m_hoverIndex = -1;
    update();
}

int FourteenDayBarChartWidget::indexAtX(int x) const {
    if (m_points.empty()) return -1;
    const int leftPad = 12;
    const int rightPad = 12;
    const double usableW = std::max(1, width() - leftPad - rightPad);
    if (x < leftPad || x > width() - rightPad) return -1;
    const double step = usableW / static_cast<double>(m_points.size());
    const int idx = static_cast<int>((x - leftPad) / step);
    if (idx < 0 || idx >= static_cast<int>(m_points.size())) return -1;
    return idx;
}

QString FourteenDayBarChartWidget::formatTooltipDuration(int64_t ms) {
    if (ms <= 0) return QStringLiteral("0 分钟");
    const int64_t totalMin = ms / 60000;
    const int64_t sec = (ms / 1000) % 60;
    if (totalMin >= 60) {
        return QStringLiteral("%1 小时 %2 分钟").arg(totalMin / 60).arg(totalMin % 60);
    }
    if (totalMin > 0) {
        return QStringLiteral("%1 分钟").arg(totalMin);
    }
    return QStringLiteral("%1 秒").arg(sec);
}

void FourteenDayBarChartWidget::mouseMoveEvent(QMouseEvent* event) {
    const int idx = indexAtX(static_cast<int>(event->position().x()));
    if (idx != m_hoverIndex) {
        m_hoverIndex = idx;
        update();
    }
    if (idx >= 0 && idx < static_cast<int>(m_points.size())) {
        const auto& pt = m_points[static_cast<size_t>(idx)];
        const QString tip = QStringLiteral("%1\n收听时长：%2")
                                .arg(pt.dayKey, formatTooltipDuration(pt.ms));
        QToolTip::showText(event->globalPosition().toPoint(), tip, this);
    } else {
        QToolTip::hideText();
    }
}

void FourteenDayBarChartWidget::leaveEvent(QEvent*) {
    if (m_hoverIndex != -1) {
        m_hoverIndex = -1;
        update();
    }
    QToolTip::hideText();
}

void FourteenDayBarChartWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};
    if (m_points.empty()) return;

    const int leftPad = 12;
    const int rightPad = 12;
    const int topPad = 24;
    const int bottomPad = 28;
    const int baseY = height() - bottomPad;
    const int chartH = std::max(10, baseY - topPad);
    const double usableW = std::max(1, width() - leftPad - rightPad);

    int64_t maxMs = 0;
    for (const auto& pt : m_points) {
        maxMs = std::max(maxMs, pt.ms);
    }
    if (maxMs <= 0) maxMs = 60000;

    // Subtle horizontal grid lines (50% and 100%)
    p.setPen(QPen(ThemeManager::withAlpha(palette.outlineVariant, 0.35), 1.0, Qt::DashLine));
    p.drawLine(leftPad, topPad, width() - rightPad, topPad);
    p.drawLine(leftPad, topPad + chartH / 2, width() - rightPad, topPad + chartH / 2);

    // Baseline
    p.setPen(QPen(ThemeManager::withAlpha(palette.outlineVariant, 0.7), 1.0));
    p.drawLine(leftPad, baseY, width() - rightPad, baseY);

    // Subtle max label top-left
    QFont tinyFont = font();
    tinyFont.setPixelSize(11);
    p.setFont(tinyFont);
    p.setPen(ThemeManager::withAlpha(palette.onSurfaceVariant, 0.8));
    const int maxMin = static_cast<int>(std::max<int64_t>(1, (maxMs + 59999) / 60000));
    p.drawText(QRect(leftPad, 2, 120, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("峰值 %1 分钟").arg(maxMin));

    const double step = usableW / static_cast<double>(m_points.size());
    const double barW = std::clamp(step * 0.56, 8.0, 28.0);
    // Use accentInk in Light Mode so pale presets (e.g. 素白) remain crisp and legible
    const QColor baseBarColor = palette.isDark ? palette.primary : palette.accentInk;
    const QColor hoverBarColor = palette.isDark
        ? baseBarColor.lighter(115)
        : ThemeManager::lerpColor(baseBarColor, palette.onSurface, 0.14);

    for (size_t i = 0; i < m_points.size(); ++i) {
        const auto& pt = m_points[i];
        const double cx = leftPad + step * (static_cast<double>(i) + 0.5);
        const bool hovered = (static_cast<int>(i) == m_hoverIndex);

        if (pt.ms > 0) {
            const double frac = static_cast<double>(pt.ms) / static_cast<double>(maxMs);
            const double h = std::max(4.0, frac * static_cast<double>(chartH));
            const QRectF barRect(cx - barW / 2.0, static_cast<double>(baseY) - h, barW, h);
            p.setPen(Qt::NoPen);
            p.setBrush(hovered ? hoverBarColor : baseBarColor);
            p.drawRoundedRect(barRect, 5.0, 5.0);
            // Flatten bottom edge cleanly against baseline
            if (h > 6.0) {
                p.drawRect(QRectF(barRect.left(), barRect.bottom() - 5.0, barRect.width(), 5.0));
            }
        } else {
            const QRectF stub(cx - barW / 2.0, baseY - 2.0, barW, 2.0);
            p.setPen(Qt::NoPen);
            p.setBrush(ThemeManager::withAlpha(palette.outlineVariant, hovered ? 0.9 : 0.45));
            p.drawRoundedRect(stub, 1.0, 1.0);
        }

        // Day label (unpadded: "4", "5", ...)
        const bool isLast = (i + 1 == m_points.size());
        p.setPen(hovered || isLast ? palette.onSurface : palette.onSurfaceVariant);
        QFont labelFont = font();
        labelFont.setPixelSize(11);
        labelFont.setBold(hovered || isLast);
        p.setFont(labelFont);
        p.drawText(QRectF(cx - step / 2.0, baseY + 6, step, 18),
                   Qt::AlignHCenter | Qt::AlignVCenter,
                   pt.label);
    }
}

// ---------------------------------------------------------------------------
// ShareBarWidget
// ---------------------------------------------------------------------------
ShareBarWidget::ShareBarWidget(ThemeManager* theme,
                               const QString& label,
                               const QString& detailText,
                               double ratio,
                               const QColor& barColor,
                               QWidget* parent)
    : QWidget(parent),
      m_theme(theme),
      m_label(label),
      m_detail(detailText),
      m_ratio(std::clamp(ratio, 0.0, 1.0)),
      m_barColor(barColor) {
    setMinimumHeight(38);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void ShareBarWidget::setValues(const QString& label,
                               const QString& detailText,
                               double ratio,
                               const QColor& barColor) {
    m_label = label;
    m_detail = detailText;
    m_ratio = std::clamp(ratio, 0.0, 1.0);
    m_barColor = barColor;
    update();
}

void ShareBarWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};
    const QColor defaultFill = palette.isDark ? palette.primary : palette.accentInk;
    const QColor fill = m_barColor.isValid() ? m_barColor : defaultFill;

    QFont detailFont = font();
    detailFont.setPixelSize(12);
    const QFontMetrics detailFm(detailFont);
    constexpr int kGap = 12;
    const int maxDetailW = std::max(40, width() * 2 / 5);
    const int detailW = std::min(detailFm.horizontalAdvance(m_detail) + 2, maxDetailW);
    const int labelAvailW = std::max(0, width() - detailW - kGap);

    QFont labelFont = font();
    labelFont.setPixelSize(13);
    labelFont.setWeight(QFont::DemiBold);
    const QFontMetrics fm(labelFont);
    const QString elidedLabel = fm.elidedText(m_label, Qt::ElideRight, labelAvailW);
    p.setFont(labelFont);
    p.setPen(palette.onSurface);
    p.drawText(QRect(0, 0, labelAvailW, 20), Qt::AlignLeft | Qt::AlignVCenter, elidedLabel);

    const QString elidedDetail = detailFm.elidedText(m_detail, Qt::ElideRight, detailW);
    p.setFont(detailFont);
    p.setPen(palette.onSurfaceVariant);
    p.drawText(QRect(width() - detailW, 0, detailW, 20), Qt::AlignRight | Qt::AlignVCenter, elidedDetail);

    const QRectF track(0, 24, width(), 8);
    p.setPen(Qt::NoPen);
    p.setBrush(palette.surfaceContainerHighest);
    p.drawRoundedRect(track, 4.0, 4.0);

    if (m_ratio > 0.0) {
        const double fillW = std::max(8.0, track.width() * m_ratio);
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(track.left(), track.top(), fillW, track.height()), 4.0, 4.0);
    }
}

// ---------------------------------------------------------------------------
// StatsPage
// ---------------------------------------------------------------------------
StatsPage::StatsPage(ThemeManager* theme, StatsTracker* tracker, QWidget* parent)
    : QWidget(parent), m_theme(theme), m_tracker(tracker) {
    buildUi();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &StatsPage::refresh);
    }
    refresh();
}

void StatsPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));

    m_content = new QWidget(m_scroll);
    m_content->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* contentLayout = new QVBoxLayout(m_content);
    contentLayout->setContentsMargins(28, 16, 28, 32);
    contentLayout->setSpacing(18);

    m_masthead = new ArrisMasthead(QStringLiteral("统计"), m_theme, true, m_content);
    contentLayout->addWidget(m_masthead);

    m_bodyLayout = new QVBoxLayout();
    m_bodyLayout->setContentsMargins(0, 0, 0, 0);
    m_bodyLayout->setSpacing(16);
    contentLayout->addLayout(m_bodyLayout);
    contentLayout->addStretch(1);

    m_scroll->setWidget(m_content);
    root->addWidget(m_scroll);
}

void StatsPage::clearLayout(QLayout* layout) {
    if (!layout) return;
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        } else if (QLayout* sub = item->layout()) {
            clearLayout(sub);
        }
        delete item;
    }
}

QString StatsPage::formatHoursMinutes(int64_t ms) {
    if (ms <= 0) return QStringLiteral("0 分钟");
    const int64_t totalMin = ms / 60000;
    const int64_t h = totalMin / 60;
    const int64_t m = totalMin % 60;
    if (h > 0) {
        return QStringLiteral("%1 小时 %2 分钟").arg(h).arg(m);
    }
    if (m > 0) {
        return QStringLiteral("%1 分钟").arg(m);
    }
    return QStringLiteral("%1 秒").arg(ms / 1000);
}

void StatsPage::refresh() {
    clearLayout(m_bodyLayout);
    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};
    const QColor accentFill = palette.isDark ? palette.primary : palette.accentInk;
    const StatsSnapshot snap = m_tracker ? m_tracker->snapshot() : StatsSnapshot{};

    if (snap.isEmpty()) {
        auto* empty = new CoverLightCard(m_theme, AppShapes::ExtraLarge, m_content);
        auto* vl = new QVBoxLayout(empty);
        vl->setContentsMargins(36, 56, 36, 56);
        vl->setSpacing(12);

        auto* glyph = new ArrisVectorIcon(ArrisIcon::Disc, m_theme, 44, false, empty);
        glyph->setColor(QColor(255, 255, 255, 220));
        glyph->setStrokeWidth(1.5);

        auto* title = new QLabel(QStringLiteral("暂无收听数据"), empty);
        title->setAlignment(Qt::AlignCenter);
        title->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; color: #FFFFFF; background: transparent;"));

        auto* desc = new QLabel(
            QStringLiteral("开始播放音乐后，这里会记录你的累计收听时长、最近 14 天趋势、音源占比以及常听 Top 20。"),
            empty);
        desc->setAlignment(Qt::AlignCenter);
        desc->setWordWrap(true);
        desc->setStyleSheet(QStringLiteral("font-size: 13px; color: rgba(255,255,255,0.82); background: transparent;"));

        vl->addWidget(glyph, 0, Qt::AlignHCenter);
        vl->addWidget(title);
        vl->addWidget(desc);
        m_bodyLayout->addWidget(empty);
        return;
    }

    // ---- Hero Row: Total Listening + Daily Average ----
    auto* heroRow = new QHBoxLayout();
    heroRow->setSpacing(14);

    auto* heroCard = new CoverLightCard(m_theme, AppShapes::ExtraLarge, m_content);
    auto* heroLayout = new QVBoxLayout(heroCard);
    heroLayout->setContentsMargins(24, 22, 24, 22);
    heroLayout->setSpacing(8);

    auto* heroKicker = new QLabel(QStringLiteral("累计收听"), heroCard);
    heroKicker->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: rgba(255,255,255,0.78); background: transparent;"));

    auto* heroTotal = new QLabel(formatHoursMinutes(snap.totalMs), heroCard);
    heroTotal->setStyleSheet(QStringLiteral("font-size: 32px; font-weight: 800; color: #FFFFFF; background: transparent;"));

    QString metaText = QStringLiteral("%1 次完整播放  ·  %2 个活跃日").arg(snap.totalPlays).arg(snap.activeDays());
    if (!snap.firstDayKey.isEmpty()) {
        metaText += QStringLiteral("  ·  自 %1 起").arg(snap.firstDayKey);
    }
    auto* heroMeta = new QLabel(metaText, heroCard);
    heroMeta->setStyleSheet(QStringLiteral("font-size: 13px; color: rgba(255,255,255,0.80); background: transparent;"));

    heroLayout->addWidget(heroKicker);
    heroLayout->addWidget(heroTotal);
    heroLayout->addWidget(heroMeta);

    auto* avgCard = new ArrisSurface(m_theme, AppShapes::ExtraLarge, true, m_content);
    avgCard->setMinimumWidth(220);
    auto* avgLayout = new QVBoxLayout(avgCard);
    avgLayout->setContentsMargins(22, 22, 22, 22);
    avgLayout->setSpacing(8);

    const int64_t avgMs = m_tracker ? m_tracker->dailyAverageMs() : 0;
    auto* avgKicker = new QLabel(QStringLiteral("日均收听"), avgCard);
    avgKicker->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));

    auto* avgValue = new QLabel(formatHoursMinutes(avgMs), avgCard);
    avgValue->setStyleSheet(QStringLiteral("font-size: 24px; font-weight: 700; color: %1; background: transparent;").arg(palette.accentInk.name()));

    auto* avgSub = new QLabel(QStringLiteral("按有播放记录的天数平均"), avgCard);
    avgSub->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));

    avgLayout->addWidget(avgKicker);
    avgLayout->addWidget(avgValue);
    avgLayout->addStretch();
    avgLayout->addWidget(avgSub);

    heroRow->addWidget(heroCard, 2);
    heroRow->addWidget(avgCard, 1);
    m_bodyLayout->addLayout(heroRow);

    // ---- 14-day Bar Chart ----
    auto* chartCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_content);
    auto* chartLayout = new QVBoxLayout(chartCard);
    chartLayout->setContentsMargins(20, 18, 20, 16);
    chartLayout->setSpacing(10);

    auto* chartTitle = new QLabel(QStringLiteral("最近 14 天"), chartCard);
    chartTitle->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 700; color: %1; background: transparent;").arg(palette.onSurface.name()));
    chartLayout->addWidget(chartTitle);

    auto* chart = new FourteenDayBarChartWidget(m_theme, chartCard);
    if (m_tracker) chart->setPoints(m_tracker->recentDaySeries(14));
    chartLayout->addWidget(chart);
    m_bodyLayout->addWidget(chartCard);

    // ---- Source Share ----
    const auto shares = m_tracker ? m_tracker->sourceShares() : std::vector<SourceShare>{};
    if (!shares.empty()) {
        auto* shareCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_content);
        auto* shareLayout = new QVBoxLayout(shareCard);
        shareLayout->setContentsMargins(20, 18, 20, 18);
        shareLayout->setSpacing(12);

        auto* shareTitle = new QLabel(QStringLiteral("音源占比"), shareCard);
        shareTitle->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 700; color: %1; background: transparent;").arg(palette.onSurface.name()));
        shareLayout->addWidget(shareTitle);

        for (size_t i = 0; i < shares.size(); ++i) {
            const auto& sh = shares[i];
            const MusicSource src = parseSourceKey(sh.sourceKey.toStdString());
            QColor barColor = accentFill;
            if (src == MusicSource::QqMusic) barColor = QColor(0x3B, 0x82, 0xF6);
            else if (src == MusicSource::Bilibili) barColor = QColor(0xF4, 0x72, 0xB6);
            else if (src == MusicSource::Local) barColor = QColor(0xF5, 0x9E, 0x0B);

            const double ratio = snap.totalMs > 0
                ? static_cast<double>(sh.ms) / static_cast<double>(snap.totalMs)
                : 0.0;
            const QString detail = QStringLiteral("%1%  ·  %2  ·  %3 次")
                                       .arg(sh.percent)
                                       .arg(formatHoursMinutes(sh.ms))
                                       .arg(sh.plays);
            auto* bar = new ShareBarWidget(m_theme, sourceFriendlyName(src), detail, ratio, barColor, shareCard);
            shareLayout->addWidget(bar);
        }
        m_bodyLayout->addWidget(shareCard);
    }

    // ---- Top 20 Songs ----
    const auto top = m_tracker ? m_tracker->topSongs(StatsLimits::kTopSongs) : std::vector<SongStat>{};
    if (!top.empty()) {
        auto* topCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_content);
        auto* topLayout = new QVBoxLayout(topCard);
        topLayout->setContentsMargins(20, 18, 20, 18);
        topLayout->setSpacing(10);

        auto* topTitle = new QLabel(QStringLiteral("常听歌曲 Top 20"), topCard);
        topTitle->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 700; color: %1; background: transparent;").arg(palette.onSurface.name()));
        topLayout->addWidget(topTitle);

        const int64_t peakMs = std::max<int64_t>(1, top.front().ms);
        for (size_t i = 0; i < top.size(); ++i) {
            const auto& st = top[i];
            auto* row = new QWidget(topCard);
            auto* hl = new QHBoxLayout(row);
            hl->setContentsMargins(2, 4, 2, 4);
            hl->setSpacing(12);

            auto* rank = new QLabel(QString::number(i + 1), row);
            rank->setFixedSize(28, 24);
            rank->setAlignment(Qt::AlignCenter);
            if (i < 3) {
                const QColor badgeBg = (i == 0)
                    ? (palette.isDark ? QColor(0xF5, 0x9E, 0x0B, 64) : QColor(0xF5, 0x9E, 0x0B, 46))
                    : (i == 1)
                        ? (palette.isDark ? QColor(0xCB, 0xD5, 0xE1, 52) : QColor(0x64, 0x74, 0x8B, 34))
                        : (palette.isDark ? QColor(0xD9, 0x77, 0x06, 56) : QColor(0xC2, 0x41, 0x0C, 36));
                const QColor badgeFg = (i == 0)
                    ? (palette.isDark ? QColor(0xFC, 0xD3, 0x4D) : QColor(0x92, 0x40, 0x0E))
                    : (i == 1)
                        ? (palette.isDark ? QColor(0xE2, 0xE8, 0xF0) : QColor(0x33, 0x41, 0x55))
                        : (palette.isDark ? QColor(0xFD, 0xBA, 0x74) : QColor(0x9A, 0x34, 0x12));
                rank->setStyleSheet(
                    QStringLiteral("font-size: 12px; font-weight: 800; color: %1; "
                                   "background: rgba(%2,%3,%4,%5); border-radius: 12px;")
                        .arg(badgeFg.name())
                        .arg(badgeBg.red()).arg(badgeBg.green()).arg(badgeBg.blue())
                        .arg(badgeBg.alphaF(), 0, 'f', 2));
            } else {
                rank->setStyleSheet(
                    QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;")
                        .arg(palette.onSurfaceVariant.name()));
            }

            const QString labelText = st.artist.isEmpty()
                ? st.name
                : QStringLiteral("%1  —  %2").arg(st.name, st.artist);
            const QString detailText = QStringLiteral("%1  ·  %2 次")
                                           .arg(formatHoursMinutes(st.ms))
                                           .arg(st.plays);
            const double ratio = static_cast<double>(st.ms) / static_cast<double>(peakMs);

            auto* bar = new ShareBarWidget(m_theme, labelText, detailText, ratio, accentFill, row);

            hl->addWidget(rank);
            hl->addWidget(bar, 1);
            topLayout->addWidget(row);
        }
        m_bodyLayout->addWidget(topCard);
    }

    // ---- Clear Stats Action ----
    auto* footer = new QHBoxLayout();
    footer->addStretch();
    auto* clearBtn = new ArrisButton(QStringLiteral("清空统计"), m_theme, ArrisButton::Style::Ghost, m_content);
    connect(clearBtn, &QPushButton::clicked, this, &StatsPage::onClearClicked);
    footer->addWidget(clearBtn);
    m_bodyLayout->addLayout(footer);
}

void StatsPage::onClearClicked() {
    QPointer<StatsPage> self(this);
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("清空收听统计"),
        QStringLiteral("确定要清空所有收听时长、历史趋势和常听榜单吗？此操作无法撤销。"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (!self || ans != QMessageBox::Yes) return;

    if (m_tracker) {
        m_tracker->clear();
        m_tracker->save();
    }
    emit statsCleared();
    refresh();
}

} // namespace arris
