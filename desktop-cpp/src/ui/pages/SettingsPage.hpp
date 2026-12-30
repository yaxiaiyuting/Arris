#pragma once

#include "core/Models.hpp"
#include "core/SettingsStore.hpp"
#include "providers/ArtworkCache.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "providers/ProviderTypes.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QScrollArea>
#include <QSlider>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <array>
#include <unordered_map>
#include <vector>

namespace arris {

// ---------------------------------------------------------------------------
// SettingsGroup — mirrors mobile v4.2.0 primary hub + secondary menus
// ---------------------------------------------------------------------------
enum class SettingsGroup : int {
    Hub = 0,
    Account = 1,
    Appearance = 2,
    Playback = 3,
    Lyrics = 4,
    DesktopLyrics = 5,
    Storage = 6,
    About = 7,
};

// ---------------------------------------------------------------------------
// QrLoginDialog — modal QR code login dialog powered by QrCodeWidget
// ---------------------------------------------------------------------------
class QrLoginDialog : public QDialog {
    Q_OBJECT
public:
    explicit QrLoginDialog(MusicSource source,
                           ThemeManager* theme,
                           QWidget* parent = nullptr);

    MusicSource source() const noexcept { return m_source; }
    void updateSession(const QrSession& session);

signals:
    void refreshRequested(arris::MusicSource source);
    void cookieLoginRequested(arris::MusicSource source);

private:
    static QString sourceTitle(MusicSource s);

    MusicSource m_source = MusicSource::Netease;
    ThemeManager* m_theme = nullptr;
    QrCodeWidget* m_qrWidget = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_hintLabel = nullptr;
    ArrisButton* m_refreshBtn = nullptr;
};

// ---------------------------------------------------------------------------
// AccentSwatchButton — clickable circular accent preset swatch
// ---------------------------------------------------------------------------
class AccentSwatchButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit AccentSwatchButton(const QString& label,
                                const QColor& color,
                                ThemeManager* theme,
                                QWidget* parent = nullptr);

    void setSelected(bool selected);
    void setSwatchColor(const QColor& color);
    QSize sizeHint() const override { return {58, 66}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    QString m_label;
    QColor m_color;
    ThemeManager* m_theme = nullptr;
    bool m_selected = false;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// SettingsPage — Arris "我的" hub + 7 grouped secondary settings pages
// ---------------------------------------------------------------------------
class SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(ThemeManager* theme,
                          SettingsStore* settingsStore = nullptr,
                          OfflineAudioCache* offlineCache = nullptr,
                          ArtworkCache* artworkCache = nullptr,
                          QWidget* parent = nullptr);

    void refresh();
    void setAccountProfile(const AccountProfile& profile);
    void updateQrSession(const QrSession& session);
    void closeQrDialog();
    void setUpdateStatus(const QString& subtitle,
                         const QString& trailingText,
                         bool hasUpdate = false,
                         const QString& latestVersion = {});

    void openGroup(SettingsGroup group);
    void goBack();
    bool isInSubPage() const noexcept { return m_currentGroup != SettingsGroup::Hub; }
    SettingsGroup currentGroup() const noexcept { return m_currentGroup; }

signals:
    void qrLoginRequested(arris::MusicSource source);
    void qrCancelRequested(arris::MusicSource source);
    void cookieImportRequested(arris::MusicSource source, const QString& cookie);
    void logoutRequested(arris::MusicSource source);
    void qualityChanged(const QString& level);
    void desktopLyricsSettingsChanged();
    void resetDesktopLyricsPositionRequested();
    void openEqualizerRequested();
    void openOfflineManagerRequested();
    void localDirsChanged(const QStringList& dirs);
    void scanLocalRequested();
    void offlineCacheLimitChanged(int limitMb);
    void offlineCacheCleared();
    void artworkCacheCleared();
    void checkUpdateRequested();

private:
    struct AccountRowUi {
        MusicSource source = MusicSource::Netease;
        QLabel* nameLabel = nullptr;
        QLabel* statusLabel = nullptr;
        ArrisButton* qrBtn = nullptr;
        ArrisButton* cookieBtn = nullptr;
        ArrisButton* logoutBtn = nullptr;
    };

    void buildUi();
    QWidget* makeScrollPage(QVBoxLayout** outContentLayout);
    QVBoxLayout* makeSubPageShell(QWidget* pageHost,
                                  QVBoxLayout* outerLayout,
                                  const QString& title,
                                  const QString& subtitle);
    QWidget* makeRowDivider(QWidget* parent, int leftInset = 16) const;

    QWidget* buildHubPage();
    QWidget* buildAccountPage();
    QWidget* buildAppearancePage();
    QWidget* buildPlaybackPage();
    QWidget* buildLyricsPage();
    QWidget* buildDesktopLyricsPage();
    QWidget* buildStoragePage();
    QWidget* buildAboutPage();

    void updateThemeStyles();
    void syncFromSettings();
    void updateAccountSummary();
    void updateHubSubtitles();
    void rebuildLocalDirsList();
    void updateStorageStats();
    void openQrDialogFor(MusicSource source);
    void openCookieImportDialog(MusicSource source);
    void onLogoutClicked(MusicSource source);
    void onAddLocalDir();
    void onClearOfflineCache();
    void onClearArtworkCache();
    void updateSwatchColors();

    static QString sourceLabel(MusicSource s);
    static QString formatBytes(int64_t bytes);
    static void clearLayout(QLayout* layout);

    ThemeManager* m_theme = nullptr;
    SettingsStore* m_settingsStore = nullptr;
    OfflineAudioCache* m_offlineCache = nullptr;
    ArtworkCache* m_artworkCache = nullptr;

    std::unordered_map<int, AccountProfile> m_profiles;
    QrLoginDialog* m_qrDialog = nullptr;
    SettingsGroup m_currentGroup = SettingsGroup::Hub;
    bool m_syncing = false;

    QStackedWidget* m_stack = nullptr;
    std::vector<QScrollArea*> m_scrollAreas;

    // Hub
    ArrisMasthead* m_masthead = nullptr;
    QLabel* m_heroTitle = nullptr;
    QLabel* m_heroSummary = nullptr;
    ArrisVectorIcon* m_heroArrow = nullptr;
    ArrisSettingsNavRow* m_navAppearance = nullptr;
    ArrisSettingsNavRow* m_navPlayback = nullptr;
    ArrisSettingsNavRow* m_navLyrics = nullptr;
    ArrisSettingsNavRow* m_navDesktopLyrics = nullptr;
    ArrisSettingsNavRow* m_navStorage = nullptr;
    ArrisSettingsNavRow* m_navAbout = nullptr;

    // Account sub-page
    std::array<AccountRowUi, 3> m_accountRows{};

    // Appearance sub-page
    ArrisSegmentedTabs* m_themeModeTabs = nullptr;
    std::array<AccentSwatchButton*, 6> m_accentSwatches{};
    ArrisSegmentedTabs* m_accentSourceTabs = nullptr;

    // Playback sub-page
    QComboBox* m_qualityCombo = nullptr;
    ArrisSwitchRow* m_gaplessRow = nullptr;
    ArrisSwitchRow* m_vipTrialRow = nullptr;
    ArrisSwitchRow* m_biliRow = nullptr;
    ArrisSwitchRow* m_bypassProxyRow = nullptr;
    ArrisSwitchRow* m_crossSourceRow = nullptr;
    ArrisActionRow* m_eqRow = nullptr;

    // Lyrics sub-page
    ArrisSwitchRow* m_transRow = nullptr;
    ArrisSwitchRow* m_romanRow = nullptr;
    ArrisSwitchRow* m_ttmlRow = nullptr;
    ArrisSwitchRow* m_ttmlFirstRow = nullptr;
    QComboBox* m_wordAnimCombo = nullptr;
    QSlider* m_fontScaleSlider = nullptr;
    QLabel* m_fontScaleValueLabel = nullptr;

    // Desktop lyrics sub-page
    ArrisSwitchRow* m_desktopLyricsEnabledRow = nullptr;
    ArrisSwitchRow* m_desktopLyricsLockedRow = nullptr;
    ArrisSwitchRow* m_desktopLyricsTransRow = nullptr;
    QSlider* m_desktopLyricsFontSlider = nullptr;
    QLabel* m_desktopLyricsFontValueLabel = nullptr;

    // Storage sub-page
    QWidget* m_localDirsHost = nullptr;
    QVBoxLayout* m_localDirsLayout = nullptr;
    QProgressBar* m_storageProgress = nullptr;
    QLabel* m_storageTotalLabel = nullptr;
    ArrisCacheUsageLine* m_offlineUsageLine = nullptr;
    ArrisCacheUsageLine* m_artworkUsageLine = nullptr;
    QComboBox* m_cacheLimitCombo = nullptr;

    // About sub-page
    QLabel* m_aboutTitleLabel = nullptr;
    ArrisActionRow* m_checkUpdateRow = nullptr;
    ArrisSwitchRow* m_autoCheckUpdateRow = nullptr;
    bool m_hasUpdateAvailable = false;
    QString m_availableUpdateVersion;

    // Dynamic themed labels
    std::vector<QLabel*> m_subPageTitles;
    std::vector<QLabel*> m_subPageSubtitles;
    std::vector<QLabel*> m_rowTitles;
    std::vector<QLabel*> m_rowSubtitles;
};

} // namespace arris
