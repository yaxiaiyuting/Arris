#pragma once

#include "core/Models.hpp"
#include "providers/ProviderTypes.hpp"

#include <QPoint>
#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

class QLabel;
class QLayout;
class QScrollArea;
class QVBoxLayout;
class QHBoxLayout;
class QGridLayout;
class QBoxLayout;

namespace arris {

class ArtworkCache;
class ArrisButton;
class ArrisIconButton;
class ArrisMasthead;
class ArrisRecordSleeveWidget;
class ArrisSurface;
class CoverLightCard;
class PlaylistCardWidget;
class RoundedCoverWidget;
class ThemeManager;

class HomePage : public QWidget {
    Q_OBJECT
public:
    explicit HomePage(ThemeManager* theme, QWidget* parent = nullptr);

    void setHomeFeed(const HomeFeed& feed);
    void setLoading(bool loading);
    void setError(const QString& message);
    void setArtworkCache(ArtworkCache* cache);

signals:
    void refreshRequested();
    void playSongRequested(const arris::SongItem& song);
    void playListRequested(const std::vector<arris::SongItem>& songs, int startIndex);
    void insertNextRequested(const arris::SongItem& song);
    void songMoreRequested(const arris::SongItem& song, const QPoint& globalPos);
    void openPlaylistRequested(const arris::Playlist& playlist);
    void playPlaylistRequested(const arris::Playlist& playlist);
    void playlistMoreRequested(const arris::Playlist& playlist, const QPoint& globalPos);
    void openDailyRequested();
    void startFmRequested();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildUi();
    void applyTheme();
    void updateHeroDirection();
    void rebuildContent();
    void rebuildHeroSection();
    void rebuildDailyStrip();
    void rebuildChartsSection();
    void rebuildPlaylistsSection();
    void rebuildNewSongsSection();
    void loadCover(RoundedCoverWidget* target, const QString& url, int sizePx);
    void loadPlaylistCover(PlaylistCardWidget* target, const QString& url, int sizePx);
    void clearLayout(QLayout* layout);
    int availableInnerWidth() const;
    int dailyColumnsForWidth(int width) const;
    int playlistColumnsForWidth(int width) const;
    QWidget* makeSectionHeader(const QString& title,
                               const QString& actionText = {},
                               const std::function<void()>& onAction = {});

    ThemeManager* m_theme = nullptr;
    ArtworkCache* m_artwork = nullptr;
    HomeFeed m_feed;
    bool m_hasFeed = false;
    bool m_loading = false;
    QString m_error;

    QScrollArea* m_scroll = nullptr;
    QWidget* m_inner = nullptr;
    QVBoxLayout* m_innerLayout = nullptr;
    ArrisMasthead* m_masthead = nullptr;

    // Status banners
    ArrisSurface* m_bannerCard = nullptr;
    QLabel* m_bannerLabel = nullptr;
    ArrisButton* m_bannerRetryBtn = nullptr;

    // Empty / offline state
    ArrisSurface* m_emptyCard = nullptr;
    ArrisRecordSleeveWidget* m_emptyVinyl = nullptr;
    QLabel* m_emptyTitle = nullptr;
    QLabel* m_emptySubtitle = nullptr;
    ArrisButton* m_emptyRetryBtn = nullptr;

    // Main content sections container
    QWidget* m_sectionsHost = nullptr;
    QVBoxLayout* m_sectionsLayout = nullptr;

    // Hero row
    QBoxLayout* m_heroLayout = nullptr;
    CoverLightCard* m_dailyHero = nullptr;
    QLabel* m_dailyEyebrow = nullptr;
    QLabel* m_dailyTitle = nullptr;
    QLabel* m_dailyMeta = nullptr;
    ArrisButton* m_dailyPlayBtn = nullptr;
    RoundedCoverWidget* m_dailyVinyl = nullptr;

    ArrisSurface* m_fmStrip = nullptr;
    QLabel* m_fmTitle = nullptr;
    QLabel* m_fmSubtitle = nullptr;
    ArrisIconButton* m_fmPlayBtn = nullptr;

    // Dynamic section containers
    QWidget* m_dailyStripSection = nullptr;
    QGridLayout* m_dailyGridLayout = nullptr;
    int m_lastDailyCols = 0;

    QWidget* m_chartsSection = nullptr;
    QGridLayout* m_chartsLayout = nullptr;

    QWidget* m_playlistsSection = nullptr;
    QGridLayout* m_playlistsGridLayout = nullptr;
    ArrisButton* m_playlistsToggleBtn = nullptr;
    bool m_playlistsExpanded = false;
    int m_lastPlaylistCols = 0;

    QWidget* m_newSongsSection = nullptr;
    QVBoxLayout* m_newSongsLayout = nullptr;
};

} // namespace arris
