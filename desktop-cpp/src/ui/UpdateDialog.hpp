#pragma once

#include "providers/DesktopUpdater.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QWidget>

#include <optional>

namespace arris {

class UpdateDialog : public QDialog {
    Q_OBJECT

public:
    struct PlatformOverride {
        bool isWindows = false;
        bool isLegacyWin7 = false;
        WindowsInstallMode winMode = WindowsInstallMode::Installer;
        LinuxDistroFamily linuxDistro = LinuxDistroFamily::Arch;
    };

    UpdateDialog(DesktopUpdater* updater,
                 const DesktopUpdateInfo& info,
                 ThemeManager* theme,
                 std::optional<PlatformOverride> platformOverride = std::nullopt,
                 QWidget* parent = nullptr);

signals:
    void quitForUpdateRequested();
    void dismissRequested(const QString& version);

private:
    void buildUi();
    void updateThemeStyles();
    void onPrimaryClicked();
    void onDownloadProgress(qint64 received, qint64 total, const QString& host);
    void onDownloadFinished(const QString& filePath, const DesktopUpdateAsset& asset);
    void onDownloadFailed(const QString& errorMessage);

    static QString formatSize(int64_t bytes);

    DesktopUpdater* m_updater = nullptr;
    DesktopUpdateInfo m_info;
    ThemeManager* m_theme = nullptr;

    bool m_isWindows = false;
    bool m_isLegacyWin7 = false;
    WindowsInstallMode m_winMode = WindowsInstallMode::Portable;
    LinuxDistroFamily m_linuxDistro = LinuxDistroFamily::Other;
    std::optional<DesktopUpdateAsset> m_targetAsset;
    QString m_downloadedFilePath;
    bool m_downloading = false;

    ArrisSurface* m_headerCard = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_metaLabel = nullptr;
    QLabel* m_badgeLabel = nullptr;
    QLabel* m_notesHeader = nullptr;
    QPlainTextEdit* m_notesView = nullptr;

    QWidget* m_linuxSection = nullptr;
    QLabel* m_linuxHintLabel = nullptr;
    QLineEdit* m_cmdEdit = nullptr;

    QWidget* m_winSection = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_statusLabel = nullptr;

    ArrisButton* m_primaryBtn = nullptr;
    ArrisButton* m_secondaryBtn = nullptr;
    ArrisButton* m_dismissBtn = nullptr;
    ArrisButton* m_laterBtn = nullptr;
};

} // namespace arris
