#include <QtTest>

#include "core/SettingsStore.hpp"
#include "providers/DesktopUpdater.hpp"
#include "UpdaterNetwork.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>

using namespace arris;

class DesktopUpdaterTest : public QObject {
    Q_OBJECT

private slots:
    void versionParseAndCompare() {
        const auto v100 = DesktopVersion::parse(QStringLiteral("1.0.0"));
        const auto v101 = DesktopVersion::parse(QStringLiteral("desktop-v1.0.1"));
        const auto v110 = DesktopVersion::parse(QStringLiteral("v1.1"));
        const auto vLeg = DesktopVersion::parse(QStringLiteral("v1.0.1 · Legacy · Windows 7 SP1 x64"));
        const auto bad = DesktopVersion::parse(QStringLiteral("not-a-version"));

        QVERIFY(v100.valid);
        QVERIFY(v101.valid);
        QVERIFY(v110.valid);
        QVERIFY(vLeg.valid);
        QVERIFY(!bad.valid);

        QCOMPARE(v100.toString(), QStringLiteral("1.0.0"));
        QCOMPARE(v101.toString(), QStringLiteral("1.0.1"));
        QCOMPARE(v110.toString(), QStringLiteral("1.1.0"));
        QCOMPARE(vLeg, v101);

        QVERIFY(v101.isNewerThan(v100));
        QVERIFY(!v100.isNewerThan(v101));
        QVERIFY(!v101.isNewerThan(v101));
        QVERIFY(v110.isNewerThan(v101));
        QVERIFY(!bad.isNewerThan(v100));
    }

    void parseApiDesktopLatestJson() {
        const QByteArray json = QJsonDocument(QJsonObject{
            {QStringLiteral("tag"), QStringLiteral("desktop-v1.0.1")},
            {QStringLiteral("version"), QStringLiteral("1.0.1")},
            {QStringLiteral("name"), QStringLiteral("Arris Desktop 1.0.1")},
            {QStringLiteral("publishedAt"), QStringLiteral("2026-12-31T00:00:00Z")},
            {QStringLiteral("pageUrl"), QStringLiteral("https://arris.de5.net/#download")},
            {QStringLiteral("releaseUrl"), QStringLiteral("https://github.com/yaxiaiyuting/Arris/releases/tag/desktop-v1.0.1")},
            {QStringLiteral("body"), QStringLiteral("In-app updater")},
            {QStringLiteral("mirrors"), QJsonArray{
                QStringLiteral("https://github.chenc.dev/"),
                QStringLiteral("http://insecure.example/"),
            }},
            {QStringLiteral("assets"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("Arris-Setup-x64.exe")},
                    {QStringLiteral("platform"), QStringLiteral("win-setup")},
                    {QStringLiteral("size"), 1024},
                    {QStringLiteral("sha256"), QString(64, QLatin1Char('A'))},
                    {QStringLiteral("url"), QStringLiteral("https://arris.de5.net/get/Arris-Setup-x64.exe?tag=desktop-v1.0.1")},
                    {QStringLiteral("githubUrl"), QStringLiteral("https://github.com/yaxiaiyuting/Arris/releases/download/desktop-v1.0.1/Arris-Setup-x64.exe")},
                }
            }},
        }).toJson();

        const auto parsed = DesktopUpdater::parseApiDesktopLatest(json);
        QVERIFY(parsed.has_value());
        QCOMPARE(parsed->tag, QStringLiteral("desktop-v1.0.1"));
        QCOMPARE(parsed->version, QStringLiteral("1.0.1"));
        QCOMPARE(parsed->mirrors.size(), 1); // insecure http mirror filtered out
        QCOMPARE(parsed->mirrors.first(), QStringLiteral("https://github.chenc.dev/"));

        const auto winSetup = parsed->findAsset(QStringLiteral("win-setup"));
        QVERIFY(winSetup.has_value());
        QCOMPARE(winSetup->size, int64_t{1024});
        QCOMPARE(winSetup->sha256, QString(64, QLatin1Char('a')));
    }

    void parseGitHubReleasesExtractsSha256TableAndLines() {
        const QString sha1(64, QLatin1Char('1'));
        const QString sha2(64, QLatin1Char('2'));
        const QString body = QStringLiteral(
            "| File | Size | SHA-256 |\n"
            "| `Arris-Setup-x64.exe` | 98 MB | `%1` |\n"
            "%2  arris-desktop_1.0.1-1_amd64.deb\n").arg(sha1, sha2);

        QJsonObject a1{
            {QStringLiteral("name"), QStringLiteral("Arris-Setup-x64.exe")},
            {QStringLiteral("size"), 5000},
            {QStringLiteral("browser_download_url"), QStringLiteral("https://github.com/yaxiaiyuting/Arris/releases/download/desktop-v1.0.1/Arris-Setup-x64.exe")}
        };
        QJsonObject a2{
            {QStringLiteral("name"), QStringLiteral("arris-desktop_1.0.1-1_amd64.deb")},
            {QStringLiteral("size"), 1200},
            {QStringLiteral("browser_download_url"), QStringLiteral("https://github.com/yaxiaiyuting/Arris/releases/download/desktop-v1.0.1/arris-desktop_1.0.1-1_amd64.deb")}
        };
        QJsonObject relAndroid{
            {QStringLiteral("tag_name"), QStringLiteral("v4.2.2-gpl")},
            {QStringLiteral("draft"), false},
            {QStringLiteral("prerelease"), false},
            {QStringLiteral("assets"), QJsonArray{}}
        };
        QJsonObject relDesktop{
            {QStringLiteral("tag_name"), QStringLiteral("desktop-v1.0.1")},
            {QStringLiteral("name"), QStringLiteral("Arris Desktop 1.0.1")},
            {QStringLiteral("draft"), false},
            {QStringLiteral("prerelease"), false},
            {QStringLiteral("body"), body},
            {QStringLiteral("assets"), QJsonArray{a1, a2}}
        };

        const QByteArray payload = QJsonDocument(QJsonArray{relAndroid, relDesktop}).toJson();
        const auto parsed = DesktopUpdater::parseGitHubReleases(payload);
        QVERIFY(parsed.has_value());
        QCOMPARE(parsed->version, QStringLiteral("1.0.1"));
        QCOMPARE(parsed->findAsset(QStringLiteral("win-setup"))->sha256, sha1);
        QCOMPARE(parsed->findAsset(QStringLiteral("linux-deb"))->sha256, sha2);
    }

    void distroDetectionAndCommands() {
        QCOMPARE(DesktopUpdater::detectLinuxDistroFromOsRelease(QStringLiteral("ID=cachyos\nID_LIKE=arch\n")),
                 LinuxDistroFamily::Arch);
        QCOMPARE(DesktopUpdater::detectLinuxDistroFromOsRelease(QStringLiteral("ID=ubuntu\nID_LIKE=\"debian\"\n")),
                 LinuxDistroFamily::Debian);
        QCOMPARE(DesktopUpdater::detectLinuxDistroFromOsRelease(QStringLiteral("ID=fedora\n")),
                 LinuxDistroFamily::Fedora);
        QCOMPARE(DesktopUpdater::detectLinuxDistroFromOsRelease(QStringLiteral("ID=alpine\n")),
                 LinuxDistroFamily::Other);

        QVERIFY(DesktopUpdater::linuxUpdateCommand(LinuxDistroFamily::Arch).contains(QStringLiteral("makepkg -sfi")));
        QCOMPARE(DesktopUpdater::linuxUpdateCommand(LinuxDistroFamily::Debian, QStringLiteral("a.deb")),
                 QStringLiteral("sudo apt install ./a.deb"));
        QCOMPARE(DesktopUpdater::linuxUpdateCommand(LinuxDistroFamily::Fedora, {}, QStringLiteral("b.rpm")),
                 QStringLiteral("sudo dnf install ./b.rpm"));
    }

    void windowsInstallModeAndPreferredAsset() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QCOMPARE(DesktopUpdater::detectWindowsInstallMode(tmp.path()), WindowsInstallMode::Portable);

        QFile u(tmp.path() + QStringLiteral("/Uninstall.exe"));
        QVERIFY(u.open(QIODevice::WriteOnly));
        u.close();
        QCOMPARE(DesktopUpdater::detectWindowsInstallMode(tmp.path()), WindowsInstallMode::Installer);

        QCOMPARE(DesktopUpdater::preferredAssetPlatform(true, false, WindowsInstallMode::Installer, LinuxDistroFamily::Other),
                 QStringLiteral("win-setup"));
        QCOMPARE(DesktopUpdater::preferredAssetPlatform(true, false, WindowsInstallMode::Portable, LinuxDistroFamily::Other),
                 QStringLiteral("win-zip"));
        QCOMPARE(DesktopUpdater::preferredAssetPlatform(true, true, WindowsInstallMode::Installer, LinuxDistroFamily::Other),
                 QStringLiteral("win7-setup"));
        QCOMPARE(DesktopUpdater::preferredAssetPlatform(true, true, WindowsInstallMode::Portable, LinuxDistroFamily::Other),
                 QStringLiteral("win7-zip"));
        QCOMPARE(DesktopUpdater::preferredAssetPlatform(false, false, WindowsInstallMode::Portable, LinuxDistroFamily::Debian),
                 QStringLiteral("linux-deb"));
        QCOMPARE(DesktopUpdater::preferredAssetPlatform(false, false, WindowsInstallMode::Portable, LinuxDistroFamily::Fedora),
                 QStringLiteral("linux-rpm"));
        QVERIFY(DesktopUpdater::preferredAssetPlatform(false, false, WindowsInstallMode::Portable, LinuxDistroFamily::Arch).isEmpty());
    }

    void downloadCandidatesAndSha256() {
        DesktopUpdateAsset asset;
        asset.name = QStringLiteral("Arris-Setup-x64.exe");
        asset.url = QStringLiteral("https://arris.de5.net/get/Arris-Setup-x64.exe?tag=desktop-v1.0.1");
        asset.githubUrl = QStringLiteral("https://github.com/yaxiaiyuting/Arris/releases/download/desktop-v1.0.1/Arris-Setup-x64.exe");

        const QStringList candidates = DesktopUpdater::buildDownloadCandidates(
            asset, {QStringLiteral("https://github.chenc.dev/"), QStringLiteral("https://github.chenc.dev")});
        QCOMPARE(candidates.size(), 3);
        QCOMPARE(candidates[0], QStringLiteral("https://github.chenc.dev/") + asset.githubUrl);
        QCOMPARE(candidates[1], asset.url);
        QCOMPARE(candidates[2], asset.githubUrl);

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString fp = tmp.path() + QStringLiteral("/sample.bin");
        const QByteArray data("arris-desktop-update-test");
        QFile f(fp);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
        f.close();
        const QString expected = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
        QCOMPARE(DesktopUpdater::sha256File(fp), expected);

        asset.platform = QStringLiteral("win-setup");
        asset.size = data.size();
        asset.sha256 = expected;
        QVERIFY(DesktopUpdater::isValidWindowsAsset(asset));
        QString error;
        QVERIFY(!DesktopUpdater::launchWindowsInstaller(fp, asset, &error));
        QVERIFY(!error.isEmpty());
    }

    void windowsAssetValidationAndGithubDigest() {
        for (const auto& name : {"Arris-Setup-x64.exe", "Arris-Windows-x64.zip",
                                 "Arris-Legacy-Win7-Setup-x64.exe", "Arris-Legacy-Win7-x64.zip"}) {
            const auto asset = test::updateAsset(QString::fromLatin1(name), "content");
            QVERIFY(DesktopUpdater::isValidWindowsAsset(asset));
            auto invalid = asset;
            invalid.name.prepend(QStringLiteral("../"));
            QVERIFY(!DesktopUpdater::isValidWindowsAsset(invalid));
            invalid = asset;
            invalid.size = 0;
            QVERIFY(!DesktopUpdater::isValidWindowsAsset(invalid));
            invalid = asset;
            invalid.platform = asset.platform == "win-zip" ? "win7-zip" : "win-zip";
            QVERIFY(!DesktopUpdater::isValidWindowsAsset(invalid));
            invalid = asset;
            invalid.sha256.clear();
            QVERIFY(!DesktopUpdater::isValidWindowsAsset(invalid));
            invalid.sha256 = QString(64, u'z');
            QVERIFY(!DesktopUpdater::isValidWindowsAsset(invalid));
        }
        const auto asset = test::updateAsset(QStringLiteral("Arris-Legacy-Win7-Setup-x64.exe"), "content");
        const QJsonObject file{{"name", asset.name}, {"size", 7}, {"digest", "sha256:" + asset.sha256}};
        const QJsonObject release{{"tag_name", "desktop-v1.0.1"}, {"assets", QJsonArray{file}}};
        const auto info = DesktopUpdater::parseGitHubReleases(QJsonDocument(QJsonArray{release}).toJson());
        QVERIFY(info && info->findAsset(asset.platform));
        QCOMPARE(info->findAsset(asset.platform)->sha256, asset.sha256);
    }

    void manualClickDuringStartupCheckSurvivesFallback() {
        QTemporaryDir tmp;
        SettingsStore settings(tmp.filePath("prefs.json"));
        settings.update([](AppSettings& s) { s.relayBaseUrl = "https://together.example"; });
        test::UpdaterNetwork network;
        network.responses.enqueue({"not available", 503});
        network.responses.enqueue({R"([{"tag_name":"desktop-v1.0.1"}])"});
        DesktopUpdater updater(&settings, "1.0.1", tmp.path(), nullptr, &network);
        QSignalSpy done(&updater, &DesktopUpdater::upToDate);
        updater.checkForUpdates(false);
        updater.checkForUpdates(true);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(network.requests.size(), 2);
        QCOMPARE(network.requests.first(), QUrl("https://arris.de5.net/api/desktop/latest"));
        QCOMPARE(network.requests.last().host(), "api.github.com");
        updater.checkForUpdates(false);
        QVERIFY(!updater.isChecking());
    }

    void downloadRetriesCorruptMirrorsAndCommitsOnlyVerifiedBytes() {
        QTemporaryDir tmp;
        test::UpdaterNetwork network;
        DesktopUpdater updater(nullptr, "1.0.0", tmp.path(), nullptr, &network);
        const auto asset = test::updateAsset("Arris-Windows-x64.zip", "valid");
        DesktopUpdateInfo info;
        info.mirrors = {"https://first.example", "https://second.example"};
        network.responses.enqueue({"too large"});
        network.responses.enqueue({"sh"});
        network.responses.enqueue({"wrong"});
        network.responses.enqueue({"valid"});
        QSignalSpy done(&updater, &DesktopUpdater::downloadFinished);
        QSignalSpy failed(&updater, &DesktopUpdater::downloadFailed);
        updater.startDownload(info, asset);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(failed.size(), 0);
        QCOMPARE(network.requests.size(), 4);
        QCOMPARE(network.requests.last().host(), "github.com");
        QCOMPARE(DesktopUpdater::sha256File(tmp.filePath(asset.name)), asset.sha256);
        QVERIFY(!updater.isDownloading());
    }

    void downloadRejectsMissingDigestAndPreservesOldFileOnFailureOrCancel() {
        QTemporaryDir tmp;
        test::UpdaterNetwork network;
        DesktopUpdater updater(nullptr, "1.0.0", tmp.path(), nullptr, &network);
        auto asset = test::updateAsset("Arris-Setup-x64.exe", "valid");
        asset.githubUrl.clear();
        QFile old(tmp.filePath(asset.name));
        QVERIFY(old.open(QIODevice::WriteOnly));
        QCOMPARE(old.write("old"), 3);
        old.close();
        QSignalSpy done(&updater, &DesktopUpdater::downloadFinished);
        QSignalSpy failed(&updater, &DesktopUpdater::downloadFailed);
        auto missing = asset;
        missing.sha256.clear();
        updater.startDownload({}, missing);
        QCOMPARE(failed.size(), 1);
        QVERIFY(network.requests.isEmpty());
        network.responses.enqueue({"wrong"});
        updater.startDownload({}, asset);
        QTRY_COMPARE(failed.size(), 2);
        QVERIFY(failed.last().first().toString().contains("SHA-256"));
        QSignalSpy chunks(&updater, &DesktopUpdater::downloadProgress);
        network.responses.enqueue({"va", 200, true});
        updater.startDownload({}, asset);
        QTRY_COMPARE(chunks.size(), 2);
        updater.cancelDownload();
        QVERIFY(!updater.isDownloading());
        QCOMPARE(done.size(), 0);
        QCOMPARE(failed.size(), 2);
        QCOMPARE(QDir(tmp.path()).entryList(QDir::Files | QDir::Hidden), QStringList{asset.name});
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("old"));
    }

    void settingsStorePersistsUpdateFields() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        SettingsStore store(tmp.path() + QStringLiteral("/settings.json"));
        store.update([](AppSettings& s) {
            s.autoCheckUpdates = false;
            s.lastUpdateCheckAt = 1798600000;
            s.dismissedUpdateVersion = QStringLiteral("1.0.2");
        });

        SettingsStore loaded(tmp.path() + QStringLiteral("/settings.json"));
        QVERIFY(loaded.load());
        QCOMPARE(loaded.settings().autoCheckUpdates, false);
        QCOMPARE(loaded.settings().lastUpdateCheckAt, int64_t{1798600000});
        QCOMPARE(loaded.settings().dismissedUpdateVersion, QStringLiteral("1.0.2"));
    }
};

QTEST_MAIN(DesktopUpdaterTest)
#include "test_desktop_updater.moc"
