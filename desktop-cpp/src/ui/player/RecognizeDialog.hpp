#pragma once

#include "audio/AudioCapture.hpp"
#include "core/Models.hpp"
#include "providers/ProviderTypes.hpp"
#include "ui/ThemeManager.hpp"

#include <QByteArray>
#include <QDialog>
#include <QString>

#include <cstdint>
#include <vector>

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace arris {

class ArrisButton;
class ArrisSegmentedTabs;
class ArtworkCache;
class ProviderManager;

class RecognizeDialog : public QDialog {
    Q_OBJECT
public:
    explicit RecognizeDialog(ThemeManager* theme,
                             ProviderManager* providers,
                             ArtworkCache* artwork,
                             QWidget* parent = nullptr);
    ~RecognizeDialog() override;

signals:
    void playSongRequested(const arris::SongItem& song);
    void insertNextRequested(const arris::SongItem& song);
    void searchQueryRequested(const QString& query);

protected:
    void closeEvent(QCloseEvent* event) override;
    void done(int r) override;

private:
    class AcousticPulseWidget;

    void buildUi();
    void updateThemeStyles();
    void onSourceTabChanged(int index);
    void onPrimaryActionClicked();
    void startListening(const QString& filePath = {});
    void stopListening(bool clearStatus = false);
    void submitPcmForRecognition(const QByteArray& pcm, double durationSec, bool isFinal);
    void handleMatches(const std::vector<RecognizeMatch>& matches, const QString& error, bool isFinal);
    void clearResults();
    void populateResults(const std::vector<RecognizeMatch>& matches);
    void setStatusText(const QString& text, bool isError = false);
    void updatePrimaryButton();

    ThemeManager* m_theme = nullptr;
    ProviderManager* m_providers = nullptr;
    ArtworkCache* m_artwork = nullptr;
    AudioCapture* m_capture = nullptr;

    CaptureSource m_source = CaptureSource::SystemLoopback;
    uint64_t m_sessionGen = 0;
    bool m_matchInFlight = false;
    bool m_foundMatch = false;
    bool m_statusIsError = false;
    double m_elapsedSec = 0.0;
    QByteArray m_pendingFinalPcm;
    double m_pendingFinalSec = 0.0;

    QLabel* m_titleLabel = nullptr;
    QLabel* m_subtitleLabel = nullptr;
    ArrisSegmentedTabs* m_sourceTabs = nullptr;
    AcousticPulseWidget* m_pulseWidget = nullptr;
    QLabel* m_statusLabel = nullptr;
    ArrisButton* m_actionBtn = nullptr;

    QScrollArea* m_resultsScroll = nullptr;
    QWidget* m_resultsContainer = nullptr;
    QVBoxLayout* m_resultsLayout = nullptr;
};

} // namespace arris
