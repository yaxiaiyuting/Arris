#include "ui/player/QueuePanel.hpp"
#include "providers/ArtworkCache.hpp"
#include "ui/widgets/ArrisWidgets.hpp"
#include "ui/widgets/SongListView.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPen>
#include <QVBoxLayout>

#include <algorithm>

namespace arris {

namespace {

class QueueEmptyVinylWidget : public QWidget {
public:
    explicit QueueEmptyVinylWidget(ThemeManager* theme, QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme) {
        setFixedSize(96, 96);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_theme->palette();

        const QPointF c(width() * 0.5, height() * 0.5);
        const double outerR = std::min(width(), height()) * 0.46;

        p.setBrush(ThemeManager::withAlpha(pal.onBackground, pal.isDark ? 0.08 : 0.06));
        p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.12), 1.0));
        p.drawEllipse(c, outerR, outerR);

        p.setBrush(Qt::NoBrush);
        for (double frac : {0.82, 0.68, 0.54}) {
            p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.07), 0.9));
            p.drawEllipse(c, outerR * frac, outerR * frac);
        }

        const double labelR = outerR * 0.34;
        p.setBrush(ThemeManager::withAlpha(pal.primary, 0.25));
        p.setPen(Qt::NoPen);
        p.drawEllipse(c, labelR, labelR);

        p.setBrush(pal.background);
        p.drawEllipse(c, labelR * 0.30, labelR * 0.30);
    }

private:
    ThemeManager* m_theme = nullptr;
};

} // namespace

QueuePanel::QueuePanel(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 12, 12);
    root->setSpacing(12);

    // Header
    auto* header = new QHBoxLayout();
    header->setContentsMargins(4, 0, 4, 0);
    header->setSpacing(8);

    m_titleLabel = new QLabel(QStringLiteral("播放队列"), this);
    header->addWidget(m_titleLabel);

    m_countBadge = new QLabel(QStringLiteral("0 首"), this);
    header->addWidget(m_countBadge);
    header->addStretch(1);

    m_modeBtn = new ArrisIconButton(modeIcon(m_mode), m_theme, 34, false, this);
    m_modeBtn->setFocusPolicy(Qt::NoFocus);
    m_saveBtn = new ArrisIconButton(ArrisIcon::Plus, m_theme, 34, false, this);
    m_saveBtn->setFocusPolicy(Qt::NoFocus);
    m_clearBtn = new ArrisIconButton(ArrisIcon::Trash, m_theme, 34, false, this);
    m_clearBtn->setFocusPolicy(Qt::NoFocus);
    m_saveBtn->setToolTip(QStringLiteral("保存为歌单"));
    m_clearBtn->setToolTip(QStringLiteral("清空队列"));

    connect(m_modeBtn, &QPushButton::clicked, this, [this]() { emit cycleModeRequested(); });
    connect(m_saveBtn, &QPushButton::clicked, this, [this]() { emit saveAsPlaylistRequested(); });
    connect(m_clearBtn, &QPushButton::clicked, this, [this]() { emit clearRequested(); });

    header->addWidget(m_modeBtn);
    header->addWidget(m_saveBtn);
    header->addWidget(m_clearBtn);
    root->addLayout(header);

    // Virtualized queue list view (handles 5,000+ songs at O(1) cost)
    m_listView = new SongListView(m_theme, SongRowDelegate::Style::Queue, this);
    connect(m_listView, &SongListView::queuePlayIndexRequested,
            this, &QueuePanel::playIndexRequested);
    connect(m_listView, &SongListView::queueRemoveIndexRequested,
            this, &QueuePanel::removeIndexRequested);
    connect(m_listView, &SongListView::queueMoveRequested,
            this, &QueuePanel::moveRequested);
    root->addWidget(m_listView, 1);

    // Empty state
    m_emptyState = new QWidget(this);
    auto* emptyLay = new QVBoxLayout(m_emptyState);
    emptyLay->setContentsMargins(24, 32, 24, 32);
    emptyLay->setSpacing(10);
    emptyLay->addStretch(1);

    auto* vinyl = new QueueEmptyVinylWidget(m_theme, m_emptyState);
    emptyLay->addWidget(vinyl, 0, Qt::AlignCenter);

    m_emptyTitle = new QLabel(QStringLiteral("播放队列为空"), m_emptyState);
    m_emptyTitle->setAlignment(Qt::AlignCenter);
    emptyLay->addWidget(m_emptyTitle);

    m_emptyHint = new QLabel(QStringLiteral("在发现、搜索或歌单中点击歌曲开始播放"), m_emptyState);
    m_emptyHint->setAlignment(Qt::AlignCenter);
    m_emptyHint->setWordWrap(true);
    emptyLay->addWidget(m_emptyHint);
    emptyLay->addStretch(1);
    root->addWidget(m_emptyState, 1);

    m_saveBtn->setEnabled(false);
    m_clearBtn->setEnabled(false);
    m_listView->hide();
    m_emptyState->show();

    updateModeButton();
    updateThemeStyles();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            updateThemeStyles();
        });
    }
}

ArrisIcon QueuePanel::modeIcon(QueueMode mode) {
    switch (mode) {
        case QueueMode::Cycle:    return ArrisIcon::RepeatAll;
        case QueueMode::Single:   return ArrisIcon::RepeatOne;
        case QueueMode::Shuffle:  return ArrisIcon::Shuffle;
        case QueueMode::Line:     return ArrisIcon::RepeatLine;
        case QueueMode::Infinity: return ArrisIcon::InfinityFm;
    }
    return ArrisIcon::RepeatAll;
}

QString QueuePanel::modeTooltip(QueueMode mode) {
    if (mode == QueueMode::Infinity) {
        return QStringLiteral("心动无限");
    }
    return modeDisplayName(mode);
}

void QueuePanel::updateModeButton() {
    if (!m_modeBtn) return;
    m_modeBtn->setIconGlyph(modeIcon(m_mode));
    m_modeBtn->setToolTip(modeTooltip(m_mode));
    m_modeBtn->setActive(m_mode == QueueMode::Shuffle ||
                         m_mode == QueueMode::Single ||
                         m_mode == QueueMode::Infinity);
}

void QueuePanel::updateThemeStyles() {
    if (!m_theme) return;
    const auto& pal = m_theme->palette();

    m_titleLabel->setStyleSheet(QStringLiteral(
        "font-size: 20px; font-weight: 700; color: %1; background: transparent;")
        .arg(pal.onBackground.name()));

    m_countBadge->setStyleSheet(QStringLiteral(
        "font-size: 11px; font-weight: 600; color: %1; background: %2;"
        " border-radius: 9px; padding: 2px 8px;")
        .arg(pal.onSurfaceVariant.name(), pal.surfaceVariant.name()));

    m_emptyTitle->setStyleSheet(QStringLiteral(
        "font-size: 15px; font-weight: 600; color: %1; background: transparent;")
        .arg(pal.onSurface.name()));
    m_emptyHint->setStyleSheet(QStringLiteral(
        "font-size: 12px; color: %1; background: transparent;")
        .arg(pal.onSurfaceVariant.name()));
}

void QueuePanel::setArtworkCache(ArtworkCache* cache) {
    if (m_listView) {
        m_listView->setArtworkCache(cache);
    }
}

void QueuePanel::setArtworkResolver(ArtworkResolver fn) {
    // Compatibility shim retained for existing callers until Wave 3 wires setArtworkCache.
    m_artworkResolver = std::move(fn);
}

void QueuePanel::setQueue(const std::vector<SongItem>& items, int currentIndex, QueueMode mode) {
    const int prevIndex = m_currentIndex;
    const size_t prevSize = m_itemCount;
    m_itemCount = items.size();
    m_currentIndex = currentIndex;
    m_mode = mode;

    updateModeButton();
    m_countBadge->setText(QStringLiteral("%1 首").arg(m_itemCount));

    const bool hasItems = m_itemCount > 0;
    m_saveBtn->setEnabled(hasItems);
    m_clearBtn->setEnabled(hasItems);
    m_listView->setVisible(hasItems);
    m_emptyState->setVisible(!hasItems);

    m_listView->setQueue(items, currentIndex);

    if (hasItems && m_currentIndex >= 0 && m_currentIndex < static_cast<int>(m_itemCount) &&
        (prevIndex != m_currentIndex || prevSize == 0)) {
        scrollToCurrent();
    }
}

void QueuePanel::setCurrentIndex(int currentIndex) {
    if (m_currentIndex == currentIndex) return;
    m_currentIndex = currentIndex;
    if (m_listView) {
        m_listView->setQueueCurrentIndex(currentIndex);
        if (m_itemCount > 0 && currentIndex >= 0 && currentIndex < static_cast<int>(m_itemCount)) {
            scrollToCurrent();
        }
    }
}

void QueuePanel::setQueueMode(QueueMode mode) {
    if (m_mode == mode) return;
    m_mode = mode;
    updateModeButton();
}

void QueuePanel::scrollToCurrent() {
    if (!m_listView || !m_listView->songModel()) return;
    const int row = m_listView->songModel()->currentRowForQueue();
    if (row >= 0) {
        m_listView->scrollToRowCentered(row);
    }
}

} // namespace arris
