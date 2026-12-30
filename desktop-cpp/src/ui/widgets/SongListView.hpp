#pragma once

#include "core/Models.hpp"
#include "providers/ArtworkCache.hpp"
#include "ui/ThemeManager.hpp"

#include <QAbstractListModel>
#include <QHash>
#include <QListView>
#include <QPoint>
#include <QSet>
#include <QString>
#include <QStyledItemDelegate>
#include <QTimer>

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace arris {

/// Virtualized song list model supporting flat lists (with optional filter & selection)
/// and sectioned queue lists (Past / Now Playing / Up Next).
class SongListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum class EntryKind : uint8_t {
        Song = 0,
        SectionHeader = 1,
    };

    struct QueueEntry {
        EntryKind kind = EntryKind::Song;
        int queueIndex = -1;
        bool isCurrent = false;
        bool isUpcoming = false;
        bool canMoveUp = false;
        bool canMoveDown = false;
        QString headerTitle;
        int headerCount = 0;
        bool headerEmphasized = false;
        bool headerPlayingBars = false;
    };

    enum Roles : int {
        EntryKindRole = Qt::UserRole + 1,
        SourceIndexRole,
        IndexBadgeRole,
        TitleRole,
        SubtitleRole,
        DurationTextRole,
        CoverUrlRole,
        SourceBadgeRole,
        IsVipRole,
        IsActiveRole,
        IsSelectedRole,
        IsUpcomingRole,
        CanMoveUpRole,
        CanMoveDownRole,
        HeaderTitleRole,
        HeaderCountRole,
        HeaderEmphasizedRole,
        HeaderPlayingBarsRole,
    };

    explicit SongListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

    // Flat song list mode (PlaylistDetail, AlbumDetail, ArtistDetail, Library, LocalPlaylist, Search)
    void setSongs(const std::vector<SongItem>& songs, bool showIndexBadges = true);
    void setFilterText(const QString& text);
    const QString& filterText() const noexcept { return m_filterText; }
    const std::vector<SongItem>& allSongs() const noexcept { return m_songs; }
    std::vector<SongItem> visibleSongs() const;
    int visibleSongCount() const noexcept;
    const SongItem* songAtRow(int row) const noexcept;
    int sourceIndexAtRow(int row) const noexcept;

    // Sectioned queue mode (QueuePanel)
    void setQueue(const std::vector<SongItem>& songs, int currentIndex);
    void setQueueCurrentIndex(int currentIndex);
    int currentRowForQueue() const noexcept { return m_queueCurrentRow; }
    bool isQueueMode() const noexcept { return m_isQueueMode; }

    // O(1) active highlight
    void setActiveSong(const std::optional<TrackKey>& key);
    const std::optional<TrackKey>& activeSong() const noexcept { return m_activeKey; }

    // O(1) multi-selection mode
    void setSelectionMode(bool enabled);
    bool selectionMode() const noexcept { return m_selectionMode; }
    bool toggleSelectionAtRow(int row);
    void selectAllVisible();
    void clearSelection();
    int selectedCount() const noexcept { return static_cast<int>(m_selectedKeys.size()); }
    const std::unordered_set<TrackKey, TrackKeyHash>& selectedKeys() const noexcept { return m_selectedKeys; }
    void pruneSelectionToAllSongs();

private:
    void rebuildVisibleIndices();
    void rebuildQueueEntries();
    void rebuildKeyIndex();

    bool m_isQueueMode = false;
    bool m_showIndexBadges = true;
    bool m_selectionMode = false;
    int m_queueCurrentIndex = -1;
    int m_queueCurrentRow = -1;
    QString m_filterText;

    std::vector<SongItem> m_songs;
    std::vector<int> m_visibleIndices;
    std::vector<QueueEntry> m_queueEntries;
    std::unordered_map<TrackKey, std::vector<int>, TrackKeyHash> m_keyToRows;
    std::optional<TrackKey> m_activeKey;
    std::unordered_set<TrackKey, TrackKeyHash> m_selectedKeys;
};

/// Pure QPainter virtualized delegate matching Arris flagship SongRowWidget aesthetics.
class SongRowDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    enum class Style : uint8_t {
        List = 0,
        Queue = 1,
        Compact = 2,
    };

    enum class HoverAction : uint8_t {
        None = 0,
        PlayNext,
        More,
        MoveUp,
        MoveDown,
        Remove,
    };

    SongRowDelegate(ThemeManager* theme, Style style, QObject* parent = nullptr);

    void setArtworkCache(ArtworkCache* cache) noexcept { m_artwork = cache; }
    void setHovered(int row, HoverAction action) noexcept {
        m_hoveredRow = row;
        m_hoveredAction = action;
    }
    void setPressed(int row, HoverAction action) noexcept {
        m_pressedRow = row;
        m_pressedAction = action;
    }

    HoverAction hitTestAction(const QModelIndex& index,
                              const QRect& visualRect,
                              const QPoint& pos) const;
    QRect actionButtonRect(const QModelIndex& index,
                           const QRect& visualRect,
                           HoverAction action) const;
    QString tooltipForAction(HoverAction action) const;

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override;
    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;

    static constexpr int kThumbRequestPx = 96;

private:
    struct ActionRects {
        QRect playNext;
        QRect more;
        QRect moveUp;
        QRect moveDown;
        QRect remove;
    };

    ActionRects computeActionRects(const QModelIndex& index, const QRect& rowRect) const;
    QPixmap vinylPlaceholder(int edgePx, const QString& title, bool isDark) const;

    ThemeManager* m_theme = nullptr;
    ArtworkCache* m_artwork = nullptr;
    Style m_style = Style::List;
    int m_hoveredRow = -1;
    HoverAction m_hoveredAction = HoverAction::None;
    int m_pressedRow = -1;
    HoverAction m_pressedAction = HoverAction::None;
};

/// Virtualized QListView with viewport-only lazy artwork loading, hover action buttons,
/// crisp theme updates (zero widget rebuilds), and smooth per-pixel scrolling for 5,000+ songs.
class SongListView : public QListView {
    Q_OBJECT
public:
    explicit SongListView(ThemeManager* theme,
                          SongRowDelegate::Style style = SongRowDelegate::Style::List,
                          QWidget* parent = nullptr);

    SongListModel* songModel() const noexcept { return m_model; }
    void setArtworkCache(ArtworkCache* cache);

    void setSongs(const std::vector<SongItem>& songs, bool showIndexBadges = true);
    void setFilterText(const QString& text);
    void setQueue(const std::vector<SongItem>& songs, int currentIndex);
    void setQueueCurrentIndex(int currentIndex);
    void setActiveSong(const std::optional<TrackKey>& key);
    void setSelectionMode(bool enabled);
    void scrollToRowCentered(int row);
    void scrollToTop();

protected:
    using QListView::selectionChanged;

signals:
    void songActivated(const arris::SongItem& song, int sourceIndex);
    void playNextClicked(const arris::SongItem& song);
    void moreClicked(const arris::SongItem& song, const QPoint& globalPos);
    void selectionChanged();
    void queuePlayIndexRequested(int queueIndex);
    void queueRemoveIndexRequested(int queueIndex);
    void queueMoveRequested(int fromIndex, int toIndex);

protected:
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool viewportEvent(QEvent* event) override;

private:
    void applyTheme();
    void scheduleVisibleArtworkLoad();
    void loadVisibleArtwork();
    void repaintRow(int row);

    ThemeManager* m_theme = nullptr;
    ArtworkCache* m_artwork = nullptr;
    SongRowDelegate::Style m_style = SongRowDelegate::Style::List;
    SongListModel* m_model = nullptr;
    SongRowDelegate* m_delegate = nullptr;

    int m_hoveredRow = -1;
    SongRowDelegate::HoverAction m_hoveredAction = SongRowDelegate::HoverAction::None;
    int m_pressedRow = -1;
    SongRowDelegate::HoverAction m_pressedAction = SongRowDelegate::HoverAction::None;

    uint64_t m_artGen = 0;
    QSet<QString> m_requestedUrls;
    QTimer m_artTimer;
    int m_pendingScrollRow = -1;
};

} // namespace arris
