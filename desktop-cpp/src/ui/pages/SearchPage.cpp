#include "ui/pages/SearchPage.hpp"

#include "core/LocalStore.hpp"
#include "providers/ArtworkCache.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisIcons.hpp"
#include "ui/widgets/ArrisWidgets.hpp"
#include "ui/widgets/SongListView.hpp"

#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace arris {

// ---------------------------------------------------------------------------
// SearchSuggestPopup — non-focus-stealing overlay dropdown below search field
// ---------------------------------------------------------------------------
class SearchSuggestPopup final : public QWidget {
public:
    enum class RowKind : uint8_t {
        Header = 0,
        Keyword,
        Song,
        Artist,
        Album,
    };

    struct Row {
        RowKind kind = RowKind::Keyword;
        QString title;
        QString subtitle;
        QString badge;
        SongItem song;
        ArtistDetail artist;
        AlbumDetail album;
    };

    explicit SearchSuggestPopup(ThemeManager* theme, QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme) {
        setFocusPolicy(Qt::NoFocus);
        setMouseTracking(true);
        setAttribute(Qt::WA_NoMousePropagation, true);
        hide();
    }

    std::function<void(const QString&)> onKeyword;
    std::function<void(const SongItem&)> onSong;
    std::function<void(const ArtistDetail&)> onArtist;
    std::function<void(const AlbumDetail&)> onAlbum;

    bool setSuggestions(const SearchSuggestResult& suggest) {
        m_rows.clear();
        m_highlighted = -1;
        m_pressedRow = -1;

        auto addHeader = [this](const QString& title) {
            Row h;
            h.kind = RowKind::Header;
            h.title = title;
            m_rows.push_back(std::move(h));
        };

        if (!suggest.keywords.isEmpty()) {
            addHeader(QStringLiteral("搜索建议"));
            const int n = std::min<int>(static_cast<int>(suggest.keywords.size()), 5);
            for (int i = 0; i < n; ++i) {
                const QString kw = suggest.keywords[i].trimmed();
                if (kw.isEmpty()) continue;
                Row r;
                r.kind = RowKind::Keyword;
                r.title = kw;
                m_rows.push_back(std::move(r));
            }
        }

        if (!suggest.songs.empty()) {
            addHeader(QStringLiteral("单曲"));
            const size_t n = std::min<size_t>(suggest.songs.size(), 4);
            for (size_t i = 0; i < n; ++i) {
                const auto& s = suggest.songs[i];
                Row r;
                r.kind = RowKind::Song;
                r.title = s.nameQ();
                r.subtitle = s.artistDisplay();
                r.badge = sourceShortLabel(s.resolvedSource());
                r.song = s;
                m_rows.push_back(std::move(r));
            }
        }

        if (!suggest.artists.empty()) {
            addHeader(QStringLiteral("歌手"));
            const size_t n = std::min<size_t>(suggest.artists.size(), 3);
            for (size_t i = 0; i < n; ++i) {
                const auto& ar = suggest.artists[i];
                Row r;
                r.kind = RowKind::Artist;
                r.title = QString::fromStdString(ar.name);
                r.subtitle = QStringLiteral("歌手");
                r.badge = sourceShortLabel(ar.source);
                r.artist = ar;
                m_rows.push_back(std::move(r));
            }
        }

        if (!suggest.albums.empty()) {
            addHeader(QStringLiteral("专辑"));
            const size_t n = std::min<size_t>(suggest.albums.size(), 3);
            for (size_t i = 0; i < n; ++i) {
                const auto& al = suggest.albums[i];
                Row r;
                r.kind = RowKind::Album;
                r.title = QString::fromStdString(al.name);
                r.subtitle = al.artist ? al.artist->nameQ() : QStringLiteral("专辑");
                r.badge = sourceShortLabel(al.source);
                r.album = al;
                m_rows.push_back(std::move(r));
            }
        }

        bool hasSelectable = false;
        for (const auto& r : m_rows) {
            if (r.kind != RowKind::Header) {
                hasSelectable = true;
                break;
            }
        }
        update();
        return hasSelectable;
    }

    int idealHeight() const {
        int h = kPaddingY * 2;
        for (const auto& r : m_rows) {
            h += rowHeight(r.kind);
        }
        return h;
    }

    void moveSelection(int delta) {
        if (m_rows.empty()) return;
        const int n = static_cast<int>(m_rows.size());
        int idx = m_highlighted;
        for (int step = 0; step < n; ++step) {
            if (idx < 0) {
                idx = (delta > 0) ? 0 : (n - 1);
            } else {
                idx = (idx + delta + n) % n;
            }
            if (m_rows[static_cast<size_t>(idx)].kind != RowKind::Header) {
                m_highlighted = idx;
                update();
                return;
            }
        }
    }

    void clearHighlight() {
        m_highlighted = -1;
        m_pressedRow = -1;
        update();
    }

    bool activateHighlighted() {
        if (m_highlighted < 0 || m_highlighted >= static_cast<int>(m_rows.size())) {
            return false;
        }
        return activateRow(m_highlighted);
    }

protected:
    void mouseMoveEvent(QMouseEvent* event) override {
        const int row = rowAtY(static_cast<int>(event->position().y()));
        if (row >= 0 && m_rows[static_cast<size_t>(row)].kind != RowKind::Header) {
            if (m_highlighted != row) {
                m_highlighted = row;
                update();
            }
            setCursor(Qt::PointingHandCursor);
        } else {
            setCursor(Qt::ArrowCursor);
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            const int row = rowAtY(static_cast<int>(event->position().y()));
            if (row >= 0 && m_rows[static_cast<size_t>(row)].kind != RowKind::Header) {
                m_pressedRow = row;
                m_highlighted = row;
                update();
            }
            event->accept();
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            const int row = rowAtY(static_cast<int>(event->position().y()));
            const int pressed = m_pressedRow;
            m_pressedRow = -1;
            if (row >= 0 && row == pressed && m_rows[static_cast<size_t>(row)].kind != RowKind::Header) {
                activateRow(row);
            }
            event->accept();
        }
    }

    void paintEvent(QPaintEvent*) override {
        if (!m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_theme->palette();

        const QRectF card = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setBrush(pal.surfaceContainerHigh);
        p.setPen(QPen(ThemeManager::withAlpha(pal.outlineVariant, 0.85), 1.0));
        p.drawRoundedRect(card, AppShapes::Large, AppShapes::Large);

        int y = kPaddingY;
        const int innerW = width() - kPaddingX * 2;
        bool seenHeader = false;

        for (int i = 0; i < static_cast<int>(m_rows.size()); ++i) {
            const auto& r = m_rows[static_cast<size_t>(i)];
            const int h = rowHeight(r.kind);
            if (y + h > height() - kPaddingY + 2) break;

            if (r.kind == RowKind::Header) {
                if (seenHeader) {
                    p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.08), 0.7));
                    p.drawLine(QPointF(kPaddingX + 6, y + 1.0), QPointF(width() - kPaddingX - 6, y + 1.0));
                }
                seenHeader = true;

                QFont f = font();
                f.setPixelSize(11);
                f.setWeight(QFont::DemiBold);
                p.setFont(f);
                p.setPen(pal.onSurfaceVariant);
                p.drawText(QRect(kPaddingX + 10, y + 4, innerW - 20, h - 4),
                           Qt::AlignLeft | Qt::AlignVCenter,
                           r.title);
                y += h;
                continue;
            }

            const QRect rowRect(kPaddingX, y, innerW, h);
            if (i == m_highlighted) {
                p.setBrush(ThemeManager::withAlpha(pal.primary, i == m_pressedRow ? 0.22 : 0.14));
                p.setPen(Qt::NoPen);
                p.drawRoundedRect(rowRect, AppShapes::Small, AppShapes::Small);
            }

            // Leading vector icon
            ArrisIcon ic = ArrisIcon::Search;
            switch (r.kind) {
                case RowKind::Keyword: ic = ArrisIcon::Search; break;
                case RowKind::Song:    ic = ArrisIcon::Headphones; break;
                case RowKind::Artist:  ic = ArrisIcon::Mic; break;
                case RowKind::Album:   ic = ArrisIcon::Disc; break;
                case RowKind::Header:  break;
            }
            const QColor iconColor = (i == m_highlighted) ? pal.accentInk : pal.onSurfaceVariant;
            const QRectF iconRect(rowRect.left() + 10, rowRect.center().y() - 7.5, 15.0, 15.0);
            ArrisIcons::draw(p, ic, iconRect, iconColor, 1.75);

            // Trailing source badge (optional)
            int rightLimit = rowRect.right() - 10;
            if (!r.badge.isEmpty()) {
                QFont bf = font();
                bf.setPixelSize(11);
                bf.setWeight(QFont::Medium);
                const QFontMetrics bfm(bf);
                const int bw = bfm.horizontalAdvance(r.badge) + 12;
                const QRect badgeRect(rightLimit - bw, rowRect.center().y() - 10, bw, 20);
                p.setBrush(ThemeManager::withAlpha(pal.onBackground, 0.06));
                p.setPen(Qt::NoPen);
                p.drawRoundedRect(badgeRect, 6, 6);
                p.setFont(bf);
                p.setPen(pal.onSurfaceVariant);
                p.drawText(badgeRect, Qt::AlignCenter, r.badge);
                rightLimit = badgeRect.left() - 8;
            }

            // Title + optional muted subtitle
            const int textLeft = rowRect.left() + 34;
            const int availW = std::max(40, rightLimit - textLeft);

            QFont tf = font();
            tf.setPixelSize(13);
            tf.setWeight(i == m_highlighted ? QFont::DemiBold : QFont::Normal);
            const QFontMetrics tfm(tf);

            if (r.subtitle.isEmpty()) {
                p.setFont(tf);
                p.setPen(i == m_highlighted ? pal.accentInk : pal.onSurface);
                const QString elided = tfm.elidedText(r.title, Qt::ElideRight, availW);
                p.drawText(QRect(textLeft, rowRect.top(), availW, rowRect.height()),
                           Qt::AlignLeft | Qt::AlignVCenter,
                           elided);
            } else {
                const int titleMaxW = std::min(availW, std::max(100, (availW * 62) / 100));
                const QString elidedTitle = tfm.elidedText(r.title, Qt::ElideRight, titleMaxW);
                const int drawnTitleW = tfm.horizontalAdvance(elidedTitle);
                p.setFont(tf);
                p.setPen(i == m_highlighted ? pal.accentInk : pal.onSurface);
                p.drawText(QRect(textLeft, rowRect.top(), drawnTitleW + 2, rowRect.height()),
                           Qt::AlignLeft | Qt::AlignVCenter,
                           elidedTitle);

                const int subLeft = textLeft + drawnTitleW + 8;
                const int subAvail = rightLimit - subLeft;
                if (subAvail > 24) {
                    QFont sf = font();
                    sf.setPixelSize(12);
                    sf.setWeight(QFont::Normal);
                    const QFontMetrics sfm(sf);
                    const QString subText = QStringLiteral("— ") + r.subtitle;
                    p.setFont(sf);
                    p.setPen(pal.onSurfaceVariant);
                    p.drawText(QRect(subLeft, rowRect.top(), subAvail, rowRect.height()),
                               Qt::AlignLeft | Qt::AlignVCenter,
                               sfm.elidedText(subText, Qt::ElideRight, subAvail));
                }
            }

            y += h;
        }
    }

private:
    static constexpr int kPaddingX = 6;
    static constexpr int kPaddingY = 6;

    static int rowHeight(RowKind kind) noexcept {
        return (kind == RowKind::Header) ? 26 : 38;
    }

    int rowAtY(int posY) const {
        int y = kPaddingY;
        for (int i = 0; i < static_cast<int>(m_rows.size()); ++i) {
            const int h = rowHeight(m_rows[static_cast<size_t>(i)].kind);
            if (posY >= y && posY < y + h) return i;
            y += h;
        }
        return -1;
    }

    bool activateRow(int idx) {
        if (idx < 0 || idx >= static_cast<int>(m_rows.size())) return false;
        const Row r = m_rows[static_cast<size_t>(idx)];
        switch (r.kind) {
            case RowKind::Header:
                return false;
            case RowKind::Keyword:
                if (onKeyword) onKeyword(r.title);
                return true;
            case RowKind::Song:
                if (onSong) onSong(r.song);
                return true;
            case RowKind::Artist:
                if (onArtist) onArtist(r.artist);
                return true;
            case RowKind::Album:
                if (onAlbum) onAlbum(r.album);
                return true;
        }
        return false;
    }

    ThemeManager* m_theme = nullptr;
    std::vector<Row> m_rows;
    int m_highlighted = -1;
    int m_pressedRow = -1;
};

namespace {

constexpr int kMaxSearchWidth = 860;

QString transparentScrollStyle(ThemeManager* theme) {
    const auto& pal = theme->palette();
    const QString handle = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.30).name(QColor::HexArgb);
    return QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollArea > QWidget > QWidget { background: transparent; }"
        "QScrollBar:vertical { width: 8px; background: transparent; margin: 2px; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 28px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
        .arg(handle);
}

QString sectionTitleForHistory(SearchHistorySection section) {
    switch (section) {
        case SearchHistorySection::Songs:   return QStringLiteral("单曲与搜索记录");
        case SearchHistorySection::Albums:  return QStringLiteral("专辑记录");
        case SearchHistorySection::Artists: return QStringLiteral("歌手记录");
    }
    return QStringLiteral("搜索记录");
}

// Centered wrapping flow layout for quick-search suggestion chips
class CenteredFlowLayout final : public QLayout {
public:
    explicit CenteredFlowLayout(QWidget* parent = nullptr, int hSpacing = 8, int vSpacing = 8)
        : QLayout(parent), m_hSpace(hSpacing), m_vSpace(vSpacing) {}

    ~CenteredFlowLayout() override {
        QLayoutItem* item = nullptr;
        while ((item = takeAt(0)) != nullptr) {
            delete item;
        }
    }

    void addItem(QLayoutItem* item) override { m_items.push_back(item); }
    int count() const override { return static_cast<int>(m_items.size()); }
    QLayoutItem* itemAt(int index) const override {
        return (index >= 0 && index < count()) ? m_items[static_cast<size_t>(index)] : nullptr;
    }
    QLayoutItem* takeAt(int index) override {
        if (index < 0 || index >= count()) return nullptr;
        QLayoutItem* item = m_items[static_cast<size_t>(index)];
        m_items.erase(m_items.begin() + index);
        return item;
    }

    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return doLayout(QRect(0, 0, width, 0), true); }

    void setGeometry(const QRect& rect) override {
        QLayout::setGeometry(rect);
        doLayout(rect, false);
    }

    QSize sizeHint() const override { return minimumSize(); }

    QSize minimumSize() const override {
        QSize sz;
        for (const QLayoutItem* item : m_items) {
            sz = sz.expandedTo(item->minimumSize());
        }
        const QMargins m = contentsMargins();
        sz += QSize(m.left() + m.right(), m.top() + m.bottom());
        return sz;
    }

private:
    int doLayout(const QRect& rect, bool testOnly) const {
        const QMargins m = contentsMargins();
        const QRect effective = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
        const int maxW = std::max(1, effective.width());

        struct Line {
            std::vector<QLayoutItem*> items;
            int width = 0;
            int height = 0;
        };
        std::vector<Line> lines;
        Line cur;

        for (QLayoutItem* item : m_items) {
            const QSize hint = item->sizeHint();
            const int nextW = cur.items.empty() ? hint.width() : (cur.width + m_hSpace + hint.width());
            if (!cur.items.empty() && nextW > maxW) {
                lines.push_back(std::move(cur));
                cur = Line{};
            }
            if (!cur.items.empty()) cur.width += m_hSpace;
            cur.items.push_back(item);
            cur.width += hint.width();
            cur.height = std::max(cur.height, hint.height());
        }
        if (!cur.items.empty()) {
            lines.push_back(std::move(cur));
        }

        int y = effective.y();
        for (size_t li = 0; li < lines.size(); ++li) {
            const auto& line = lines[li];
            int x = effective.x() + std::max(0, (maxW - line.width) / 2);
            for (QLayoutItem* item : line.items) {
                const QSize hint = item->sizeHint();
                if (!testOnly) {
                    const int itemY = y + (line.height - hint.height()) / 2;
                    item->setGeometry(QRect(QPoint(x, itemY), hint));
                }
                x += hint.width() + m_hSpace;
            }
            y += line.height;
            if (li + 1 < lines.size()) y += m_vSpace;
        }
        return (y - rect.y()) + m.bottom();
    }

    std::vector<QLayoutItem*> m_items;
    int m_hSpace = 8;
    int m_vSpace = 8;
};

// Borderless hoverable history row (avoids nested ArrisSurface double borders)
class HistoryRowWidget final : public QWidget {
public:
    HistoryRowWidget(ThemeManager* theme,
                     std::function<void()> onClick,
                     QWidget* parent = nullptr)
        : QWidget(parent)
        , m_theme(theme)
        , m_onClick(std::move(onClick)) {
        setFixedHeight(52);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint()) && m_onClick) {
            m_onClick();
        }
    }
    void paintEvent(QPaintEvent*) override {
        if (!m_hovered || !m_theme) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(ThemeManager::withAlpha(m_theme->palette().onBackground, 0.05));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                          AppShapes::Small, AppShapes::Small);
    }

private:
    ThemeManager* m_theme = nullptr;
    std::function<void()> m_onClick;
    bool m_hovered = false;
};

} // namespace

SearchPage::SearchPage(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    m_suggestTimer.setSingleShot(true);
    m_suggestTimer.setInterval(200);
    connect(&m_suggestTimer, &QTimer::timeout, this, [this]() {
        if (!m_searchField || !m_searchField->lineEdit()) return;
        const QString trimmed = m_searchField->text().trimmed();
        if (!trimmed.isEmpty() && m_searchField->lineEdit()->hasFocus()) {
            emit suggestRequested(trimmed);
        }
    });

    buildUi();
    applyTheme();
    updateModeVisibility();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            applyTheme();
            if (m_suggestPopup && m_suggestPopup->isVisible()) {
                m_suggestPopup->update();
            }
            if (m_showingResults) {
                rebuildSummaryRow();
                if (m_currentType == SearchType::Albums || m_currentType == SearchType::Artists
                    || m_resultsStack->currentIndex() == 0) {
                    rebuildResults();
                }
            } else {
                rebuildHistory();
            }
        });
    }
}

void SearchPage::setArtworkCache(ArtworkCache* cache) {
    m_artwork = cache;
    if (m_songListView) {
        m_songListView->setArtworkCache(cache);
    }
    if (m_showingResults) {
        if (m_currentType == SearchType::Albums || m_currentType == SearchType::Artists) {
            rebuildResults();
        }
    } else {
        rebuildHistory();
    }
}

void SearchPage::setHistoryStore(SearchHistoryStore* store) {
    m_historyStore = store;
    refreshHistory();
}

void SearchPage::setBilibiliEnabled(bool enabled) {
    m_biliEnabled = enabled;
    if (!enabled && m_sourceFilter == SourceFilter::BilibiliOnly) {
        m_sourceFilter = SourceFilter::All;
    }
    if (m_chipBili) m_chipBili->setVisible(enabled);
    if (m_showingResults) {
        rebuildSummaryRow();
        rebuildFilterRow();
        rebuildResults();
    }
}

void SearchPage::setLoading(bool loading) {
    m_loading = loading;
    if (m_searchField) m_searchField->setLoading(loading);
    if (m_showingResults) {
        rebuildSummaryRow();
        if (loading && m_result.songs.empty() && m_result.albums.empty() && m_result.artists.empty()) {
            rebuildResults();
        }
    }
}

void SearchPage::setSearchResult(const QString& query,
                                 SearchType type,
                                 const SearchResult& result,
                                 bool stillLoading) {
    m_currentQuery = query.trimmed();
    m_currentType = type;
    m_result = result;
    m_loading = stillLoading;
    m_showingResults = !m_currentQuery.isEmpty();

    if (m_searchField->text().trimmed() != m_currentQuery) {
        setSearchTextProgrammatically(m_currentQuery);
    }
    m_searchField->setLoading(stillLoading);
    m_tabs->setCurrentIndex(tabIndexFromType(type), false);

    updateModeVisibility();
    if (m_showingResults) {
        rebuildSummaryRow();
        rebuildFilterRow();
        rebuildResults();
    } else {
        rebuildHistory();
    }
}

void SearchPage::setSearchSuggestions(const SearchSuggestResult& suggest) {
    if (!m_suggestPopup || !m_searchField || !m_searchField->lineEdit()) return;
    if (!m_searchField->lineEdit()->hasFocus()) {
        hideSuggestPopup();
        return;
    }
    const QString currentTrimmed = m_searchField->text().trimmed();
    if (currentTrimmed.isEmpty()
        || suggest.query.trimmed().compare(currentTrimmed, Qt::CaseInsensitive) != 0) {
        return;
    }
    if (!m_suggestPopup->setSuggestions(suggest)) {
        hideSuggestPopup();
        return;
    }
    repositionSuggestPopup();
    m_suggestPopup->show();
    m_suggestPopup->raise();
}

void SearchPage::setCurrentSong(const std::optional<TrackKey>& key) {
    m_currentKey = key;
    if (m_songListView) {
        m_songListView->setActiveSong(key);
    }
}

void SearchPage::refreshHistory() {
    if (!m_showingResults) rebuildHistory();
}

void SearchPage::focusSearchField() {
    if (m_searchField && m_searchField->lineEdit()) {
        m_searchField->lineEdit()->setFocus(Qt::OtherFocusReason);
        m_searchField->lineEdit()->selectAll();
    }
}

void SearchPage::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_suggestPopup && m_suggestPopup->isVisible()) {
        repositionSuggestPopup();
    }
    if (m_showingResults && (m_currentType == SearchType::Albums || m_currentType == SearchType::Artists)) {
        const int cols = computeGridColumns();
        if (cols != m_lastGridCols) {
            rebuildResults();
        }
    }
}

bool SearchPage::eventFilter(QObject* watched, QEvent* event) {
    if (m_searchField && watched == m_searchField->lineEdit()) {
        if (event->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(event);
            const bool popupVisible = m_suggestPopup && m_suggestPopup->isVisible();
            if (ke->key() == Qt::Key_Down && popupVisible) {
                m_suggestPopup->moveSelection(+1);
                return true;
            }
            if (ke->key() == Qt::Key_Up && popupVisible) {
                m_suggestPopup->moveSelection(-1);
                return true;
            }
            if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) && popupVisible) {
                if (m_suggestPopup->activateHighlighted()) {
                    hideSuggestPopup();
                    return true;
                }
                hideSuggestPopup();
                // Fall through so QLineEdit::returnPressed submits the typed query
            }
            if (ke->key() == Qt::Key_Escape && popupVisible) {
                hideSuggestPopup();
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            m_suggestTimer.stop();
            hideSuggestPopup();
        }
    }
    return QWidget::eventFilter(watched, event);
}

SearchType SearchPage::typeFromTabIndex(int index) noexcept {
    switch (index) {
        case 0: return SearchType::Songs;
        case 1: return SearchType::Lyrics;
        case 2: return SearchType::Albums;
        case 3: return SearchType::Artists;
        default: return SearchType::Songs;
    }
}

int SearchPage::tabIndexFromType(SearchType type) noexcept {
    switch (type) {
        case SearchType::Songs:   return 0;
        case SearchType::Lyrics:  return 1;
        case SearchType::Albums:  return 2;
        case SearchType::Artists: return 3;
    }
    return 0;
}

bool SearchPage::matchesFilter(MusicSource src) const noexcept {
    switch (m_sourceFilter) {
        case SourceFilter::All:          return true;
        case SourceFilter::NeteaseOnly:  return src == MusicSource::Netease;
        case SourceFilter::QqOnly:       return src == MusicSource::QqMusic;
        case SourceFilter::BilibiliOnly: return src == MusicSource::Bilibili;
    }
    return true;
}

int SearchPage::computeGridColumns() const {
    int w = 0;
    if (m_gridScroll && m_gridScroll->viewport()->width() > 64) {
        w = m_gridScroll->viewport()->width();
    } else if (m_inner && m_inner->width() > 64) {
        w = m_inner->width();
    } else {
        w = std::max(320, width() - 56);
    }
    return std::clamp((w + 14) / 172, 2, 5);
}

void SearchPage::buildUi() {
    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(28, 16, 28, 24);
    root->setSpacing(0);

    m_inner = new QWidget(this);
    m_inner->setMaximumWidth(kMaxSearchWidth);
    m_inner->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* innerLay = new QVBoxLayout(m_inner);
    innerLay->setContentsMargins(0, 0, 0, 0);
    innerLay->setSpacing(14);

    root->addStretch(1);
    root->addWidget(m_inner, 100);
    root->addStretch(1);

    // Clean masthead
    m_masthead = new ArrisMasthead(QStringLiteral("搜索"), m_theme, true, m_inner);
    innerLay->addWidget(m_masthead);

    // Search field + Recognize (听歌识曲) button
    auto* searchBarRow = new QHBoxLayout();
    searchBarRow->setContentsMargins(0, 0, 0, 0);
    searchBarRow->setSpacing(10);

    m_searchField = new ArrisSearchField(m_theme, QStringLiteral("搜索歌曲、歌词、专辑或歌手…"), m_inner);
    if (auto* edit = m_searchField->lineEdit()) {
        edit->installEventFilter(this);
    }
    connect(m_searchField, &ArrisSearchField::submitted, this, [this](const QString& q) {
        m_suggestTimer.stop();
        hideSuggestPopup();
        triggerSearch(q, m_currentType);
    });
    connect(m_searchField, &ArrisSearchField::cleared, this, [this]() {
        m_suggestTimer.stop();
        hideSuggestPopup();
        m_currentQuery.clear();
        m_showingResults = false;
        m_result = {};
        m_filteredSongs.clear();
        if (m_songListView) m_songListView->setSongs({}, false);
        updateModeVisibility();
        rebuildHistory();
    });
    connect(m_searchField, &ArrisSearchField::textChanged, this, [this](const QString& text) {
        const QString trimmed = text.trimmed();
        if (!m_programmaticText) {
            if (trimmed.isEmpty()) {
                m_suggestTimer.stop();
                hideSuggestPopup();
            } else {
                m_suggestTimer.start();
            }
        }
        if (trimmed.isEmpty() && m_showingResults) {
            m_currentQuery.clear();
            m_showingResults = false;
            m_result = {};
            m_filteredSongs.clear();
            if (m_songListView) m_songListView->setSongs({}, false);
            updateModeVisibility();
            rebuildHistory();
        }
    });
    searchBarRow->addWidget(m_searchField, 1);

    m_recognizeBtn = new ArrisIconButton(ArrisIcon::AudioWave, m_theme, 44, true, m_inner);
    m_recognizeBtn->setFocusPolicy(Qt::NoFocus);
    m_recognizeBtn->setToolTip(QStringLiteral("听歌识曲"));
    connect(m_recognizeBtn, &QPushButton::clicked, this, &SearchPage::recognizeRequested);
    searchBarRow->addWidget(m_recognizeBtn, 0, Qt::AlignVCenter);
#ifdef Q_OS_MACOS
    m_recognizeBtn->hide();
#endif

    innerLay->addLayout(searchBarRow);

    // Mode stack: Page 0 = History scroll, Page 1 = Results view
    m_modeStack = new QStackedWidget(m_inner);
    m_modeStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // Page 0: History view
    m_historyScroll = new QScrollArea(m_modeStack);
    m_historyScroll->setWidgetResizable(true);
    m_historyScroll->setFrameShape(QFrame::NoFrame);
    m_historyScroll->viewport()->setAutoFillBackground(false);

    m_historyHost = new QWidget(m_historyScroll);
    m_historyHost->setAttribute(Qt::WA_TranslucentBackground, true);
    auto* histWrapLay = new QVBoxLayout(m_historyHost);
    histWrapLay->setContentsMargins(0, 4, 0, 16);
    histWrapLay->setSpacing(0);

    auto* histContent = new QWidget(m_historyHost);
    m_historyLayout = new QVBoxLayout(histContent);
    m_historyLayout->setContentsMargins(0, 0, 0, 0);
    m_historyLayout->setSpacing(14);
    histWrapLay->addWidget(histContent);
    histWrapLay->addStretch(1);
    m_historyScroll->setWidget(m_historyHost);
    m_modeStack->addWidget(m_historyScroll);

    // Page 1: Results view
    m_resultsHost = new QWidget(m_modeStack);
    auto* resLay = new QVBoxLayout(m_resultsHost);
    resLay->setContentsMargins(0, 0, 0, 0);
    resLay->setSpacing(10);

    // Segmented tabs
    m_tabs = new ArrisSegmentedTabs(
        QStringList{QStringLiteral("单曲"), QStringLiteral("歌词"), QStringLiteral("专辑"), QStringLiteral("歌手")},
        m_theme, 0, m_resultsHost);
    connect(m_tabs, &ArrisSegmentedTabs::currentChanged, this, [this](int idx) {
        const SearchType next = typeFromTabIndex(idx);
        if (next != m_currentType) {
            m_currentType = next;
            // Clear stale results immediately so old Songs never linger while Albums load
            m_result = {};
            m_filteredSongs.clear();
            if (m_songListView) m_songListView->setSongs({}, false);
            if (!m_currentQuery.isEmpty()) {
                triggerSearch(m_currentQuery, m_currentType);
            } else {
                rebuildResults();
            }
        }
    });
    resLay->addWidget(m_tabs);

    // Filter chips (left) + quiet inline source caption (right)
    m_filterRow = new QWidget(m_resultsHost);
    m_filterLayout = new QHBoxLayout(m_filterRow);
    m_filterLayout->setContentsMargins(0, 2, 2, 2);
    m_filterLayout->setSpacing(8);

    m_chipAll = new ArrisChip(QStringLiteral("全部"), m_theme, true, m_filterRow);
    m_chipNcm = new ArrisChip(QStringLiteral("网易云"), m_theme, false, m_filterRow);
    m_chipQm = new ArrisChip(QStringLiteral("QQ 音乐"), m_theme, false, m_filterRow);
    m_chipBili = new ArrisChip(QStringLiteral("B 站"), m_theme, false, m_filterRow);
    m_chipAll->setFocusPolicy(Qt::NoFocus);
    m_chipNcm->setFocusPolicy(Qt::NoFocus);
    m_chipQm->setFocusPolicy(Qt::NoFocus);
    m_chipBili->setFocusPolicy(Qt::NoFocus);
    m_chipBili->setVisible(m_biliEnabled);

    auto bindChip = [this](ArrisChip* chip, SourceFilter filter) {
        connect(chip, &QPushButton::clicked, this, [this, filter]() {
            m_sourceFilter = filter;
            rebuildFilterRow();
            rebuildResults();
        });
    };
    bindChip(m_chipAll, SourceFilter::All);
    bindChip(m_chipNcm, SourceFilter::NeteaseOnly);
    bindChip(m_chipQm, SourceFilter::QqOnly);
    bindChip(m_chipBili, SourceFilter::BilibiliOnly);

    m_filterLayout->addWidget(m_chipAll);
    m_filterLayout->addWidget(m_chipNcm);
    m_filterLayout->addWidget(m_chipQm);
    m_filterLayout->addWidget(m_chipBili);
    m_filterLayout->addStretch(1);

    m_summaryRow = new QWidget(m_filterRow);
    m_summaryRow->setAttribute(Qt::WA_TranslucentBackground, true);
    m_summaryLayout = new QHBoxLayout(m_summaryRow);
    m_summaryLayout->setContentsMargins(8, 0, 0, 0);
    m_summaryLayout->setSpacing(6);
    m_filterLayout->addWidget(m_summaryRow);

    resLay->addWidget(m_filterRow);

    // Results stack: 0 = Status card, 1 = Virtualized SongListView, 2 = Albums/Artists grid scroll
    m_resultsStack = new QStackedWidget(m_resultsHost);
    m_resultsStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // Results page 0: Status card
    m_statusHost = new QWidget(m_resultsStack);
    m_statusLayout = new QVBoxLayout(m_statusHost);
    m_statusLayout->setContentsMargins(0, 0, 0, 0);
    m_statusLayout->setSpacing(0);
    m_resultsStack->addWidget(m_statusHost);

    // Results page 1: Virtualized SongListView inside ArrisSurface
    m_songListCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_resultsStack);
    auto* songCardLay = new QVBoxLayout(m_songListCard);
    songCardLay->setContentsMargins(6, 6, 6, 6);
    songCardLay->setSpacing(0);

    m_songListView = new SongListView(m_theme, SongRowDelegate::Style::List, m_songListCard);
    m_songListView->viewport()->setAutoFillBackground(false);
    connect(m_songListView, &SongListView::songActivated, this,
            [this](const SongItem& song, int sourceIndex) {
                recordSongHistory(song);
                const int idx = std::clamp(sourceIndex, 0, std::max(0, static_cast<int>(m_filteredSongs.size()) - 1));
                if (!m_filteredSongs.empty()) {
                    emit playListRequested(m_filteredSongs, idx);
                } else {
                    emit playSongRequested(song);
                }
            });
    connect(m_songListView, &SongListView::playNextClicked, this, &SearchPage::insertNextRequested);
    connect(m_songListView, &SongListView::moreClicked, this, &SearchPage::songMoreRequested);
    songCardLay->addWidget(m_songListView);
    m_resultsStack->addWidget(m_songListCard);

    // Results page 2: Scrollable Albums / Artists grid
    m_gridScroll = new QScrollArea(m_resultsStack);
    m_gridScroll->setWidgetResizable(true);
    m_gridScroll->setFrameShape(QFrame::NoFrame);
    m_gridScroll->viewport()->setAutoFillBackground(false);

    m_gridHost = new QWidget(m_gridScroll);
    m_gridHost->setAttribute(Qt::WA_TranslucentBackground, true);
    m_gridLayout = new QVBoxLayout(m_gridHost);
    m_gridLayout->setContentsMargins(0, 0, 4, 16);
    m_gridLayout->setSpacing(0);
    m_gridScroll->setWidget(m_gridHost);
    m_resultsStack->addWidget(m_gridScroll);

    resLay->addWidget(m_resultsStack, 1);
    m_modeStack->addWidget(m_resultsHost);
    innerLay->addWidget(m_modeStack, 1);

    // Floating SearchSuggestPopup overlay (child of SearchPage, never steals focus!)
    m_suggestPopup = new SearchSuggestPopup(m_theme, this);
    m_suggestPopup->onKeyword = [this](const QString& kw) {
        hideSuggestPopup();
        setSearchTextProgrammatically(kw);
        triggerSearch(kw, m_currentType);
    };
    m_suggestPopup->onSong = [this](const SongItem& song) {
        hideSuggestPopup();
        recordSongHistory(song);
        emit playSongRequested(song);
    };
    m_suggestPopup->onArtist = [this](const ArtistDetail& artist) {
        hideSuggestPopup();
        recordArtistHistory(artist);
        emit openArtistRequested(artist);
    };
    m_suggestPopup->onAlbum = [this](const AlbumDetail& album) {
        hideSuggestPopup();
        recordAlbumHistory(album);
        emit openAlbumRequested(album);
    };
}

void SearchPage::applyTheme() {
    const QString css = transparentScrollStyle(m_theme);
    if (m_historyScroll) m_historyScroll->setStyleSheet(css);
    if (m_gridScroll) m_gridScroll->setStyleSheet(css);
}

void SearchPage::setSearchTextProgrammatically(const QString& text) {
    m_programmaticText = true;
    m_searchField->setText(text);
    m_programmaticText = false;
}

void SearchPage::repositionSuggestPopup() {
    if (!m_suggestPopup || !m_searchField) return;
    const QPoint topLeft = m_searchField->mapTo(this, QPoint(0, m_searchField->height() + 6));
    const int maxH = std::max(140, height() - topLeft.y() - 16);
    const int h = std::min(m_suggestPopup->idealHeight(), maxH);
    m_suggestPopup->setGeometry(topLeft.x(), topLeft.y(), m_searchField->width(), h);
    m_suggestPopup->raise();
}

void SearchPage::hideSuggestPopup() {
    if (m_suggestPopup) {
        m_suggestPopup->clearHighlight();
        m_suggestPopup->hide();
    }
}

void SearchPage::triggerSearch(const QString& query, SearchType type) {
    m_suggestTimer.stop();
    hideSuggestPopup();

    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        m_currentQuery.clear();
        m_showingResults = false;
        m_result = {};
        m_filteredSongs.clear();
        if (m_songListView) m_songListView->setSongs({}, false);
        updateModeVisibility();
        rebuildHistory();
        return;
    }

    const bool queryOrTypeChanged = (trimmed != m_currentQuery || type != m_currentType);
    m_currentQuery = trimmed;
    m_currentType = type;
    m_showingResults = true;
    m_loading = true;
    if (queryOrTypeChanged) {
        m_result = {};
        m_filteredSongs.clear();
    }

    recordQueryHistory(trimmed);

    m_searchField->setLoading(true);
    m_tabs->setCurrentIndex(tabIndexFromType(type), false);
    if (m_songListView) m_songListView->scrollToTop();
    if (m_gridScroll && m_gridScroll->verticalScrollBar()) {
        m_gridScroll->verticalScrollBar()->setValue(0);
    }

    updateModeVisibility();
    rebuildSummaryRow();
    rebuildFilterRow();
    rebuildResults();
    emit searchSubmitted(trimmed, type);
}

void SearchPage::updateModeVisibility() {
    if (m_modeStack) {
        m_modeStack->setCurrentIndex(m_showingResults ? 1 : 0);
    }
}

void SearchPage::recordQueryHistory(const QString& query) {
    if (!m_historyStore) return;
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) return;

    const uint64_t h = fnv1a64(trimmed.toLower().toStdString()) & 0x7FFFFFFFFFFFFFFFULL;
    SearchHistoryItem item;
    item.id = -static_cast<int64_t>(h == 0 ? 1 : h);
    item.title = trimmed;
    item.subtitle = QStringLiteral("搜索词");
    item.source = QStringLiteral("query");
    m_historyStore->add(SearchHistorySection::Songs, std::move(item));
}

void SearchPage::recordSongHistory(const SongItem& song) {
    if (!m_historyStore || song.id <= 0) return;
    m_historyStore->addSong(song);
}

void SearchPage::recordAlbumHistory(const AlbumDetail& album) {
    if (!m_historyStore || album.id <= 0) return;
    SearchHistoryItem item;
    item.id = album.id;
    item.title = QString::fromStdString(album.name);
    if (album.picUrl) item.coverUrl = QString::fromStdString(*album.picUrl);
    if (album.artist && !album.artist->name.empty()) {
        item.subtitle = album.artist->nameQ();
    } else {
        item.subtitle = sourceShortLabel(album.source);
    }
    item.source = sourceKeyQ(album.source);
    if (album.mid) item.sourceId = QString::fromStdString(*album.mid);
    m_historyStore->add(SearchHistorySection::Albums, std::move(item));
}

void SearchPage::recordArtistHistory(const ArtistDetail& artist) {
    if (!m_historyStore || artist.id <= 0) return;
    SearchHistoryItem item;
    item.id = artist.id;
    item.title = QString::fromStdString(artist.name);
    if (artist.picUrl) item.coverUrl = QString::fromStdString(*artist.picUrl);
    else if (artist.cover) item.coverUrl = QString::fromStdString(*artist.cover);
    item.subtitle = sourceShortLabel(artist.source);
    item.source = sourceKeyQ(artist.source);
    if (artist.mid) item.sourceId = QString::fromStdString(*artist.mid);
    m_historyStore->add(SearchHistorySection::Artists, std::move(item));
}

void SearchPage::rebuildHistory() {
    clearLayout(m_historyLayout);
    const auto& pal = m_theme->palette();

    const std::vector<SearchHistorySection> sections{
        SearchHistorySection::Songs,
        SearchHistorySection::Albums,
        SearchHistorySection::Artists,
    };

    bool anyHistory = false;
    if (m_historyStore) {
        for (const auto sec : sections) {
            const auto items = m_historyStore->items(sec);
            if (items.empty()) continue;
            anyHistory = true;

            auto* card = new ArrisSurface(m_theme, AppShapes::Large, false);
            auto* cardLay = new QVBoxLayout(card);
            cardLay->setContentsMargins(16, 12, 16, 12);
            cardLay->setSpacing(4);

            auto* hdr = new QHBoxLayout();
            auto* title = new QLabel(sectionTitleForHistory(sec), card);
            title->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700; color: %1; background: transparent;")
                                     .arg(pal.onSurface.name()));
            hdr->addWidget(title);
            hdr->addStretch(1);

            auto* clearBtn = new ArrisButton(QStringLiteral("清空"), m_theme, ArrisButton::Style::Ghost, card);
            clearBtn->setFocusPolicy(Qt::NoFocus);
            clearBtn->setMinimumHeight(30);
            clearBtn->setFixedHeight(30);
            connect(clearBtn, &QPushButton::clicked, this, [this, sec]() {
                if (m_historyStore) {
                    m_historyStore->clearSection(sec);
                    rebuildHistory();
                }
            });
            hdr->addWidget(clearBtn);
            cardLay->addLayout(hdr);

            for (const auto& item : items) {
                auto onRowClick = [this, sec, item]() {
                    const MusicSource src = item.source.isEmpty()
                                                ? sourceOfId(item.id)
                                                : parseSourceKeyQ(item.source);
                    if (sec == SearchHistorySection::Songs && item.id > 0) {
                        SongItem s;
                        s.id = item.id;
                        s.name = item.title.toStdString();
                        if (!item.subtitle.isEmpty()) {
                            ArtistItem a;
                            a.name = item.subtitle.toStdString();
                            s.artists.push_back(std::move(a));
                        }
                        if (!item.coverUrl.isEmpty()) {
                            AlbumItem al;
                            al.picUrl = item.coverUrl.toStdString();
                            s.album = std::move(al);
                        }
                        s.source = std::string(sourceKey(src));
                        if (!item.sourceId.isEmpty()) s.sourceId = item.sourceId.toStdString();
                        if (!item.mediaId.isEmpty()) s.mediaId = item.mediaId.toStdString();
                        emit playSongRequested(s);
                    } else if (sec == SearchHistorySection::Albums && item.id > 0) {
                        AlbumDetail al;
                        al.source = src;
                        al.id = item.id;
                        al.name = item.title.toStdString();
                        if (!item.sourceId.isEmpty()) al.mid = item.sourceId.toStdString();
                        if (!item.coverUrl.isEmpty()) al.picUrl = item.coverUrl.toStdString();
                        emit openAlbumRequested(al);
                    } else if (sec == SearchHistorySection::Artists && item.id > 0) {
                        ArtistDetail ar;
                        ar.source = src;
                        ar.id = item.id;
                        ar.name = item.title.toStdString();
                        if (!item.sourceId.isEmpty()) ar.mid = item.sourceId.toStdString();
                        if (!item.coverUrl.isEmpty()) ar.picUrl = item.coverUrl.toStdString();
                        emit openArtistRequested(ar);
                    } else {
                        setSearchTextProgrammatically(item.title);
                        triggerSearch(item.title, m_currentType);
                    }
                };

                auto* row = new HistoryRowWidget(m_theme, std::move(onRowClick), card);
                auto* rowLay = new QHBoxLayout(row);
                rowLay->setContentsMargins(8, 4, 8, 4);
                rowLay->setSpacing(10);

                if (item.id <= 0) {
                    auto* searchIc = new ArrisVectorIcon(ArrisIcon::Search, m_theme, 18, false, row);
                    auto* icBox = new QWidget(row);
                    icBox->setFixedSize(38, 38);
                    auto* icLay = new QHBoxLayout(icBox);
                    icLay->setContentsMargins(0, 0, 0, 0);
                    icLay->addWidget(searchIc, 0, Qt::AlignCenter);
                    rowLay->addWidget(icBox);
                } else {
                    auto* cover = new RoundedCoverWidget(m_theme, 38, sec == SearchHistorySection::Artists, row);
                    cover->setFallbackTitle(item.title);
                    rowLay->addWidget(cover);
                    loadCover(cover, item.coverUrl, 38);
                }

                auto* textCol = new QVBoxLayout();
                textCol->setContentsMargins(0, 0, 0, 0);
                textCol->setSpacing(1);
                auto* tLbl = new QLabel(item.title, row);
                tLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                tLbl->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;")
                                        .arg(pal.onSurface.name()));
                const QString fallbackSrc = (item.source.isEmpty() || item.source == QLatin1String("query"))
                                                ? QString{}
                                                : sourceShortLabel(parseSourceKeyQ(item.source));
                auto* sLbl = new QLabel(item.subtitle.isEmpty() ? fallbackSrc : item.subtitle, row);
                sLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                sLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; background: transparent;")
                                        .arg(pal.onSurfaceVariant.name()));
                textCol->addWidget(tLbl);
                textCol->addWidget(sLbl);
                rowLay->addLayout(textCol, 1);

                auto* rmBtn = new ArrisIconButton(ArrisIcon::Close, m_theme, 28, false, row);
                rmBtn->setFocusPolicy(Qt::NoFocus);
                rmBtn->setStrokeWidth(1.9);
                rmBtn->setToolTip(QStringLiteral("移除"));
                connect(rmBtn, &QPushButton::clicked, this, [this, sec, item]() {
                    if (m_historyStore) {
                        m_historyStore->remove(sec, item);
                        rebuildHistory();
                    }
                });
                rowLay->addWidget(rmBtn);

                cardLay->addWidget(row);
            }
            m_historyLayout->addWidget(card);
        }
    }

    if (!anyHistory) {
        auto* hint = new ArrisSurface(m_theme, AppShapes::ExtraLarge, false);
        auto* lay = new QVBoxLayout(hint);
        lay->setContentsMargins(36, 40, 36, 40);
        lay->setSpacing(12);

        auto* icon = new RoundedCoverWidget(m_theme, 72, false, hint);
        icon->setProtrudingVinyl(true);
        icon->setFallbackTitle(QStringLiteral("搜索"));
        lay->addWidget(icon, 0, Qt::AlignHCenter);

        auto* title = new QLabel(QStringLiteral("想听点什么？"), hint);
        title->setAlignment(Qt::AlignCenter);
        title->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        title->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: 700; color: %1; background: transparent;")
                                 .arg(pal.onSurface.name()));
        lay->addWidget(title);

        auto* sub = new QLabel(QStringLiteral("搜索单曲、歌词、专辑或歌手，回车立即开始。"), hint);
        sub->setAlignment(Qt::AlignCenter);
        sub->setWordWrap(true);
        sub->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        sub->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;")
                               .arg(pal.onSurfaceVariant.name()));
        lay->addWidget(sub);

        // Quick-search suggestion chips — centered wrapping flow layout
        const QStringList suggestions{
            QStringLiteral("晴天"),
            QStringLiteral("晚风"),
            QStringLiteral("轻音乐"),
            QStringLiteral("Lo-Fi"),
            QStringLiteral("后摇"),
            QStringLiteral("纯音乐"),
        };
        auto* chipsHost = new QWidget(hint);
        chipsHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* flow = new CenteredFlowLayout(chipsHost, 8, 8);
        flow->setContentsMargins(0, 6, 0, 0);
        for (const QString& kw : suggestions) {
            auto* chip = new ArrisChip(kw, m_theme, false, chipsHost);
            chip->setFocusPolicy(Qt::NoFocus);
            connect(chip, &QPushButton::clicked, this, [this, kw]() {
                setSearchTextProgrammatically(kw);
                triggerSearch(kw, m_currentType);
            });
            flow->addWidget(chip);
        }
        lay->addWidget(chipsHost);

        m_historyLayout->addWidget(hint);
    }
}

void SearchPage::rebuildSummaryRow() {
    clearLayout(m_summaryLayout);
    const auto& pal = m_theme->palette();

    QStringList parts;
    bool anyError = false;
    bool anyPending = m_loading;

    if (m_result.statuses.empty()) {
        if (m_loading) {
            parts.push_back(QStringLiteral("检索中…"));
        }
    } else {
        for (const auto& st : m_result.statuses) {
            if (st.source == MusicSource::Bilibili && !m_biliEnabled) continue;
            const QString name = sourceShortLabel(st.source);
            if (st.pending) {
                anyPending = true;
                parts.push_back(QStringLiteral("%1 …").arg(name));
            } else if (st.ok) {
                parts.push_back(QStringLiteral("%1 %2").arg(name).arg(st.totalCount));
            } else if (st.timedOut) {
                anyError = true;
                parts.push_back(QStringLiteral("%1 超时").arg(name));
            } else {
                anyError = true;
                parts.push_back(QStringLiteral("%1 失败").arg(name));
            }
        }
    }

    if (!parts.isEmpty()) {
        auto* summaryLbl = new QLabel(parts.join(QStringLiteral(" · ")), m_summaryRow);
        summaryLbl->setStyleSheet(QStringLiteral(
            "font-size: 12px; color: %1; background: transparent;")
            .arg(anyPending ? pal.accentInk.name() : pal.onSurfaceVariant.name()));
        m_summaryLayout->addWidget(summaryLbl);
    }

    if (anyError) {
        auto* retryBtn = new QPushButton(QStringLiteral("重试"), m_summaryRow);
        retryBtn->setFocusPolicy(Qt::NoFocus);
        retryBtn->setCursor(Qt::PointingHandCursor);
        retryBtn->setFlat(true);
        retryBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: none; padding: 0 4px;"
            "  font-size: 12px; font-weight: 600; color: %1; }"
            "QPushButton:hover { text-decoration: underline; }")
            .arg(pal.accentInk.name()));
        connect(retryBtn, &QPushButton::clicked, this, [this]() {
            if (!m_currentQuery.isEmpty()) {
                triggerSearch(m_currentQuery, m_currentType);
            }
        });
        m_summaryLayout->addWidget(retryBtn);
    }
}

void SearchPage::rebuildFilterRow() {
    m_chipAll->setText(QStringLiteral("全部"));
    m_chipAll->setSelected(m_sourceFilter == SourceFilter::All);
    m_chipNcm->setSelected(m_sourceFilter == SourceFilter::NeteaseOnly);
    m_chipQm->setSelected(m_sourceFilter == SourceFilter::QqOnly);
    m_chipBili->setVisible(m_biliEnabled);
    m_chipBili->setSelected(m_sourceFilter == SourceFilter::BilibiliOnly);
}

void SearchPage::showStatusCard(const QString& title, const QString& subtitle) {
    clearLayout(m_statusLayout);
    const auto& pal = m_theme->palette();

    auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, m_statusHost);
    auto* lay = new QVBoxLayout(card);
    lay->setContentsMargins(32, 36, 32, 36);
    lay->setSpacing(8);

    auto* t = new QLabel(title, card);
    t->setAlignment(Qt::AlignCenter);
    t->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    t->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 600; color: %1; background: transparent;")
                         .arg(pal.onSurface.name()));

    auto* s = new QLabel(subtitle, card);
    s->setAlignment(Qt::AlignCenter);
    s->setWordWrap(true);
    s->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    s->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                         .arg(pal.onSurfaceVariant.name()));

    lay->addWidget(t);
    lay->addWidget(s);
    m_statusLayout->addWidget(card);
    m_statusLayout->addStretch(1);
    m_resultsStack->setCurrentIndex(0);
}

void SearchPage::rebuildResults() {
    const auto& pal = m_theme->palette();

    if (m_currentType == SearchType::Songs || m_currentType == SearchType::Lyrics) {
        m_filteredSongs.clear();
        m_filteredSongs.reserve(m_result.songs.size());
        for (const auto& s : m_result.songs) {
            if (matchesFilter(s.resolvedSource())) {
                m_filteredSongs.push_back(s);
            }
        }
        if (m_filteredSongs.empty()) {
            m_songListView->setSongs({}, false);
            if (m_loading) {
                showStatusCard(QStringLiteral("正在搜索…"), QStringLiteral("关键词：%1").arg(m_currentQuery));
            } else {
                showStatusCard(QStringLiteral("当前筛选下暂无结果"),
                               QStringLiteral("可尝试切换上方来源筛选标签或更换关键词。"));
            }
            return;
        }

        m_songListView->setSongs(m_filteredSongs, false);
        m_songListView->setActiveSong(m_currentKey);
        m_resultsStack->setCurrentIndex(1);
        return;
    }

    clearLayout(m_gridLayout);

    if (m_currentType == SearchType::Albums) {
        std::vector<AlbumDetail> filtered;
        for (const auto& a : m_result.albums) {
            if (matchesFilter(a.source)) filtered.push_back(a);
        }
        if (filtered.empty()) {
            if (m_loading) {
                showStatusCard(QStringLiteral("正在搜索专辑…"), QStringLiteral("关键词：%1").arg(m_currentQuery));
            } else {
                showStatusCard(QStringLiteral("当前筛选下暂无专辑结果"),
                               QStringLiteral("可尝试切换上方来源筛选标签或更换关键词。"));
            }
            return;
        }

        const int cols = computeGridColumns();
        m_lastGridCols = cols;

        auto* gridWrap = new QWidget(m_gridHost);
        auto* grid = new QGridLayout(gridWrap);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(14);
        grid->setVerticalSpacing(14);
        for (int c = 0; c < cols; ++c) {
            grid->setColumnStretch(c, 1);
        }

        for (int i = 0; i < static_cast<int>(filtered.size()); ++i) {
            const auto album = filtered[static_cast<size_t>(i)];
            auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, gridWrap);
            card->setClickable(true);
            auto* lay = new QVBoxLayout(card);
            lay->setContentsMargins(12, 12, 12, 12);
            lay->setSpacing(6);

            auto* cover = new RoundedCoverWidget(m_theme, 136, false, card);
            cover->setFallbackTitle(QString::fromStdString(album.name));
            lay->addWidget(cover, 0, Qt::AlignHCenter);
            if (album.picUrl) loadCover(cover, QString::fromStdString(*album.picUrl), 136);

            auto* title = new QLabel(QString::fromStdString(album.name), card);
            title->setWordWrap(true);
            title->setMaximumHeight(44);
            title->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;")
                                     .arg(pal.onSurface.name()));
            lay->addWidget(title);

            QString sub = album.artist ? album.artist->nameQ() : QString{};
            if (sub.isEmpty()) sub = sourceShortLabel(album.source);
            else sub += QStringLiteral(" · ") + sourceShortLabel(album.source);
            auto* subLbl = new QLabel(sub, card);
            subLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; background: transparent;")
                                      .arg(pal.onSurfaceVariant.name()));
            lay->addWidget(subLbl);

            connect(card, &ArrisSurface::clicked, this, [this, album]() {
                recordAlbumHistory(album);
                emit openAlbumRequested(album);
            });
            grid->addWidget(card, i / cols, i % cols);
        }
        m_gridLayout->addWidget(gridWrap);
        m_gridLayout->addStretch(1);
        m_resultsStack->setCurrentIndex(2);
        return;
    }

    // Artists
    std::vector<ArtistDetail> filtered;
    for (const auto& a : m_result.artists) {
        if (matchesFilter(a.source)) filtered.push_back(a);
    }
    if (filtered.empty()) {
        if (m_loading) {
            showStatusCard(QStringLiteral("正在搜索歌手…"), QStringLiteral("关键词：%1").arg(m_currentQuery));
        } else {
            showStatusCard(QStringLiteral("当前筛选下暂无歌手结果"),
                           QStringLiteral("可尝试切换上方来源筛选标签或更换关键词。"));
        }
        return;
    }

    const int cols = computeGridColumns();
    m_lastGridCols = cols;

    auto* gridWrap = new QWidget(m_gridHost);
    auto* grid = new QGridLayout(gridWrap);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(14);
    for (int c = 0; c < cols; ++c) {
        grid->setColumnStretch(c, 1);
    }

    for (int i = 0; i < static_cast<int>(filtered.size()); ++i) {
        const auto artist = filtered[static_cast<size_t>(i)];
        auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, gridWrap);
        card->setClickable(true);
        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(14, 16, 14, 14);
        lay->setSpacing(8);

        auto* avatar = new RoundedCoverWidget(m_theme, 108, true, card);
        avatar->setFallbackTitle(QString::fromStdString(artist.name));
        lay->addWidget(avatar, 0, Qt::AlignHCenter);
        if (artist.picUrl) loadCover(avatar, QString::fromStdString(*artist.picUrl), 108);

        auto* nameLbl = new QLabel(QString::fromStdString(artist.name), card);
        nameLbl->setAlignment(Qt::AlignCenter);
        nameLbl->setWordWrap(true);
        nameLbl->setMaximumHeight(44);
        nameLbl->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 600; color: %1; background: transparent;")
                                   .arg(pal.onSurface.name()));
        lay->addWidget(nameLbl);

        auto* srcLbl = new QLabel(sourceShortLabel(artist.source), card);
        srcLbl->setAlignment(Qt::AlignCenter);
        srcLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; background: transparent;")
                                  .arg(pal.onSurfaceVariant.name()));
        lay->addWidget(srcLbl);

        connect(card, &ArrisSurface::clicked, this, [this, artist]() {
            recordArtistHistory(artist);
            emit openArtistRequested(artist);
        });
        grid->addWidget(card, i / cols, i % cols);
    }
    m_gridLayout->addWidget(gridWrap);
    m_gridLayout->addStretch(1);
    m_resultsStack->setCurrentIndex(2);
}

void SearchPage::loadCover(RoundedCoverWidget* target, const QString& url, int sizePx) {
    if (!m_artwork || !target || url.isEmpty()) return;
    QPointer<RoundedCoverWidget> guard(target);
    m_artwork->loadImage(url, sizePx, [guard](const QPixmap& pix) {
        if (guard && !pix.isNull()) {
            guard->setPixmap(pix);
        }
    });
}

void SearchPage::clearLayout(QLayout* layout) {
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

} // namespace arris
