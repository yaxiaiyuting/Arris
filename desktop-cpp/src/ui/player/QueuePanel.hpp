#pragma once

#include "core/Models.hpp"
#include "core/QueueEngine.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisIcons.hpp"

#include <QPixmap>
#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

class QLabel;

namespace arris {

class ArrisIconButton;
class ArtworkCache;
class SongListView;

class QueuePanel : public QWidget {
    Q_OBJECT
public:
    using ArtworkResolver = std::function<void(const QString& url, std::function<void(const QPixmap&)>)>;

    explicit QueuePanel(ThemeManager* theme, QWidget* parent = nullptr);

    void setQueue(const std::vector<SongItem>& items, int currentIndex, QueueMode mode);
    void setCurrentIndex(int currentIndex);
    void setQueueMode(QueueMode mode);
    void setArtworkCache(ArtworkCache* cache);
    void setArtworkResolver(ArtworkResolver fn);

signals:
    void playIndexRequested(int index);
    void removeIndexRequested(int index);
    void moveRequested(int fromIndex, int toIndex);
    void cycleModeRequested();
    void saveAsPlaylistRequested();
    void clearRequested();

private:
    void updateThemeStyles();
    void updateModeButton();
    void scrollToCurrent();

    static ArrisIcon modeIcon(QueueMode mode);
    static QString modeTooltip(QueueMode mode);

    ThemeManager* m_theme = nullptr;
    size_t m_itemCount = 0;
    int m_currentIndex = -1;
    QueueMode m_mode = QueueMode::Cycle;
    ArtworkResolver m_artworkResolver;

    QLabel* m_titleLabel = nullptr;
    QLabel* m_countBadge = nullptr;
    ArrisIconButton* m_modeBtn = nullptr;
    ArrisIconButton* m_saveBtn = nullptr;
    ArrisIconButton* m_clearBtn = nullptr;

    SongListView* m_listView = nullptr;
    QWidget* m_emptyState = nullptr;
    QLabel* m_emptyTitle = nullptr;
    QLabel* m_emptyHint = nullptr;
};

} // namespace arris
