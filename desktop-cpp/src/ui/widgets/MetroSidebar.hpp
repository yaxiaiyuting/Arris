#pragma once

#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisIcons.hpp"

#include <QAbstractButton>
#include <QPointer>
#include <QString>
#include <QVariantAnimation>
#include <QWidget>

#include <vector>

namespace arris {

class MetroSidebar : public QWidget {
    Q_OBJECT
public:
    explicit MetroSidebar(ThemeManager* theme, QWidget* parent = nullptr);

    void setCurrentIndex(int index, bool emitSignal = false, bool animate = true);
    void snapIndicator();
    int currentIndex() const noexcept { return m_currentIndex; }

signals:
    void navigationRequested(int index);
    void themeToggleRequested();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void updateVisuals();
    double targetIndicatorY() const;

    ThemeManager* m_theme = nullptr;
    int m_currentIndex = 0;
    double m_indicatorY = 0.0;
    bool m_indicatorInitialized = false;
    QPointer<QVariantAnimation> m_indicatorAnim;
    std::vector<QAbstractButton*> m_navButtons;
    QAbstractButton* m_themeToggleBtn = nullptr;
};

} // namespace arris
