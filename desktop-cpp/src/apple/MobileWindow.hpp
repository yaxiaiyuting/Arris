#pragma once

#include "core/Models.hpp"

#include <QWidget>
#include <array>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTimer;

namespace arris {
class ArtworkCache;
class LocalLibraryStore;
class PlaybackController;
class ProviderManager;
class SavedSongsStore;

namespace apple {
class AlbumTile;

class MobileWindow final : public QWidget {
public:
    MobileWindow(PlaybackController& playback, LocalLibraryStore& library,
                 SavedSongsStore& saved, ArtworkCache& art, ProviderManager& providers,
                 QString musicDirectory, QString covers, QWidget* parent = nullptr);
    void scan(const QStringList& imports = {});

protected:
    void resizeEvent(QResizeEvent*) override;

private:
    enum class Page : int { Playing, Library, Search, Queue };
    PlaybackController& player;
    LocalLibraryStore& library;
    SavedSongsStore& saved;
    ArtworkCache& artwork;
    ProviderManager& providers;
    const QString musicDirectory;
    const QString covers;
    Page page = Page::Playing;
    bool favorites = false;
    bool scanning = false;
    bool compact = false;
    uint64_t searchGeneration = 0;
    uint64_t coverGeneration = 0;
    std::vector<SongItem> results;
    std::vector<SongItem> listed;
    std::array<QPushButton*, 4> tabs{};
    QStackedWidget* content = nullptr;
    QWidget* brand = nullptr;
    AlbumTile* cover = nullptr;
    QLabel* title = nullptr;
    QLabel* artist = nullptr;
    QLabel* lyric = nullptr;
    QLabel* message = nullptr;
    QLabel* footer = nullptr;
    QLabel* elapsed = nullptr;
    QLabel* duration = nullptr;
    QLabel* empty = nullptr;
    QWidget* libraryTools = nullptr;
    QWidget* searchTools = nullptr;
    QPushButton* addButton = nullptr;
    QPushButton* refreshButton = nullptr;
    QPushButton* savedButton = nullptr;
    QPushButton* modeButton = nullptr;
    QPushButton* playButton = nullptr;
    QPushButton* likeButton = nullptr;
    QLineEdit* query = nullptr;
    QListWidget* list = nullptr;
    QSlider* seek = nullptr;
    QTimer* messageTimeout = nullptr;
    QString searchHint;
    void build();
    void setPage(Page);
    void updateList();
    void updateSong();
    void updateControls();
    void updateProgress(qint64 current, qint64 total);
    void updateLayoutMode();
    void notify(const QString&, bool error = false);
    void importFiles();
    void search();
    void playRow(int row);
};

} // namespace apple
} // namespace arris
