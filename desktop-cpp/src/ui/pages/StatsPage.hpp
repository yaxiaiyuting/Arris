#pragma once

#include "core/StatsTracker.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWidget>

#include <vector>

namespace arris {

class FourteenDayBarChartWidget : public QWidget {
    Q_OBJECT
public:
    explicit FourteenDayBarChartWidget(ThemeManager* theme, QWidget* parent = nullptr);

    void setPoints(const std::vector<DayPoint>& points);
    QSize sizeHint() const override { return {640, 210}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    int indexAtX(int x) const;
    static QString formatTooltipDuration(int64_t ms);

    ThemeManager* m_theme = nullptr;
    std::vector<DayPoint> m_points;
    int m_hoverIndex = -1;
};

class ShareBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit ShareBarWidget(ThemeManager* theme,
                            const QString& label,
                            const QString& detailText,
                            double ratio,
                            const QColor& barColor = {},
                            QWidget* parent = nullptr);

    void setValues(const QString& label,
                   const QString& detailText,
                   double ratio,
                   const QColor& barColor = {});
    QSize sizeHint() const override { return {360, 38}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    QString m_label;
    QString m_detail;
    double m_ratio = 0.0;
    QColor m_barColor;
};

class StatsPage : public QWidget {
    Q_OBJECT
public:
    explicit StatsPage(ThemeManager* theme,
                       StatsTracker* tracker = nullptr,
                       QWidget* parent = nullptr);

    void refresh();

signals:
    void songKeyClicked(const QString& songKey);
    void statsCleared();

private:
    void buildUi();
    void onClearClicked();
    static QString formatHoursMinutes(int64_t ms);
    static void clearLayout(QLayout* layout);

    ThemeManager* m_theme = nullptr;
    StatsTracker* m_tracker = nullptr;

    QScrollArea* m_scroll = nullptr;
    QWidget* m_content = nullptr;
    ArrisMasthead* m_masthead = nullptr;
    QVBoxLayout* m_bodyLayout = nullptr;
};

} // namespace arris
