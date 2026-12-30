#include <QtTest>

#include "core/SettingsStore.hpp"
#include "providers/DesktopUpdater.hpp"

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

    void downloadCandidatesSha256AndHandoffScript() {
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

        const QString script = DesktopUpdater::buildWindowsHandoffScript(
            QStringLiteral("C:/Users/a/AppData/Local/Arris/Arris-Setup-x64.exe"), 12345);
        QVERIFY(script.contains(QStringLiteral("tasklist")));
        QVERIFY(script.contains(QStringLiteral("12345")));
        QVERIFY(script.contains(QStringLiteral("C:\\Users\\a\\AppData\\Local\\Arris\\Arris-Setup-x64.exe")));
        QVERIFY(script.contains(QStringLiteral("start \"\"")));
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
