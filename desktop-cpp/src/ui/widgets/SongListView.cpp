#include "ui/widgets/SongListView.hpp"

#include "ui/widgets/ArrisIcons.hpp"

#include <QConicalGradient>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>
#include <QToolTip>

#include <algorithm>
#include <array>
#include <cmath>

namespace arris {

// ===========================================================================
// SongListModel
// ===========================================================================
SongListModel::SongListModel(QObject* parent) : QAbstractListModel(parent) {}

int SongListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return m_isQueueMode
        ? static_cast<int>(m_queueEntries.size())
        : static_cast<int>(m_visibleIndices.size());
}

QVariant SongListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid()) return {};
    const int row = index.row();

    if (m_isQueueMode) {
        if (row < 0 || row >= static_cast<int>(m_queueEntries.size())) return {};
        const QueueEntry& entry = m_queueEntries[static_cast<size_t>(row)];
        if (entry.kind == EntryKind::SectionHeader) {
            switch (role) {
                case EntryKindRole:         return static_cast<int>(EntryKind::SectionHeader);
                case SourceIndexRole:       return -1;
                case Qt::DisplayRole:
                case HeaderTitleRole:       return entry.headerTitle;
                case HeaderCountRole:       return entry.headerCount;
                case HeaderEmphasizedRole:  return entry.headerEmphasized;
                case HeaderPlayingBarsRole: return entry.headerPlayingBars;
                default:                    return {};
            }
        }

        if (entry.queueIndex < 0 || entry.queueIndex >= static_cast<int>(m_songs.size())) return {};
        const SongItem& s = m_songs[static_cast<size_t>(entry.queueIndex)];
        switch (role) {
            case EntryKindRole:         return static_cast<int>(EntryKind::Song);
            case SourceIndexRole:       return entry.queueIndex;
            case IndexBadgeRole:        return 0;
            case Qt::DisplayRole:
            case TitleRole:             return s.nameQ();
            case SubtitleRole: {
                const QString artist = s.artistDisplay();
                return artist.isEmpty() ? QStringLiteral("未知歌手") : artist;
            }
            case DurationTextRole:
                return (s.durationMs && *s.durationMs > 0) ? formatDurationMs(*s.durationMs) : QString();
            case CoverUrlRole:          return s.coverUrl();
            case SourceBadgeRole:       return sourceShortLabel(s.resolvedSource());
            case IsVipRole:             return s.isVipOnly();
            case IsActiveRole:
                return (m_queueCurrentIndex >= 0)
                    ? entry.isCurrent
                    : (m_activeKey.has_value() && s.trackKey() == *m_activeKey);
            case IsSelectedRole:        return m_selectedKeys.find(s.trackKey()) != m_selectedKeys.end();
            case IsUpcomingRole:        return entry.isUpcoming;
            case CanMoveUpRole:         return entry.canMoveUp;
            case CanMoveDownRole:       return entry.canMoveDown;
            default:                    return {};
        }
    }

    if (row < 0 || row >= static_cast<int>(m_visibleIndices.size())) return {};
    const int srcIdx = m_visibleIndices[static_cast<size_t>(row)];
    if (srcIdx < 0 || srcIdx >= static_cast<int>(m_songs.size())) return {};
    const SongItem& s = m_songs[static_cast<size_t>(srcIdx)];

    switch (role) {
        case EntryKindRole:         return static_cast<int>(EntryKind::Song);
        case SourceIndexRole:       return srcIdx;
        case IndexBadgeRole:        return m_showIndexBadges ? (srcIdx + 1) : 0;
        case Qt::DisplayRole:
        case TitleRole:             return s.nameQ();
        case SubtitleRole: {
            QString sub = s.artistDisplay();
            const QString alb = s.albumDisplay();
            if (!alb.isEmpty()) {
                sub = sub.isEmpty() ? alb : (sub + QStringLiteral(" · ") + alb);
            }
            return sub.isEmpty() ? QStringLiteral("未知歌手") : sub;
        }
        case DurationTextRole:
            return (s.durationMs && *s.durationMs > 0) ? formatDurationMs(*s.durationMs) : QString();
        case CoverUrlRole:          return s.coverUrl();
        case SourceBadgeRole:       return sourceShortLabel(s.resolvedSource());
        case IsVipRole:             return s.isVipOnly();
        case IsActiveRole:          return m_activeKey.has_value() && s.trackKey() == *m_activeKey;
        case IsSelectedRole:        return m_selectedKeys.find(s.trackKey()) != m_selectedKeys.end();
        case IsUpcomingRole:        return false;
        case CanMoveUpRole:         return false;
        case CanMoveDownRole:       return false;
        default:                    return {};
    }
}

void SongListModel::setSongs(const std::vector<SongItem>& songs, bool showIndexBadges) {
    beginResetModel();
    m_isQueueMode = false;
    m_showIndexBadges = showIndexBadges;
    m_songs = songs;
    m_queueEntries.clear();
    m_queueCurrentIndex = -1;
    m_queueCurrentRow = -1;
    rebuildVisibleIndices();
    rebuildKeyIndex();
    endResetModel();
}

void SongListModel::setFilterText(const QString& text) {
    const QString trimmed = text.trimmed();
    if (m_filterText == trimmed) return;
    m_filterText = trimmed;
    if (m_isQueueMode) return;
    beginResetModel();
    rebuildVisibleIndices();
    rebuildKeyIndex();
    endResetModel();
}

std::vector<SongItem> SongListModel::visibleSongs() const {
    if (m_isQueueMode) return m_songs;
    std::vector<SongItem> out;
    out.reserve(m_visibleIndices.size());
    for (int idx : m_visibleIndices) {
        if (idx >= 0 && idx < static_cast<int>(m_songs.size())) {
            out.push_back(m_songs[static_cast<size_t>(idx)]);
        }
    }
    return out;
}

int SongListModel::visibleSongCount() const noexcept {
    return m_isQueueMode
        ? static_cast<int>(m_songs.size())
        : static_cast<int>(m_visibleIndices.size());
}

int SongListModel::sourceIndexAtRow(int row) const noexcept {
    if (row < 0) return -1;
    if (m_isQueueMode) {
        if (row >= static_cast<int>(m_queueEntries.size())) return -1;
        const auto& entry = m_queueEntries[static_cast<size_t>(row)];
        return (entry.kind == EntryKind::Song) ? entry.queueIndex : -1;
    }
    if (row >= static_cast<int>(m_visibleIndices.size())) return -1;
    return m_visibleIndices[static_cast<size_t>(row)];
}

const SongItem* SongListModel::songAtRow(int row) const noexcept {
    const int idx = sourceIndexAtRow(row);
    if (idx < 0 || idx >= static_cast<int>(m_songs.size())) return nullptr;
    return &m_songs[static_cast<size_t>(idx)];
}

void SongListModel::setQueue(const std::vector<SongItem>& songs, int currentIndex) {
    beginResetModel();
    m_isQueueMode = true;
    m_showIndexBadges = false;
    m_songs = songs;
    m_visibleIndices.clear();
    m_queueCurrentIndex = currentIndex;
    rebuildQueueEntries();
    rebuildKeyIndex();
    endResetModel();
}

void SongListModel::setQueueCurrentIndex(int currentIndex) {
    if (!m_isQueueMode || m_queueCurrentIndex == currentIndex) return;
    beginResetModel();
    m_queueCurrentIndex = currentIndex;
    rebuildQueueEntries();
    rebuildKeyIndex();
    endResetModel();
}

void SongListModel::setActiveSong(const std::optional<TrackKey>& key) {
    if (m_activeKey == key) return;
    const auto oldKey = m_activeKey;
    m_activeKey = key;

    auto notifyKey = [this](const std::optional<TrackKey>& k) {
        if (!k) return;
        const auto it = m_keyToRows.find(*k);
        if (it == m_keyToRows.end()) return;
        for (int r : it->second) {
            const QModelIndex idx = index(r, 0);
            if (idx.isValid()) {
                emit dataChanged(idx, idx, {IsActiveRole});
            }
        }
    };
    notifyKey(oldKey);
    notifyKey(m_activeKey);
}

void SongListModel::setSelectionMode(bool enabled) {
    if (m_selectionMode == enabled) return;
    m_selectionMode = enabled;
    if (!enabled) {
        m_selectedKeys.clear();
    }
    const int count = rowCount();
    if (count > 0) {
        emit dataChanged(index(0, 0), index(count - 1, 0), {IsSelectedRole});
    }
}

bool SongListModel::toggleSelectionAtRow(int row) {
    const SongItem* s = songAtRow(row);
    if (!s) return false;
    const TrackKey k = s->trackKey();
    bool nowSelected = false;
    if (m_selectedKeys.erase(k) == 0) {
        m_selectedKeys.insert(k);
        nowSelected = true;
    }
    if (const auto it = m_keyToRows.find(k); it != m_keyToRows.end()) {
        for (int r : it->second) {
            const QModelIndex idx = index(r, 0);
            if (idx.isValid()) {
                emit dataChanged(idx, idx, {IsSelectedRole});
            }
        }
    }
    return nowSelected;
}

void SongListModel::selectAllVisible() {
    if (m_isQueueMode) {
        for (const auto& s : m_songs) {
            m_selectedKeys.insert(s.trackKey());
        }
    } else {
        for (int idx : m_visibleIndices) {
            if (idx >= 0 && idx < static_cast<int>(m_songs.size())) {
                m_selectedKeys.insert(m_songs[static_cast<size_t>(idx)].trackKey());
            }
        }
    }
    const int count = rowCount();
    if (count > 0) {
        emit dataChanged(index(0, 0), index(count - 1, 0), {IsSelectedRole});
    }
}

void SongListModel::clearSelection() {
    if (m_selectedKeys.empty()) return;
    m_selectedKeys.clear();
    const int count = rowCount();
    if (count > 0) {
        emit dataChanged(index(0, 0), index(count - 1, 0), {IsSelectedRole});
    }
}

void SongListModel::pruneSelectionToAllSongs() {
    if (m_selectedKeys.empty()) return;
    std::unordered_set<TrackKey, TrackKeyHash> present;
    present.reserve(m_songs.size());
    for (const auto& s : m_songs) {
        present.insert(s.trackKey());
    }
    bool changed = false;
    for (auto it = m_selectedKeys.begin(); it != m_selectedKeys.end();) {
        if (present.find(*it) == present.end()) {
            it = m_selectedKeys.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed) {
        const int count = rowCount();
        if (count > 0) {
            emit dataChanged(index(0, 0), index(count - 1, 0), {IsSelectedRole});
        }
    }
}

void SongListModel::rebuildVisibleIndices() {
    m_visibleIndices.clear();
    m_visibleIndices.reserve(m_songs.size());
    if (m_filterText.isEmpty()) {
        for (size_t i = 0; i < m_songs.size(); ++i) {
            m_visibleIndices.push_back(static_cast<int>(i));
        }
        return;
    }

    for (size_t i = 0; i < m_songs.size(); ++i) {
        const SongItem& s = m_songs[i];
        bool matched = s.nameQ().contains(m_filterText, Qt::CaseInsensitive);
        if (!matched) {
            for (const auto& a : s.artists) {
                if (QString::fromStdString(a.name).contains(m_filterText, Qt::CaseInsensitive)) {
                    matched = true;
                    break;
                }
            }
        }
        if (!matched && s.album && s.album->name) {
            matched = QString::fromStdString(*s.album->name).contains(m_filterText, Qt::CaseInsensitive);
        }
        if (matched) {
            m_visibleIndices.push_back(static_cast<int>(i));
        }
    }
}

void SongListModel::rebuildQueueEntries() {
    m_queueEntries.clear();
    m_queueCurrentRow = -1;
    const int n = static_cast<int>(m_songs.size());
    if (n <= 0) return;

    m_queueEntries.reserve(static_cast<size_t>(n) + 3);
    const bool validCurrent = (m_queueCurrentIndex >= 0 && m_queueCurrentIndex < n);
    const int pastEnd = validCurrent ? m_queueCurrentIndex : 0;
    const int upcomingStart = validCurrent ? (m_queueCurrentIndex + 1) : 0;

    if (pastEnd > 0) {
        QueueEntry hdr;
        hdr.kind = EntryKind::SectionHeader;
        hdr.headerTitle = QStringLiteral("过去播放");
        hdr.headerCount = pastEnd;
        hdr.headerEmphasized = false;
        hdr.headerPlayingBars = false;
        m_queueEntries.push_back(std::move(hdr));

        for (int i = 0; i < pastEnd; ++i) {
            QueueEntry e;
            e.kind = EntryKind::Song;
            e.queueIndex = i;
            e.isCurrent = false;
            e.isUpcoming = false;
            m_queueEntries.push_back(e);
        }
    }

    if (validCurrent) {
        QueueEntry hdr;
        hdr.kind = EntryKind::SectionHeader;
        hdr.headerTitle = QStringLiteral("现在播放");
        hdr.headerCount = 0;
        hdr.headerEmphasized = true;
        hdr.headerPlayingBars = true;
        m_queueEntries.push_back(std::move(hdr));

        m_queueCurrentRow = static_cast<int>(m_queueEntries.size());
        QueueEntry e;
        e.kind = EntryKind::Song;
        e.queueIndex = m_queueCurrentIndex;
        e.isCurrent = true;
        e.isUpcoming = false;
        m_queueEntries.push_back(e);
    }

    const int upcomingCount = n - upcomingStart;
    if (upcomingCount > 0) {
        QueueEntry hdr;
        hdr.kind = EntryKind::SectionHeader;
        hdr.headerTitle = QStringLiteral("将要播放");
        hdr.headerCount = upcomingCount;
        hdr.headerEmphasized = false;
        hdr.headerPlayingBars = false;
        m_queueEntries.push_back(std::move(hdr));

        for (int i = upcomingStart; i < n; ++i) {
            QueueEntry e;
            e.kind = EntryKind::Song;
            e.queueIndex = i;
            e.isCurrent = false;
            e.isUpcoming = true;
            e.canMoveUp = (i > upcomingStart);
            e.canMoveDown = (i < n - 1);
            m_queueEntries.push_back(e);
        }
    }
}

void SongListModel::rebuildKeyIndex() {
    m_keyToRows.clear();
    if (m_isQueueMode) {
        m_keyToRows.reserve(m_songs.size());
        for (size_t row = 0; row < m_queueEntries.size(); ++row) {
            const auto& e = m_queueEntries[row];
            if (e.kind == EntryKind::Song && e.queueIndex >= 0 &&
                e.queueIndex < static_cast<int>(m_songs.size())) {
                m_keyToRows[m_songs[static_cast<size_t>(e.queueIndex)].trackKey()]
                    .push_back(static_cast<int>(row));
            }
        }
    } else {
        m_keyToRows.reserve(m_visibleIndices.size());
        for (size_t row = 0; row < m_visibleIndices.size(); ++row) {
            const int srcIdx = m_visibleIndices[row];
            if (srcIdx >= 0 && srcIdx < static_cast<int>(m_songs.size())) {
                m_keyToRows[m_songs[static_cast<size_t>(srcIdx)].trackKey()]
                    .push_back(static_cast<int>(row));
            }
        }
    }
}

// ===========================================================================
// SongRowDelegate
// ===========================================================================
SongRowDelegate::SongRowDelegate(ThemeManager* theme, Style style, QObject* parent)
    : QStyledItemDelegate(parent), m_theme(theme), m_style(style) {}

SongRowDelegate::ActionRects SongRowDelegate::computeActionRects(const QModelIndex& index,
                                                                 const QRect& rowRect) const {
    ActionRects r;
    if (!index.isValid() || m_style == Style::Compact) return r;
    const auto kind = static_cast<SongListModel::EntryKind>(
        index.data(SongListModel::EntryKindRole).toInt());
    if (kind != SongListModel::EntryKind::Song) return r;

    if (const auto* model = qobject_cast<const SongListModel*>(index.model())) {
        if (model->selectionMode()) return r;
    }

    const int rightEdge = rowRect.x() + rowRect.width();
    const int cy = rowRect.y() + rowRect.height() / 2;

    if (m_style == Style::List) {
        constexpr int btnSz = 30;
        constexpr int gap = 2;
        constexpr int rightPad = 10;
        const int y = cy - btnSz / 2;
        r.more = QRect(rightEdge - rightPad - btnSz, y, btnSz, btnSz);
        r.playNext = QRect(r.more.x() - gap - btnSz, y, btnSz, btnSz);
    } else if (m_style == Style::Queue) {
        constexpr int btnSz = 28;
        constexpr int gap = 2;
        constexpr int rightPad = 6;
        const int y = cy - btnSz / 2;
        r.remove = QRect(rightEdge - rightPad - btnSz, y, btnSz, btnSz);
        if (index.data(SongListModel::IsUpcomingRole).toBool()) {
            r.moveDown = QRect(r.remove.x() - gap - btnSz, y, btnSz, btnSz);
            r.moveUp = QRect(r.moveDown.x() - gap - btnSz, y, btnSz, btnSz);
        }
    }
    return r;
}

SongRowDelegate::HoverAction SongRowDelegate::hitTestAction(const QModelIndex& index,
                                                            const QRect& visualRect,
                                                            const QPoint& pos) const {
    const ActionRects r = computeActionRects(index, visualRect);
    if (!r.more.isNull() && r.more.contains(pos)) return HoverAction::More;
    if (!r.playNext.isNull() && r.playNext.contains(pos)) return HoverAction::PlayNext;
    if (!r.remove.isNull() && r.remove.contains(pos)) return HoverAction::Remove;
    if (!r.moveDown.isNull() && r.moveDown.contains(pos)) {
        return index.data(SongListModel::CanMoveDownRole).toBool()
            ? HoverAction::MoveDown
            : HoverAction::None;
    }
    if (!r.moveUp.isNull() && r.moveUp.contains(pos)) {
        return index.data(SongListModel::CanMoveUpRole).toBool()
            ? HoverAction::MoveUp
            : HoverAction::None;
    }
    return HoverAction::None;
}

QRect SongRowDelegate::actionButtonRect(const QModelIndex& index,
                                        const QRect& visualRect,
                                        HoverAction action) const {
    const ActionRects r = computeActionRects(index, visualRect);
    switch (action) {
        case HoverAction::PlayNext: return r.playNext;
        case HoverAction::More:     return r.more;
        case HoverAction::MoveUp:   return r.moveUp;
        case HoverAction::MoveDown: return r.moveDown;
        case HoverAction::Remove:   return r.remove;
        case HoverAction::None:     return {};
    }
    return {};
}

QString SongRowDelegate::tooltipForAction(HoverAction action) const {
    switch (action) {
        case HoverAction::PlayNext: return QStringLiteral("下一首播放");
        case HoverAction::More:     return QStringLiteral("更多操作");
        case HoverAction::MoveUp:   return QStringLiteral("上移");
        case HoverAction::MoveDown: return QStringLiteral("下移");
        case HoverAction::Remove:   return QStringLiteral("移出队列");
        case HoverAction::None:     return {};
    }
    return {};
}

QSize SongRowDelegate::sizeHint(const QStyleOptionViewItem& option,
                                const QModelIndex& index) const {
    const auto kind = static_cast<SongListModel::EntryKind>(
        index.data(SongListModel::EntryKindRole).toInt());
    if (kind == SongListModel::EntryKind::SectionHeader) {
        return {option.rect.width(), 36};
    }
    const int h = (m_style == Style::Compact) ? 58 : (m_style == Style::Queue ? 60 : 64);
    return {option.rect.width(), h};
}

QPixmap SongRowDelegate::vinylPlaceholder(int edgePx, const QString& title, bool isDark) const {
    const int safeEdge = std::max(1, edgePx);
    const QColor labelCol = ThemeManager::vinylLabelColor(title);
    const QColor bgCol = m_theme
        ? m_theme->palette().surfaceVariant
        : (isDark ? QColor(0x22, 0x2F, 0x33) : QColor(0xEC, 0xEF, 0xE5));

    const uint64_t key = (static_cast<uint64_t>(safeEdge) << 40) ^
                         (static_cast<uint64_t>(isDark ? 1 : 0) << 39) ^
                         (static_cast<uint64_t>(labelCol.rgba()) << 4) ^
                         static_cast<uint64_t>(bgCol.rgba());

    static QHash<uint64_t, QPixmap> s_cache;
    if (const auto it = s_cache.constFind(key); it != s_cache.constEnd()) {
        return it.value();
    }
    if (s_cache.size() >= 64) {
        s_cache.clear();
    }

    constexpr double kDpr = 2.0;
    QPixmap pm(static_cast<int>(std::ceil(safeEdge * kDpr)),
               static_cast<int>(std::ceil(safeEdge * kDpr)));
    pm.setDevicePixelRatio(kDpr);
    pm.fill(bgCol);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QPointF c(safeEdge * 0.5, safeEdge * 0.5);
    const double discR = safeEdge * 0.42;
    QConicalGradient vGrad(c, 35.0);
    vGrad.setColorAt(0.0, QColor(0x19, 0x26, 0x22));
    vGrad.setColorAt(0.25, QColor(0x47, 0x56, 0x50));
    vGrad.setColorAt(0.5, QColor(0x19, 0x26, 0x22));
    vGrad.setColorAt(0.75, QColor(0x47, 0x56, 0x50));
    vGrad.setColorAt(1.0, QColor(0x19, 0x26, 0x22));
    p.setBrush(vGrad);
    p.setPen(Qt::NoPen);
    p.drawEllipse(c, discR, discR);

    p.setBrush(Qt::NoBrush);
    for (int i = 1; i <= 8; ++i) {
        const double gr = discR * (0.42 + i * 0.068);
        p.setPen(QPen(ThemeManager::withAlpha(Qt::white, (i % 3 == 0) ? 0.19 : 0.095), 0.75));
        p.drawEllipse(c, gr, gr);
    }

    p.setBrush(labelCol);
    p.setPen(Qt::NoPen);
    p.drawEllipse(c, discR * 0.36, discR * 0.36);

    p.setBrush(QColor(0x15, 0x1E, 0x1B));
    p.drawEllipse(c, std::max(2.0, discR * 0.09), std::max(2.0, discR * 0.09));
    p.end();

    s_cache.insert(key, pm);
    return pm;
}

void SongRowDelegate::paint(QPainter* painter,
                            const QStyleOptionViewItem& option,
                            const QModelIndex& index) const {
    if (!m_theme || !index.isValid()) return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    const auto& pal = m_theme->palette();
    const QRect rowRect = option.rect;
    const auto kind = static_cast<SongListModel::EntryKind>(
        index.data(SongListModel::EntryKindRole).toInt());

    // -----------------------------------------------------------------------
    // Section Header (36px)
    // -----------------------------------------------------------------------
    if (kind == SongListModel::EntryKind::SectionHeader) {
        double x = rowRect.x() + 10.0;
        const double contentTop = rowRect.y() + 10.0;
        const double contentH = std::max(1.0, rowRect.height() - 14.0);

        if (index.data(SongListModel::HeaderPlayingBarsRole).toBool()) {
            const double s = 15.0;
            const double by0 = contentTop + (contentH - s) * 0.5;
            const double bw = std::max(2.0, s * 0.16);
            painter->setBrush(pal.accentInk);
            painter->setPen(Qt::NoPen);
            static constexpr std::array<double, 3> kFrac = {0.58, 0.92, 0.42};
            for (size_t i = 0; i < 3; ++i) {
                const double bx = x + s * (0.18 + static_cast<double>(i) * 0.25);
                const double bh = s * kFrac[i] * 0.72;
                painter->drawRoundedRect(QRectF(bx, by0 + s * 0.86 - bh, bw, bh), bw * 0.5, bw * 0.5);
            }
            x += s + 6.0;
        }

        const QString title = index.data(SongListModel::HeaderTitleRole).toString();
        const bool emphasized = index.data(SongListModel::HeaderEmphasizedRole).toBool();
        QFont titleFont = option.font;
        titleFont.setPixelSize(12);
        titleFont.setWeight(emphasized ? QFont::Bold : QFont::DemiBold);
        painter->setFont(titleFont);
        painter->setPen(emphasized ? pal.accentInk : pal.onSurfaceVariant);

        const QFontMetricsF titleFm(titleFont);
        const double titleW = std::ceil(titleFm.horizontalAdvance(title)) + 2.0;
        painter->drawText(QRectF(x, contentTop, titleW, contentH),
                          Qt::AlignLeft | Qt::AlignVCenter, title);
        x += titleW + 4.0;

        const int count = index.data(SongListModel::HeaderCountRole).toInt();
        if (count > 0) {
            QFont cntFont = option.font;
            cntFont.setPixelSize(11);
            cntFont.setWeight(QFont::Normal);
            painter->setFont(cntFont);
            painter->setPen(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.75));
            const QString cntText = QString::number(count);
            const QFontMetricsF cntFm(cntFont);
            painter->drawText(QRectF(x, contentTop, std::ceil(cntFm.horizontalAdvance(cntText)) + 4.0, contentH),
                              Qt::AlignLeft | Qt::AlignVCenter, cntText);
        }

        painter->restore();
        return;
    }

    // -----------------------------------------------------------------------
    // Song Row
    // -----------------------------------------------------------------------
    const auto* model = qobject_cast<const SongListModel*>(index.model());
    const bool selectionMode = model && model->selectionMode();
    const bool isActive = index.data(SongListModel::IsActiveRole).toBool();
    const bool isSelected = selectionMode && index.data(SongListModel::IsSelectedRole).toBool();
    const bool isHovered = (index.row() == m_hoveredRow);
    const bool isRowPressed = (index.row() == m_pressedRow && m_pressedAction == HoverAction::None);

    // 1. Background highlight pill
    const double bgRad = (m_style == Style::Queue) ? AppShapes::Large : AppShapes::Small;
    const QRectF bgRect = QRectF(rowRect).adjusted(0.5, 1.0, -0.5, -1.0);
    if (isActive || isSelected) {
        painter->setBrush(ThemeManager::withAlpha(pal.primary, isRowPressed ? 0.18 : 0.13));
        painter->setPen(Qt::NoPen);
        painter->drawRoundedRect(bgRect, bgRad, bgRad);
    } else if (isHovered || isRowPressed) {
        painter->setBrush(ThemeManager::withAlpha(pal.onBackground, isRowPressed ? 0.09 : 0.055));
        painter->setPen(Qt::NoPen);
        painter->drawRoundedRect(bgRect, bgRad, bgRad);
    }

    const double leftPad = (m_style == Style::Compact) ? 8.0 : (m_style == Style::Queue ? 10.0 : 12.0);
    const double rightPad = (m_style == Style::Compact) ? 8.0 : (m_style == Style::Queue ? 6.0 : 10.0);
    double leftX = rowRect.x() + leftPad;
    double rightX = rowRect.x() + rowRect.width() - rightPad;
    const double midY = rowRect.y() + rowRect.height() * 0.5;

    // 2. Optional selection circle
    if (selectionMode) {
        constexpr double chkD = 20.0;
        const QRectF chkRect(leftX, midY - chkD * 0.5, chkD, chkD);
        if (isSelected) {
            painter->setBrush(pal.primary);
            painter->setPen(Qt::NoPen);
            painter->drawEllipse(chkRect);
            ArrisIcons::draw(*painter, ArrisIcon::Check,
                             chkRect.adjusted(4.0, 4.0, -4.0, -4.0), pal.onPrimary, 2.2);
        } else {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.55), 1.5));
            painter->drawEllipse(chkRect.adjusted(0.75, 0.75, -0.75, -0.75));
        }
        leftX += chkD + 12.0;
    }

    // 3. Dynamic-width index badge
    const int badgeNum = index.data(SongListModel::IndexBadgeRole).toInt();
    if (badgeNum > 0) {
        QFont idxFont = option.font;
        idxFont.setPixelSize(12);
        idxFont.setWeight(isActive ? QFont::DemiBold : QFont::Normal);
        const QFontMetricsF idxFm(idxFont);
        const int maxIdx = model ? std::max(99, static_cast<int>(model->allSongs().size()))
                                 : std::max(99, badgeNum);
        const int digits = (maxIdx >= 10000) ? 5 : (maxIdx >= 1000 ? 4 : (maxIdx >= 100 ? 3 : 2));
        const QString sample(digits, QLatin1Char('9'));
        const double badgeW = std::max(24.0, std::ceil(idxFm.horizontalAdvance(sample)) + 4.0);
        painter->setFont(idxFont);
        painter->setPen(isActive ? pal.accentInk : pal.onSurfaceVariant);
        painter->drawText(QRectF(leftX, rowRect.y(), badgeW, rowRect.height()),
                          Qt::AlignCenter, QString::number(badgeNum));
        leftX += badgeW + 10.0;
    }

    // 4. Rounded cover (memory-cache only; zero I/O in paint)
    const int coverEdge = (m_style == Style::Compact) ? 42 : (m_style == Style::Queue ? 44 : 48);
    const QRectF coverRect(leftX, midY - coverEdge * 0.5, coverEdge, coverEdge);
    const QString titleText = index.data(SongListModel::TitleRole).toString();
    const QString coverUrl = index.data(SongListModel::CoverUrlRole).toString();

    QPixmap pm;
    if (m_artwork && !coverUrl.isEmpty()) {
        pm = m_artwork->cachedPixmap(coverUrl, kThumbRequestPx);
    }

    QPainterPath coverClip;
    coverClip.addRoundedRect(coverRect, 8.0, 8.0);
    painter->save();
    painter->setClipPath(coverClip);
    if (!pm.isNull()) {
        const QSize srcPx = pm.size();
        const double scale = std::max(coverRect.width() / std::max(1, srcPx.width()),
                                      coverRect.height() / std::max(1, srcPx.height()));
        const double drawW = srcPx.width() * scale;
        const double drawH = srcPx.height() * scale;
        const QRectF target(coverRect.center().x() - drawW * 0.5,
                            coverRect.center().y() - drawH * 0.5,
                            drawW, drawH);
        painter->drawPixmap(target, pm, QRectF(0.0, 0.0, srcPx.width(), srcPx.height()));
    } else {
        const QPixmap ph = vinylPlaceholder(coverEdge, titleText, pal.isDark);
        painter->drawPixmap(coverRect.topLeft(), ph);
    }
    painter->restore();

    const QColor coverHairline = pal.isDark
        ? ThemeManager::withAlpha(Qt::white, 0.08)
        : ThemeManager::withAlpha(Qt::black, 0.07);
    painter->setPen(QPen(coverHairline, 0.8));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(coverClip);

    leftX += coverEdge + 12.0;

    // 5. Hover-only action buttons on the right
    const bool showHoverActions = isHovered && !selectionMode && m_style != Style::Compact;
    if (showHoverActions) {
        const ActionRects ar = computeActionRects(index, rowRect);
        auto drawActionBtn = [&](const QRect& r, HoverAction act, ArrisIcon icon, bool enabled) {
            if (r.isNull()) return;
            const bool btnHover = (m_hoveredRow == index.row() && m_hoveredAction == act);
            const bool btnPress = (m_pressedRow == index.row() && m_pressedAction == act);
            const QRectF rf = QRectF(r).adjusted(1.0, 1.0, -1.0, -1.0);
            if (enabled && (btnHover || btnPress)) {
                painter->setBrush(ThemeManager::withAlpha(pal.onBackground, btnPress ? 0.14 : 0.08));
                painter->setPen(Qt::NoPen);
                painter->drawEllipse(rf);
            }
            const QColor fg = enabled
                ? (btnHover ? pal.onBackground : pal.onSurface)
                : ThemeManager::withAlpha(pal.onSurface, 0.28);
            const double iconEdge = r.width() * 0.50;
            const QRectF iconRect(rf.center().x() - iconEdge * 0.5,
                                  rf.center().y() - iconEdge * 0.5,
                                  iconEdge, iconEdge);
            ArrisIcons::draw(*painter, icon, iconRect, fg, 1.75);
        };

        if (m_style == Style::List) {
            drawActionBtn(ar.playNext, HoverAction::PlayNext, ArrisIcon::Plus, true);
            drawActionBtn(ar.more, HoverAction::More, ArrisIcon::MoreHorizontal, true);
            rightX = ar.playNext.x() - 8.0;
        } else if (m_style == Style::Queue) {
            const bool isUpcoming = index.data(SongListModel::IsUpcomingRole).toBool();
            const bool canUp = index.data(SongListModel::CanMoveUpRole).toBool();
            const bool canDown = index.data(SongListModel::CanMoveDownRole).toBool();
            if (isUpcoming) {
                drawActionBtn(ar.moveUp, HoverAction::MoveUp, ArrisIcon::ArrowUp, canUp);
                drawActionBtn(ar.moveDown, HoverAction::MoveDown, ArrisIcon::ArrowDown, canDown);
            }
            drawActionBtn(ar.remove, HoverAction::Remove, ArrisIcon::Close, true);
            rightX = (isUpcoming ? ar.moveUp.x() : ar.remove.x()) - 6.0;
        }
    }

    // 6. Trailing metadata (right-to-left: duration, source capsule, VIP capsule)
    if (m_style != Style::Compact) {
        const QString durText = index.data(SongListModel::DurationTextRole).toString();
        if (!durText.isEmpty()) {
            QFont durFont = option.font;
            durFont.setPixelSize(12);
            durFont.setWeight(QFont::Normal);
            const QFontMetricsF durFm(durFont);
            const double durW = std::max(42.0, std::ceil(durFm.horizontalAdvance(durText)) + 2.0);
            if (rightX - durW > leftX + 48.0) {
                painter->setFont(durFont);
                painter->setPen(pal.onSurfaceVariant);
                painter->drawText(QRectF(rightX - durW, rowRect.y(), durW, rowRect.height()),
                                  Qt::AlignRight | Qt::AlignVCenter, durText);
                rightX -= (durW + 10.0);
            }
        }
    }

    if (m_style == Style::List) {
        const QString srcLabel = index.data(SongListModel::SourceBadgeRole).toString();
        if (!srcLabel.isEmpty()) {
            QFont srcFont = option.font;
            srcFont.setPixelSize(10);
            srcFont.setWeight(QFont::Medium);
            const QFontMetricsF srcFm(srcFont);
            const double pillW = std::ceil(srcFm.horizontalAdvance(srcLabel)) + 16.0;
            constexpr double pillH = 20.0;
            if (rightX - pillW > leftX + 64.0) {
                const QRectF pillRect(rightX - pillW, midY - pillH * 0.5, pillW, pillH);
                painter->setBrush(pal.surfaceVariant);
                painter->setPen(Qt::NoPen);
                painter->drawRoundedRect(pillRect, pillH * 0.5, pillH * 0.5);
                painter->setFont(srcFont);
                painter->setPen(pal.onSurfaceVariant);
                painter->drawText(pillRect, Qt::AlignCenter, srcLabel);
                rightX -= (pillW + 8.0);
            }
        }
    }

    if (m_style != Style::Compact && index.data(SongListModel::IsVipRole).toBool()) {
        QFont vipFont = option.font;
        vipFont.setPixelSize(10);
        vipFont.setWeight(QFont::Bold);
        const QFontMetricsF vipFm(vipFont);
        const QString vipText = QStringLiteral("VIP");
        const double pillW = std::ceil(vipFm.horizontalAdvance(vipText)) + 14.0;
        constexpr double pillH = 20.0;
        if (rightX - pillW > leftX + 64.0) {
            const QRectF pillRect(rightX - pillW, midY - pillH * 0.5, pillW, pillH);
            const QColor vipBg = pal.isDark ? QColor(245, 158, 11, 51) : QColor(217, 119, 6, 36);
            const QColor vipFg = pal.isDark ? QColor(0xFB, 0xBF, 0x24) : QColor(0xB4, 0x53, 0x09);
            painter->setBrush(vipBg);
            painter->setPen(Qt::NoPen);
            painter->drawRoundedRect(pillRect, pillH * 0.5, pillH * 0.5);
            painter->setFont(vipFont);
            painter->setPen(vipFg);
            painter->drawText(pillRect, Qt::AlignCenter, vipText);
            rightX -= (pillW + 8.0);
        }
    }

    // 7. Title & Subtitle (elided strictly within available width)
    const double textAvailW = std::max(0.0, rightX - leftX - 4.0);
    if (textAvailW > 4.0) {
        QFont titleFont = option.font;
        titleFont.setPixelSize(m_style == Style::Compact ? 13 : 14);
        titleFont.setWeight(isActive ? QFont::DemiBold : QFont::Normal);

        QFont subFont = option.font;
        subFont.setPixelSize(12);
        subFont.setWeight(QFont::Normal);

        const QFontMetrics titleFm(titleFont);
        const QFontMetrics subFm(subFont);
        const int availInt = static_cast<int>(textAvailW);
        const QString elidedTitle = titleFm.elidedText(titleText, Qt::ElideRight, availInt);
        const QString subText = index.data(SongListModel::SubtitleRole).toString();
        const QString elidedSub = subFm.elidedText(subText, Qt::ElideRight, availInt);

        const int titleH = titleFm.height();
        const int subH = subFm.height();
        constexpr int textGap = 2;
        const double totalH = static_cast<double>(titleH + textGap + subH);
        const double topY = midY - totalH * 0.5;

        painter->setFont(titleFont);
        painter->setPen(isActive ? pal.accentInk : pal.onSurface);
        painter->drawText(QRectF(leftX, topY, textAvailW, titleH),
                          Qt::AlignLeft | Qt::AlignVCenter, elidedTitle);

        painter->setFont(subFont);
        painter->setPen(pal.onSurfaceVariant);
        painter->drawText(QRectF(leftX, topY + titleH + textGap, textAvailW, subH),
                          Qt::AlignLeft | Qt::AlignVCenter, elidedSub);
    }

    painter->restore();
}

// ===========================================================================
// SongListView
// ===========================================================================
SongListView::SongListView(ThemeManager* theme, SongRowDelegate::Style style, QWidget* parent)
    : QListView(parent), m_theme(theme), m_style(style) {
    m_model = new SongListModel(this);
    m_delegate = new SongRowDelegate(m_theme, m_style, this);

    setModel(m_model);
    setItemDelegate(m_delegate);
    setUniformItemSizes(m_style != SongRowDelegate::Style::Queue);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QListView::setSelectionMode(QAbstractItemView::NoSelection);
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::NoFocus);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setMouseTracking(true);
    setAutoFillBackground(false);
    if (viewport()) {
        viewport()->setMouseTracking(true);
        viewport()->setAutoFillBackground(false);
    }
    if (auto* sb = verticalScrollBar()) {
        sb->setSingleStep(24);
        connect(sb, &QScrollBar::valueChanged, this, [this](int) { scheduleVisibleArtworkLoad(); });
        connect(sb, &QScrollBar::rangeChanged, this, [this](int, int) { scheduleVisibleArtworkLoad(); });
    }

    m_artTimer.setSingleShot(true);
    m_artTimer.setInterval(16);
    connect(&m_artTimer, &QTimer::timeout, this, &SongListView::loadVisibleArtwork);

    connect(m_model, &QAbstractItemModel::modelReset, this, [this]() {
        m_hoveredRow = -1;
        m_hoveredAction = SongRowDelegate::HoverAction::None;
        m_pressedRow = -1;
        m_pressedAction = SongRowDelegate::HoverAction::None;
        m_delegate->setHovered(-1, SongRowDelegate::HoverAction::None);
        m_delegate->setPressed(-1, SongRowDelegate::HoverAction::None);
        scheduleVisibleArtworkLoad();
    });

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &SongListView::applyTheme);
    }
    applyTheme();
}

void SongListView::setArtworkCache(ArtworkCache* cache) {
    m_artwork = cache;
    m_delegate->setArtworkCache(cache);
    ++m_artGen;
    m_requestedUrls.clear();
    scheduleVisibleArtworkLoad();
}

void SongListView::setSongs(const std::vector<SongItem>& songs, bool showIndexBadges) {
    ++m_artGen;
    m_requestedUrls.clear();
    m_pendingScrollRow = -1;
    m_model->setSongs(songs, showIndexBadges);
    scheduleVisibleArtworkLoad();
}

void SongListView::setFilterText(const QString& text) {
    m_model->setFilterText(text);
    scheduleVisibleArtworkLoad();
}

void SongListView::setQueue(const std::vector<SongItem>& songs, int currentIndex) {
    ++m_artGen;
    m_requestedUrls.clear();
    m_model->setQueue(songs, currentIndex);
    scheduleVisibleArtworkLoad();
}

void SongListView::setQueueCurrentIndex(int currentIndex) {
    m_model->setQueueCurrentIndex(currentIndex);
    scheduleVisibleArtworkLoad();
}

void SongListView::setActiveSong(const std::optional<TrackKey>& key) {
    m_model->setActiveSong(key);
}

void SongListView::setSelectionMode(bool enabled) {
    m_model->setSelectionMode(enabled);
    m_hoveredAction = SongRowDelegate::HoverAction::None;
    m_pressedAction = SongRowDelegate::HoverAction::None;
    m_delegate->setHovered(m_hoveredRow, m_hoveredAction);
    m_delegate->setPressed(m_pressedRow, m_pressedAction);
    if (viewport()) viewport()->update();
}

void SongListView::scrollToRowCentered(int row) {
    if (!m_model || row < 0 || row >= m_model->rowCount()) {
        m_pendingScrollRow = -1;
        return;
    }
    if (!isVisible() || !viewport() || viewport()->height() <= 0) {
        m_pendingScrollRow = row;
        return;
    }
    m_pendingScrollRow = -1;
    scrollTo(m_model->index(row, 0), QAbstractItemView::PositionAtCenter);
    scheduleVisibleArtworkLoad();
}

void SongListView::scrollToTop() {
    m_pendingScrollRow = -1;
    if (auto* sb = verticalScrollBar()) {
        sb->setValue(0);
    }
    scheduleVisibleArtworkLoad();
}

void SongListView::applyTheme() {
    if (!m_theme) return;
    const auto& pal = m_theme->palette();
    setStyleSheet(QStringLiteral(
        "QListView { background: transparent; border: none; outline: none; }"
        "QScrollBar:vertical { background: transparent; width: 7px; margin: 2px 1px; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 3px; min-height: 28px; }"
        "QScrollBar::handle:vertical:hover { background: %2; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; height: 0px; }")
        .arg(ThemeManager::withAlpha(pal.onSurfaceVariant, 0.28).name(QColor::HexArgb),
             ThemeManager::withAlpha(pal.onSurfaceVariant, 0.48).name(QColor::HexArgb)));
    if (viewport()) viewport()->update();
}

void SongListView::mouseMoveEvent(QMouseEvent* event) {
    const QPoint pos = event->position().toPoint();
    const QModelIndex idx = indexAt(pos);

    int newRow = -1;
    SongRowDelegate::HoverAction newAction = SongRowDelegate::HoverAction::None;
    if (idx.isValid() &&
        static_cast<SongListModel::EntryKind>(idx.data(SongListModel::EntryKindRole).toInt())
            == SongListModel::EntryKind::Song) {
        newRow = idx.row();
        newAction = m_delegate->hitTestAction(idx, visualRect(idx), pos);
        if (viewport()) viewport()->setCursor(Qt::PointingHandCursor);
    } else {
        if (viewport()) viewport()->unsetCursor();
    }

    if (newRow != m_hoveredRow || newAction != m_hoveredAction) {
        const int prevRow = m_hoveredRow;
        m_hoveredRow = newRow;
        m_hoveredAction = newAction;
        m_delegate->setHovered(m_hoveredRow, m_hoveredAction);
        if (prevRow >= 0 && prevRow != m_hoveredRow) repaintRow(prevRow);
        if (m_hoveredRow >= 0) repaintRow(m_hoveredRow);

        if (m_hoveredRow >= 0 && m_hoveredAction != SongRowDelegate::HoverAction::None) {
            const QString tip = m_delegate->tooltipForAction(m_hoveredAction);
            if (!tip.isEmpty() && viewport()) {
                QToolTip::showText(event->globalPosition().toPoint(), tip, viewport(),
                                   m_delegate->actionButtonRect(idx, visualRect(idx), m_hoveredAction));
            }
        } else {
            QToolTip::hideText();
        }
    }

    QListView::mouseMoveEvent(event);
}

void SongListView::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QListView::mousePressEvent(event);
        return;
    }

    const QPoint pos = event->position().toPoint();
    const QModelIndex idx = indexAt(pos);
    const int prevPressed = m_pressedRow;

    if (idx.isValid() &&
        static_cast<SongListModel::EntryKind>(idx.data(SongListModel::EntryKindRole).toInt())
            == SongListModel::EntryKind::Song) {
        m_pressedRow = idx.row();
        m_pressedAction = m_delegate->hitTestAction(idx, visualRect(idx), pos);
    } else {
        m_pressedRow = -1;
        m_pressedAction = SongRowDelegate::HoverAction::None;
    }

    m_delegate->setPressed(m_pressedRow, m_pressedAction);
    if (prevPressed >= 0 && prevPressed != m_pressedRow) repaintRow(prevPressed);
    if (m_pressedRow >= 0) repaintRow(m_pressedRow);
}

void SongListView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QListView::mouseReleaseEvent(event);
        return;
    }

    const int pressedRow = m_pressedRow;
    const auto pressedAction = m_pressedAction;
    m_pressedRow = -1;
    m_pressedAction = SongRowDelegate::HoverAction::None;
    m_delegate->setPressed(-1, SongRowDelegate::HoverAction::None);
    if (pressedRow >= 0) repaintRow(pressedRow);

    if (pressedRow < 0) return;

    const QPoint pos = event->position().toPoint();
    const QModelIndex idx = indexAt(pos);
    if (!idx.isValid() || idx.row() != pressedRow) return;

    const auto releaseAction = m_delegate->hitTestAction(idx, visualRect(idx), pos);
    if (releaseAction != pressedAction) return;

    const SongItem* songPtr = m_model->songAtRow(pressedRow);
    const int srcIdx = m_model->sourceIndexAtRow(pressedRow);
    if (!songPtr) return;
    const SongItem songCopy = *songPtr;

    switch (pressedAction) {
        case SongRowDelegate::HoverAction::None:
            if (m_model->selectionMode()) {
                m_model->toggleSelectionAtRow(pressedRow);
                emit selectionChanged();
            } else if (m_model->isQueueMode()) {
                emit queuePlayIndexRequested(srcIdx);
            } else {
                emit songActivated(songCopy, srcIdx);
            }
            break;
        case SongRowDelegate::HoverAction::PlayNext:
            emit playNextClicked(songCopy);
            break;
        case SongRowDelegate::HoverAction::More: {
            const QRect btnRect = m_delegate->actionButtonRect(idx, visualRect(idx),
                                                               SongRowDelegate::HoverAction::More);
            const QPoint anchor = viewport()
                ? viewport()->mapToGlobal(QPoint(btnRect.left(), btnRect.bottom() + 1))
                : event->globalPosition().toPoint();
            emit moreClicked(songCopy, anchor);
            break;
        }
        case SongRowDelegate::HoverAction::MoveUp:
            if (idx.data(SongListModel::CanMoveUpRole).toBool() && srcIdx > 0) {
                emit queueMoveRequested(srcIdx, srcIdx - 1);
            }
            break;
        case SongRowDelegate::HoverAction::MoveDown:
            if (idx.data(SongListModel::CanMoveDownRole).toBool()) {
                emit queueMoveRequested(srcIdx, srcIdx + 1);
            }
            break;
        case SongRowDelegate::HoverAction::Remove:
            emit queueRemoveIndexRequested(srcIdx);
            break;
    }
}

void SongListView::leaveEvent(QEvent* event) {
    const int prevHover = m_hoveredRow;
    const int prevPress = m_pressedRow;
    m_hoveredRow = -1;
    m_hoveredAction = SongRowDelegate::HoverAction::None;
    m_pressedRow = -1;
    m_pressedAction = SongRowDelegate::HoverAction::None;
    m_delegate->setHovered(-1, SongRowDelegate::HoverAction::None);
    m_delegate->setPressed(-1, SongRowDelegate::HoverAction::None);
    if (prevHover >= 0) repaintRow(prevHover);
    if (prevPress >= 0 && prevPress != prevHover) repaintRow(prevPress);
    if (viewport()) viewport()->unsetCursor();
    QToolTip::hideText();
    QListView::leaveEvent(event);
}

void SongListView::contextMenuEvent(QContextMenuEvent* event) {
    const QModelIndex idx = indexAt(event->pos());
    if (!idx.isValid()) return;
    const SongItem* songPtr = m_model->songAtRow(idx.row());
    if (!songPtr) return;
    const SongItem songCopy = *songPtr;
    emit moreClicked(songCopy, event->globalPos());
}

void SongListView::resizeEvent(QResizeEvent* event) {
    QListView::resizeEvent(event);
    scheduleVisibleArtworkLoad();
}

void SongListView::showEvent(QShowEvent* event) {
    QListView::showEvent(event);
    if (m_pendingScrollRow >= 0 && m_model && m_pendingScrollRow < m_model->rowCount()) {
        const int targetRow = m_pendingScrollRow;
        m_pendingScrollRow = -1;
        QPointer<SongListView> self(this);
        QTimer::singleShot(0, this, [self, targetRow]() {
            if (!self || !self->isVisible() || !self->m_model) return;
            if (targetRow >= 0 && targetRow < self->m_model->rowCount()) {
                self->scrollTo(self->m_model->index(targetRow, 0), QAbstractItemView::PositionAtCenter);
                self->scheduleVisibleArtworkLoad();
            }
        });
    }
    scheduleVisibleArtworkLoad();
}

bool SongListView::viewportEvent(QEvent* event) {
    if (event) {
        if (event->type() == QEvent::Leave || event->type() == QEvent::HoverLeave) {
            const int prevHover = m_hoveredRow;
            const int prevPress = m_pressedRow;
            m_hoveredRow = -1;
            m_hoveredAction = SongRowDelegate::HoverAction::None;
            m_pressedRow = -1;
            m_pressedAction = SongRowDelegate::HoverAction::None;
            m_delegate->setHovered(-1, SongRowDelegate::HoverAction::None);
            m_delegate->setPressed(-1, SongRowDelegate::HoverAction::None);
            if (prevHover >= 0) repaintRow(prevHover);
            if (prevPress >= 0 && prevPress != prevHover) repaintRow(prevPress);
            if (viewport()) viewport()->unsetCursor();
            QToolTip::hideText();
        } else if (event->type() == QEvent::ToolTip) {
            auto* he = static_cast<QHelpEvent*>(event);
            const QModelIndex idx = indexAt(he->pos());
            if (idx.isValid() && idx.row() == m_hoveredRow) {
                const auto act = m_delegate->hitTestAction(idx, visualRect(idx), he->pos());
                if (act != SongRowDelegate::HoverAction::None) {
                    const QString tip = m_delegate->tooltipForAction(act);
                    if (!tip.isEmpty() && viewport()) {
                        QToolTip::showText(he->globalPos(), tip, viewport(),
                                           m_delegate->actionButtonRect(idx, visualRect(idx), act));
                        return true;
                    }
                }
            }
            QToolTip::hideText();
            return true;
        }
    }
    return QListView::viewportEvent(event);
}

void SongListView::scheduleVisibleArtworkLoad() {
    if (!m_artwork || !m_model || m_model->rowCount() == 0) return;
    if (!m_artTimer.isActive()) {
        m_artTimer.start();
    }
}

void SongListView::loadVisibleArtwork() {
    if (!m_artwork || !m_model || !viewport()) return;
    const int total = m_model->rowCount();
    if (total <= 0) return;

    const QRect vp = viewport()->rect();
    if (vp.height() <= 0) return;

    const int probeX = std::max(1, vp.width() / 2);
    const QModelIndex topIdx = indexAt(QPoint(probeX, 1));
    const QModelIndex botIdx = indexAt(QPoint(probeX, std::max(1, vp.height() - 2)));

    const int firstVisible = topIdx.isValid() ? topIdx.row() : 0;
    const int maxRowsInViewport = std::max(1, vp.height() / 36) + 2;
    const int lastVisible = botIdx.isValid()
        ? botIdx.row()
        : std::min(total - 1, firstVisible + maxRowsInViewport);

    const int startRow = std::max(0, firstVisible - 6);
    const int endRow = std::min(total - 1, lastVisible + 6);

    for (int r = startRow; r <= endRow; ++r) {
        const SongItem* s = m_model->songAtRow(r);
        if (!s) continue;
        const QString url = s->coverUrl();
        if (url.isEmpty() || m_requestedUrls.contains(url)) continue;
        if (!m_artwork->cachedPixmap(url, SongRowDelegate::kThumbRequestPx).isNull()) continue;

        m_requestedUrls.insert(url);
        const uint64_t gen = m_artGen;
        QPointer<SongListView> self(this);
        m_artwork->loadImage(url, SongRowDelegate::kThumbRequestPx, [self, gen, url](const QPixmap& pm) {
            if (!self || self->m_artGen != gen) return;
            if (pm.isNull()) return;
            self->m_requestedUrls.remove(url);

            if (!self->viewport() || !self->m_model) return;
            const int curTotal = self->m_model->rowCount();
            if (curTotal <= 0) return;
            const QRect curVp = self->viewport()->rect();
            if (curVp.height() <= 0) return;

            const int cx = std::max(1, curVp.width() / 2);
            const QModelIndex tIdx = self->indexAt(QPoint(cx, 1));
            const QModelIndex bIdx = self->indexAt(QPoint(cx, std::max(1, curVp.height() - 2)));
            const int fRow = tIdx.isValid() ? tIdx.row() : 0;
            const int maxVis = std::max(1, curVp.height() / 36) + 2;
            const int lRow = bIdx.isValid() ? bIdx.row() : std::min(curTotal - 1, fRow + maxVis);

            for (int vr = fRow; vr <= lRow; ++vr) {
                const SongItem* vs = self->m_model->songAtRow(vr);
                if (vs && vs->coverUrl() == url) {
                    self->repaintRow(vr);
                }
            }
        });
    }
}

void SongListView::repaintRow(int row) {
    if (row < 0 || !m_model || row >= m_model->rowCount() || !viewport()) return;
    const QRect r = visualRect(m_model->index(row, 0));
    if (r.isValid() && viewport()->rect().intersects(r)) {
        viewport()->update(r);
    }
}

} // namespace arris
