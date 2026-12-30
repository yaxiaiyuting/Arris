#pragma once

#include "core/Models.hpp"
#include "providers/ProviderTypes.hpp"

#include <QPoint>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <optional>
#include <vector>

class QHBoxLayout;
class QLabel;
class QLayout;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

namespace arris {

class ArtworkCache;
class ArrisButton;
class ArrisChip;
class ArrisIconButton;
class ArrisMasthead;
class ArrisSearchField;
class ArrisSegmentedTabs;
class ArrisSurface;
class RoundedCoverWidget;
class SearchHistoryStore;
class SearchSuggestPopup;
class SongListView;
class ThemeManager;

class SearchPage : public QWidget {
    Q_OBJECT
public:
    explicit SearchPage(ThemeManager* theme, QWidget* parent = nullptr);

    void setArtworkCache(ArtworkCache* cache);
    void setHistoryStore(SearchHistoryStore* store);
    void setBilibiliEnabled(bool enabled);
    void setLoading(bool loading);
    void setSearchResult(const QString& query,
                         SearchType type,
                         const SearchResult& result,
                         bool stillLoading = false);
    void setSearchSuggestions(const SearchSuggestResult& suggest);
    void setCurrentSong(const std::optional<TrackKey>& key);
    void refreshHistory();
    void focusSearchField();

signals:
    void searchSubmitted(const QString& query, arris::SearchType type);
    void suggestRequested(const QString& query);
    void recognizeRequested();
    void playSongRequested(const arris::SongItem& song);
    void playListRequested(const std::vector<arris::SongItem>& songs, int startIndex);
    void insertNextRequested(const arris::SongItem& song);
    void songMoreRequested(const arris::SongItem& song, const QPoint& globalPos);
    void openAlbumRequested(const arris::AlbumDetail& album);
    void openArtistRequested(const arris::ArtistDetail& artist);

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum class SourceFilter : uint8_t {
        All = 0,
        NeteaseOnly = 1,
        QqOnly = 2,
        BilibiliOnly = 3,
    };

    void buildUi();
    void applyTheme();
    void setSearchTextProgrammatically(const QString& text);
    void triggerSearch(const QString& query, SearchType type);
    void updateModeVisibility();
    void repositionSuggestPopup();
    void hideSuggestPopup();
    void rebuildHistory();
    void rebuildSummaryRow();
    void rebuildFilterRow();
    void rebuildResults();
    void showStatusCard(const QString& title, const QString& subtitle);
    void recordQueryHistory(const QString& query);
    void recordSongHistory(const SongItem& song);
    void recordAlbumHistory(const AlbumDetail& album);
    void recordArtistHistory(const ArtistDetail& artist);
    void loadCover(RoundedCoverWidget* target, const QString& url, int sizePx);
    void clearLayout(QLayout* layout);
    int computeGridColumns() const;
    bool matchesFilter(MusicSource src) const noexcept;
    static SearchType typeFromTabIndex(int index) noexcept;
    static int tabIndexFromType(SearchType type) noexcept;

    ThemeManager* m_theme = nullptr;
    ArtworkCache* m_artwork = nullptr;
    SearchHistoryStore* m_historyStore = nullptr;

    bool m_biliEnabled = false;
    bool m_loading = false;
    bool m_showingResults = false;
    bool m_programmaticText = false;
    int m_lastGridCols = 4;
    QString m_currentQuery;
    SearchType m_currentType = SearchType::Songs;
    SourceFilter m_sourceFilter = SourceFilter::All;
    SearchResult m_result;
    std::vector<SongItem> m_filteredSongs;
    std::optional<TrackKey> m_currentKey;

    QTimer m_suggestTimer;

    QWidget* m_inner = nullptr;
    ArrisMasthead* m_masthead = nullptr;
    ArrisSearchField* m_searchField = nullptr;
    ArrisIconButton* m_recognizeBtn = nullptr;
    SearchSuggestPopup* m_suggestPopup = nullptr;

    QStackedWidget* m_modeStack = nullptr;

    // History view (scrollable)
    QScrollArea* m_historyScroll = nullptr;
    QWidget* m_historyHost = nullptr;
    QVBoxLayout* m_historyLayout = nullptr;

    // Results view (fixed chrome + virtualized SongListView / scrollable grid)
    QWidget* m_resultsHost = nullptr;
    ArrisSegmentedTabs* m_tabs = nullptr;
    QWidget* m_summaryRow = nullptr;
    QHBoxLayout* m_summaryLayout = nullptr;
    QWidget* m_filterRow = nullptr;
    QHBoxLayout* m_filterLayout = nullptr;
    ArrisChip* m_chipAll = nullptr;
    ArrisChip* m_chipNcm = nullptr;
    ArrisChip* m_chipQm = nullptr;
    ArrisChip* m_chipBili = nullptr;

    QStackedWidget* m_resultsStack = nullptr;
    QWidget* m_statusHost = nullptr;
    QVBoxLayout* m_statusLayout = nullptr;
    ArrisSurface* m_songListCard = nullptr;
    SongListView* m_songListView = nullptr;
    QScrollArea* m_gridScroll = nullptr;
    QWidget* m_gridHost = nullptr;
    QVBoxLayout* m_gridLayout = nullptr;
};

} // namespace arris
