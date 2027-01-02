#pragma once

#include "core/SettingsStore.hpp"

#include <QByteArray>
#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QSaveFile>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace arris {

struct DesktopVersion {
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool valid = false;

    static DesktopVersion parse(const QString& text);
    bool isNewerThan(const DesktopVersion& other) const noexcept;
    QString toString() const;

    bool operator==(const DesktopVersion& other) const noexcept {
        return valid == other.valid && major == other.major &&
               minor == other.minor && patch == other.patch;
    }
};

enum class LinuxDistroFamily {
    Arch,
    Debian,
    Fedora,
    Other,
};

enum class WindowsInstallMode {
    Installer,
    Portable,
};

struct DesktopUpdateAsset {
    QString name;
    QString platform; // win-setup, win-zip, win7-setup, win7-zip, linux-deb, linux-rpm
    QString url;
    QString githubUrl;
    QString sha256;
    int64_t size = 0;
};

struct DesktopUpdateInfo {
    QString tag;
    QString version;
    QString name;
    QString publishedAt;
    QString pageUrl;
    QString releaseUrl;
    QString body;
    QStringList mirrors;
    std::vector<DesktopUpdateAsset> assets;

    bool isValid() const noexcept;
    std::optional<DesktopUpdateAsset> findAsset(const QString& platform) const;
};

class DesktopUpdater : public QObject {
    Q_OBJECT

public:
    static constexpr qint64 kAutoCheckIntervalSecs = 24LL * 60LL * 60LL;
    static constexpr int kCheckTimeoutRelayMs = 10000;
    static constexpr int kCheckTimeoutGitHubMs = 12000;
    static constexpr int kDownloadStallTimeoutMs = 12000;

    DesktopUpdater(SettingsStore* settings,
                   QString currentVersion,
                   QString downloadDir,
                   QObject* parent = nullptr,
                   QNetworkAccessManager* network = nullptr);
    ~DesktopUpdater() override;

    // Pure testable helpers
    static LinuxDistroFamily detectLinuxDistroFromOsRelease(const QString& content);
    static LinuxDistroFamily detectCurrentLinuxDistro();
    static QString linuxDistroLabel(LinuxDistroFamily family);
    static QString linuxUpdateCommand(LinuxDistroFamily family,
                                      const QString& debName = {},
                                      const QString& rpmName = {});
    static WindowsInstallMode detectWindowsInstallMode(const QString& appDir);
    static QString preferredAssetPlatform(bool isWindows,
                                          bool isLegacyWin7,
                                          WindowsInstallMode winMode,
                                          LinuxDistroFamily linuxDistro);
    static QString classifyAssetPlatform(const QString& fileName);
    static QStringList defaultMirrors();
    static std::optional<DesktopUpdateInfo> parseApiDesktopLatest(const QByteArray& json);
    static std::optional<DesktopUpdateInfo> parseGitHubReleases(const QByteArray& json);
    static QStringList buildDownloadCandidates(const DesktopUpdateAsset& asset,
                                               const QStringList& mirrors);
    static bool isTrustedHttpsUrl(const QUrl& url);
    static QString sha256File(const QString& filePath);
    static bool isValidWindowsAsset(const DesktopUpdateAsset& asset);
    static bool launchWindowsInstaller(const QString& installerPath,
                                       const DesktopUpdateAsset& asset,
                                       QString* errorOut = nullptr);

    const QString& currentVersion() const noexcept { return m_currentVersion; }
    const QString& downloadDir() const noexcept { return m_downloadDir; }
    const std::optional<DesktopUpdateInfo>& availableUpdate() const noexcept { return m_latestInfo; }
    bool isChecking() const noexcept { return m_checking; }
    bool isDownloading() const noexcept { return m_downloading; }

    void checkForUpdates(bool manual);
    void startDownload(const DesktopUpdateInfo& info, const DesktopUpdateAsset& asset);
    void cancelDownload();
    void dismissVersion(const QString& version);

signals:
    void updateAvailable(const arris::DesktopUpdateInfo& info, bool manual);
    void upToDate(const QString& currentVersion);
    void checkFailed(const QString& errorMessage);
    void updateStateChanged();

    void downloadProgress(qint64 received, qint64 total, const QString& activeHost);
    void downloadFinished(const QString& filePath, const arris::DesktopUpdateAsset& asset);
    void downloadFailed(const QString& errorMessage);

private:
    void startCheckRequest(const QUrl& url, int timeoutMs, bool isRelay, uint64_t gen);
    void handleCheckSuccess(const DesktopUpdateInfo& info, bool manual);
    void finishCheckWithError(const QString& error, bool manual);

    void tryNextDownloadCandidate();
    void abortActiveDownloadReply();
    bool writeDownloadChunk(const QByteArray& data);

    SettingsStore* m_settings = nullptr;
    QString m_currentVersion;
    QString m_downloadDir;
    QNetworkAccessManager* m_nam;

    std::optional<DesktopUpdateInfo> m_latestInfo;
    bool m_checking = false;
    bool m_manualCheck = false;
    bool m_downloading = false;
    uint64_t m_checkGen = 0;
    uint64_t m_dlGen = 0;

    QPointer<QNetworkReply> m_checkReply;
    QTimer m_checkTimer;

    QPointer<QNetworkReply> m_dlReply;
    QTimer m_dlStallTimer;
    std::unique_ptr<QSaveFile> m_dlFile;
    QCryptographicHash m_dlHash{QCryptographicHash::Sha256};
    QString m_dlFinalPath;
    DesktopUpdateAsset m_dlAsset;
    QStringList m_dlCandidates;
    int m_dlCandidateIndex = 0;
    qint64 m_dlReceived = 0;
    qint64 m_dlTotal = 0;
    QString m_dlLastError;
};

} // namespace arris
