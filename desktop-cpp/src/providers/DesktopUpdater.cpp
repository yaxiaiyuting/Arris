#include "providers/DesktopUpdater.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <unordered_map>

namespace arris {

namespace {

constexpr const char* kDefaultPageUrl = "https://arris.de5.net/#download";
constexpr const char* kGitHubReleasesApi = "https://api.github.com/repos/yaxiaiyuting/Arris/releases?per_page=20";
constexpr const char* kUserAgent = "Arris-Desktop";
constexpr qint64 kHashChunkBytes = 256 * 1024;

QString unquoteValue(QString v) {
    v = v.trimmed();
    if (v.size() >= 2 &&
        ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
        v = v.mid(1, v.size() - 2);
    }
    return v.trimmed();
}

std::unordered_map<QString, QString> parseSha256FromBody(const QString& body) {
    std::unordered_map<QString, QString> map;
    if (body.isEmpty()) return map;

    // Pattern 1: Markdown table row: | `filename` | ... | `64hex` |
    static const QRegularExpression kTableRe(
        QStringLiteral(R"(\|\s*`?([A-Za-z0-9._-]+\.(?:exe|zip|deb|rpm))`?\s*\|[^\n]*?\b([0-9a-fA-F]{64})\b)"));
    auto it1 = kTableRe.globalMatch(body);
    while (it1.hasNext()) {
        const auto m = it1.next();
        map[m.captured(1)] = m.captured(2).toLower();
    }

    // Pattern 2: sha256sum lines: <64hex>  [*]?filename
    static const QRegularExpression kSumRe(
        QStringLiteral(R"(\b([0-9a-fA-F]{64})\s+\*?([A-Za-z0-9._-]+\.(?:exe|zip|deb|rpm))\b)"));
    auto it2 = kSumRe.globalMatch(body);
    while (it2.hasNext()) {
        const auto m = it2.next();
        const QString name = m.captured(2);
        if (map.find(name) == map.end()) {
            map[name] = m.captured(1).toLower();
        }
    }
    return map;
}

QString normalizeMirrorPrefix(QString prefix) {
    prefix = prefix.trimmed();
    if (prefix.isEmpty()) return {};
    if (!prefix.endsWith('/')) prefix.append('/');
    return prefix;
}

} // namespace

// ---------------------------------------------------------------------------
// DesktopVersion
// ---------------------------------------------------------------------------
DesktopVersion DesktopVersion::parse(const QString& text) {
    QString s = text.trimmed();
    if (s.startsWith(QStringLiteral("desktop-"), Qt::CaseInsensitive)) {
        s = s.mid(8);
    }
    if (s.startsWith('v', Qt::CaseInsensitive)) {
        s = s.mid(1);
    }
    // Strip build metadata / suffixes like "-gpl", "-alpha", " · Legacy ..."
    const int spaceIdx = s.indexOf(' ');
    if (spaceIdx >= 0) s = s.left(spaceIdx);
    const int dashIdx = s.indexOf('-');
    if (dashIdx >= 0) s = s.left(dashIdx);
    const int plusIdx = s.indexOf('+');
    if (plusIdx >= 0) s = s.left(plusIdx);

    const QStringList parts = s.split('.');
    if (parts.size() < 2 || parts.size() > 3) {
        return {};
    }
    bool ok0 = false, ok1 = false, ok2 = true;
    const int maj = parts[0].toInt(&ok0);
    const int min = parts[1].toInt(&ok1);
    const int pat = parts.size() == 3 ? parts[2].toInt(&ok2) : 0;
    if (!ok0 || !ok1 || !ok2 || maj < 0 || min < 0 || pat < 0) {
        return {};
    }
    return DesktopVersion{maj, min, pat, true};
}

bool DesktopVersion::isNewerThan(const DesktopVersion& other) const noexcept {
    if (!valid || !other.valid) return false;
    if (major != other.major) return major > other.major;
    if (minor != other.minor) return minor > other.minor;
    return patch > other.patch;
}

QString DesktopVersion::toString() const {
    if (!valid) return {};
    return QStringLiteral("%1.%2.%3").arg(major).arg(minor).arg(patch);
}

// ---------------------------------------------------------------------------
// DesktopUpdateInfo
// ---------------------------------------------------------------------------
bool DesktopUpdateInfo::isValid() const noexcept {
    return DesktopVersion::parse(version).valid;
}

std::optional<DesktopUpdateAsset> DesktopUpdateInfo::findAsset(const QString& platform) const {
    if (platform.isEmpty()) return std::nullopt;
    for (const auto& a : assets) {
        if (a.platform.compare(platform, Qt::CaseInsensitive) == 0) {
            return a;
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// DesktopUpdater — static helpers
// ---------------------------------------------------------------------------
LinuxDistroFamily DesktopUpdater::detectLinuxDistroFromOsRelease(const QString& content) {
    QString id;
    QString idLike;
    const QStringList lines = content.split('\n');
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(QStringLiteral("ID="))) {
            id = unquoteValue(line.mid(3)).toLower();
        } else if (line.startsWith(QStringLiteral("ID_LIKE="))) {
            idLike = unquoteValue(line.mid(8)).toLower();
        }
    }
    const QString tokens = QStringLiteral(" ") + id + QStringLiteral(" ") + idLike + QStringLiteral(" ");
    auto hasAny = [&tokens](std::initializer_list<const char*> keys) {
        for (const char* k : keys) {
            if (tokens.contains(QStringLiteral(" ") + QLatin1String(k) + QStringLiteral(" "))) {
                return true;
            }
        }
        return false;
    };
    if (hasAny({"arch", "manjaro", "cachyos", "endeavouros", "garuda", "artix"})) {
        return LinuxDistroFamily::Arch;
    }
    if (hasAny({"debian", "ubuntu", "linuxmint", "mint", "pop", "kali", "elementary", "zorin"})) {
        return LinuxDistroFamily::Debian;
    }
    if (hasAny({"fedora", "rhel", "centos", "rocky", "almalinux", "opensuse", "opensuse-tumbleweed", "opensuse-leap", "suse"})) {
        return LinuxDistroFamily::Fedora;
    }
    return LinuxDistroFamily::Other;
}

LinuxDistroFamily DesktopUpdater::detectCurrentLinuxDistro() {
#ifdef Q_OS_LINUX
    QFile f(QStringLiteral("/etc/os-release"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return detectLinuxDistroFromOsRelease(QString::fromUtf8(f.readAll()));
    }
#endif
    return LinuxDistroFamily::Other;
}

QString DesktopUpdater::linuxDistroLabel(LinuxDistroFamily family) {
    switch (family) {
        case LinuxDistroFamily::Arch:   return QStringLiteral("Arch / Manjaro");
        case LinuxDistroFamily::Debian: return QStringLiteral("Debian / Ubuntu");
        case LinuxDistroFamily::Fedora: return QStringLiteral("Fedora / RPM");
        case LinuxDistroFamily::Other:  return QStringLiteral("Linux");
    }
    return QStringLiteral("Linux");
}

QString DesktopUpdater::linuxUpdateCommand(LinuxDistroFamily family,
                                           const QString& debName,
                                           const QString& rpmName) {
    switch (family) {
        case LinuxDistroFamily::Arch:
            return QStringLiteral(
                "if [ -d Arris/.git ]; then git -C Arris checkout -- desktop-cpp/packaging/arch/PKGBUILD "
                "&& git -C Arris pull --ff-only; else git clone https://github.com/yaxiaiyuting/Arris.git; fi "
                "&& (cd Arris/desktop-cpp/packaging/arch && makepkg -sfi)");
        case LinuxDistroFamily::Debian: {
            const QString file = debName.trimmed().isEmpty()
                ? QStringLiteral("arris-desktop_1.0.1-1_amd64.deb")
                : debName.trimmed();
            return QStringLiteral("sudo apt install ./%1").arg(file);
        }
        case LinuxDistroFamily::Fedora: {
            const QString file = rpmName.trimmed().isEmpty()
                ? QStringLiteral("arris-desktop-1.0.1-1.x86_64.rpm")
                : rpmName.trimmed();
            return QStringLiteral("sudo dnf install ./%1").arg(file);
        }
        case LinuxDistroFamily::Other:
            return QString::fromLatin1(kDefaultPageUrl);
    }
    return QString::fromLatin1(kDefaultPageUrl);
}

WindowsInstallMode DesktopUpdater::detectWindowsInstallMode(const QString& appDir) {
    if (appDir.trimmed().isEmpty()) return WindowsInstallMode::Portable;
    const QString uninstaller = QDir(appDir).filePath(QStringLiteral("Uninstall.exe"));
    return QFileInfo::exists(uninstaller) ? WindowsInstallMode::Installer
                                          : WindowsInstallMode::Portable;
}

QString DesktopUpdater::preferredAssetPlatform(bool isWindows,
                                                 bool isLegacyWin7,
                                                 WindowsInstallMode winMode,
                                                 LinuxDistroFamily linuxDistro) {
    if (isWindows) {
        if (isLegacyWin7) {
            return winMode == WindowsInstallMode::Installer
                ? QStringLiteral("win7-setup")
                : QStringLiteral("win7-zip");
        }
        return winMode == WindowsInstallMode::Installer
            ? QStringLiteral("win-setup")
            : QStringLiteral("win-zip");
    }
    switch (linuxDistro) {
        case LinuxDistroFamily::Debian: return QStringLiteral("linux-deb");
        case LinuxDistroFamily::Fedora: return QStringLiteral("linux-rpm");
        case LinuxDistroFamily::Arch:
        case LinuxDistroFamily::Other:
            return {};
    }
    return {};
}

QString DesktopUpdater::classifyAssetPlatform(const QString& fileName) {
    static const QRegularExpression kWin7Setup(QStringLiteral("Legacy-Win7-Setup-x64\\.exe$"),
                                               QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kWin7Zip(QStringLiteral("Legacy-Win7-x64\\.zip$"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kWinSetup(QStringLiteral("Setup-x64\\.exe$"),
                                              QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kWinZip(QStringLiteral("Windows-x64\\.zip$"),
                                            QRegularExpression::CaseInsensitiveOption);
    if (kWin7Setup.match(fileName).hasMatch()) return QStringLiteral("win7-setup");
    if (kWin7Zip.match(fileName).hasMatch()) return QStringLiteral("win7-zip");
    if (kWinSetup.match(fileName).hasMatch()) return QStringLiteral("win-setup");
    if (kWinZip.match(fileName).hasMatch()) return QStringLiteral("win-zip");
    if (fileName.endsWith(QStringLiteral(".deb"), Qt::CaseInsensitive)) return QStringLiteral("linux-deb");
    if (fileName.endsWith(QStringLiteral(".rpm"), Qt::CaseInsensitive)) return QStringLiteral("linux-rpm");
    return {};
}

QStringList DesktopUpdater::defaultMirrors() {
    return {
        QStringLiteral("https://github.chenc.dev/"),
        QStringLiteral("https://ghproxy.net/"),
        QStringLiteral("https://hub.glowp.xyz/"),
        QStringLiteral("https://ghproxy.monkeyray.net/"),
        QStringLiteral("https://gh-proxy.org/"),
    };
}

std::optional<DesktopUpdateInfo> DesktopUpdater::parseApiDesktopLatest(const QByteArray& json) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return std::nullopt;
    }
    const QJsonObject obj = doc.object();
    DesktopUpdateInfo info;
    info.tag = obj.value(QStringLiteral("tag")).toString().trimmed();
    info.version = obj.value(QStringLiteral("version")).toString().trimmed();
    if (info.version.isEmpty() && !info.tag.isEmpty()) {
        const DesktopVersion parsed = DesktopVersion::parse(info.tag);
        if (parsed.valid) info.version = parsed.toString();
    }
    info.name = obj.value(QStringLiteral("name")).toString().trimmed();
    info.publishedAt = obj.value(QStringLiteral("publishedAt")).toString().trimmed();
    info.pageUrl = obj.value(QStringLiteral("pageUrl")).toString(QString::fromLatin1(kDefaultPageUrl)).trimmed();
    info.releaseUrl = obj.value(QStringLiteral("releaseUrl")).toString().trimmed();
    info.body = obj.value(QStringLiteral("body")).toString();

    const QJsonArray mirrorsArr = obj.value(QStringLiteral("mirrors")).toArray();
    for (const auto& v : mirrorsArr) {
        const QString p = normalizeMirrorPrefix(v.toString());
        if (!p.isEmpty() && isTrustedHttpsUrl(QUrl(p))) {
            info.mirrors.push_back(p);
        }
    }
    if (info.mirrors.isEmpty()) {
        info.mirrors = defaultMirrors();
    }

    const QJsonArray assetsArr = obj.value(QStringLiteral("assets")).toArray();
    for (const auto& v : assetsArr) {
        if (!v.isObject()) continue;
        const QJsonObject a = v.toObject();
        DesktopUpdateAsset asset;
        asset.name = a.value(QStringLiteral("name")).toString().trimmed();
        if (asset.name.isEmpty()) continue;
        asset.platform = a.value(QStringLiteral("platform")).toString().trimmed();
        if (asset.platform.isEmpty()) {
            asset.platform = classifyAssetPlatform(asset.name);
        }
        asset.url = a.value(QStringLiteral("url")).toString().trimmed();
        asset.githubUrl = a.value(QStringLiteral("githubUrl")).toString().trimmed();
        asset.sha256 = a.value(QStringLiteral("sha256")).toString().trimmed().toLower();
        asset.size = static_cast<int64_t>(a.value(QStringLiteral("size")).toInteger(0));
        info.assets.push_back(std::move(asset));
    }

    if (!info.isValid()) return std::nullopt;
    return info;
}

std::optional<DesktopUpdateInfo> DesktopUpdater::parseGitHubReleases(const QByteArray& json) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) {
        return std::nullopt;
    }
    static const QRegularExpression kDesktopTagRe(
        QStringLiteral(R"(^desktop-v(\d+\.\d+(?:\.\d+)?)$)"),
        QRegularExpression::CaseInsensitiveOption);

    const QJsonArray arr = doc.array();
    std::optional<DesktopUpdateInfo> best;
    DesktopVersion bestVer;

    for (const auto& v : arr) {
        if (!v.isObject()) continue;
        const QJsonObject r = v.toObject();
        if (r.value(QStringLiteral("draft")).toBool(false) ||
            r.value(QStringLiteral("prerelease")).toBool(false)) {
            continue;
        }
        const QString tag = r.value(QStringLiteral("tag_name")).toString().trimmed();
        const auto match = kDesktopTagRe.match(tag);
        if (!match.hasMatch()) continue;
        const DesktopVersion ver = DesktopVersion::parse(match.captured(1));
        if (!ver.valid) continue;
        if (best.has_value() && !ver.isNewerThan(bestVer)) continue;

        DesktopUpdateInfo info;
        info.tag = tag;
        info.version = ver.toString();
        info.name = r.value(QStringLiteral("name")).toString().trimmed();
        info.publishedAt = r.value(QStringLiteral("published_at")).toString().trimmed();
        info.pageUrl = QString::fromLatin1(kDefaultPageUrl);
        info.releaseUrl = r.value(QStringLiteral("html_url")).toString().trimmed();
        info.body = r.value(QStringLiteral("body")).toString();
        info.mirrors = defaultMirrors();

        const auto shaMap = parseSha256FromBody(info.body);
        const QJsonArray assetsArr = r.value(QStringLiteral("assets")).toArray();
        for (const auto& av : assetsArr) {
            if (!av.isObject()) continue;
            const QJsonObject a = av.toObject();
            const QString fileName = a.value(QStringLiteral("name")).toString().trimmed();
            const QString platform = classifyAssetPlatform(fileName);
            if (fileName.isEmpty() || platform.isEmpty()) continue;
            DesktopUpdateAsset asset;
            asset.name = fileName;
            asset.platform = platform;
            asset.githubUrl = a.value(QStringLiteral("browser_download_url")).toString().trimmed();
            asset.url = QStringLiteral("https://arris.de5.net/get/%1?tag=%2")
                            .arg(QString::fromLatin1(QUrl::toPercentEncoding(fileName)),
                                 QString::fromLatin1(QUrl::toPercentEncoding(tag)));
            asset.size = static_cast<int64_t>(a.value(QStringLiteral("size")).toInteger(0));
            const auto sit = shaMap.find(fileName);
            if (sit != shaMap.end()) {
                asset.sha256 = sit->second;
            }
            info.assets.push_back(std::move(asset));
        }

        bestVer = ver;
        best = std::move(info);
    }

    return best;
}

bool DesktopUpdater::isTrustedHttpsUrl(const QUrl& url) {
    return url.isValid() &&
           url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 &&
           !url.host().trimmed().isEmpty();
}

QStringList DesktopUpdater::buildDownloadCandidates(const DesktopUpdateAsset& asset,
                                                    const QStringList& mirrors) {
    QStringList out;
    QSet<QString> seen;
    auto push = [&](const QString& candidate) {
        const QUrl u(candidate);
        if (!isTrustedHttpsUrl(u)) return;
        const QString normalized = u.toString();
        if (!seen.contains(normalized)) {
            seen.insert(normalized);
            out.push_back(normalized);
        }
    };

    if (!asset.githubUrl.trimmed().isEmpty() && isTrustedHttpsUrl(QUrl(asset.githubUrl.trimmed()))) {
        for (const QString& rawMirror : mirrors) {
            const QString prefix = normalizeMirrorPrefix(rawMirror);
            if (!prefix.isEmpty()) {
                push(prefix + asset.githubUrl.trimmed());
            }
        }
    }
    if (!asset.url.trimmed().isEmpty()) {
        push(asset.url.trimmed());
    }
    if (!asset.githubUrl.trimmed().isEmpty()) {
        push(asset.githubUrl.trimmed());
    }
    return out;
}

QString DesktopUpdater::sha256File(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buf;
    buf.resize(static_cast<qsizetype>(kHashChunkBytes));
    while (!file.atEnd()) {
        const qint64 n = file.read(buf.data(), kHashChunkBytes);
        if (n < 0) return {};
        if (n == 0) break;
        hash.addData(QByteArrayView(buf.constData(), n));
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString DesktopUpdater::buildWindowsHandoffScript(const QString& installerPath, qint64 currentPid) {
    QString nativePath = installerPath;
    nativePath.replace('/', '\\');
    // Escape % in batch paths to avoid unintended environment variable expansion.
    nativePath.replace('%', QStringLiteral("%%"));
    return QStringLiteral(
               "@echo off\r\n"
               "setlocal\r\n"
               "set /a retries=0\r\n"
               ":wait_exit\r\n"
               "tasklist /FI \"PID eq %1\" 2>NUL | find /I \"%1\" >NUL\r\n"
               "if errorlevel 1 goto run_installer\r\n"
               "set /a retries+=1\r\n"
               "if %retries% GEQ 30 goto run_installer\r\n"
               "ping -n 2 127.0.0.1 >NUL\r\n"
               "goto wait_exit\r\n"
               ":run_installer\r\n"
               "start \"\" \"%2\"\r\n"
               "del \"%%~f0\" >NUL 2>&1\r\n")
        .arg(currentPid)
        .arg(nativePath);
}

bool DesktopUpdater::launchWindowsInstallerAfterExit(const QString& installerPath,
                                                     qint64 currentPid,
                                                     const QString& scriptDir,
                                                     QString* errorOut) {
#ifdef Q_OS_WIN
    if (!QFileInfo::exists(installerPath)) {
        if (errorOut) *errorOut = QStringLiteral("找不到下载的安装包：%1").arg(installerPath);
        return false;
    }
    QDir().mkpath(scriptDir);
    const QString scriptPath = QDir(scriptDir).filePath(QStringLiteral("arris-apply-update.cmd"));
    QFile script(scriptPath);
    if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QStringLiteral("无法写入更新启动脚本");
        return false;
    }
    const QByteArray content = buildWindowsHandoffScript(installerPath, currentPid).toUtf8();
    if (script.write(content) != content.size()) {
        script.close();
        script.remove();
        if (errorOut) *errorOut = QStringLiteral("写入更新启动脚本失败");
        return false;
    }
    script.close();
    const bool started = QProcess::startDetached(
        QStringLiteral("cmd.exe"),
        {QStringLiteral("/C"), QDir::toNativeSeparators(scriptPath)});
    if (!started && errorOut) {
        *errorOut = QStringLiteral("未能启动安装程序，请手动运行：%1").arg(QDir::toNativeSeparators(installerPath));
    }
    return started;
#else
    Q_UNUSED(installerPath);
    Q_UNUSED(currentPid);
    Q_UNUSED(scriptDir);
    if (errorOut) *errorOut = QStringLiteral("当前系统不支持自动运行 Windows 安装包");
    return false;
#endif
}

// ---------------------------------------------------------------------------
// DesktopUpdater — runtime instance
// ---------------------------------------------------------------------------
DesktopUpdater::DesktopUpdater(SettingsStore* settings,
                               QString currentVersion,
                               QString downloadDir,
                               QObject* parent)
    : QObject(parent),
      m_settings(settings),
      m_currentVersion(std::move(currentVersion)),
      m_downloadDir(std::move(downloadDir)) {
    m_checkTimer.setSingleShot(true);
    connect(&m_checkTimer, &QTimer::timeout, this, [this] {
        if (m_checkReply) m_checkReply->abort();
    });

    m_dlStallTimer.setSingleShot(true);
    connect(&m_dlStallTimer, &QTimer::timeout, this, [this] {
        if (m_dlReply) {
            m_dlLastError = QStringLiteral("下载超时，正在切换节点");
            m_dlReply->abort();
        }
    });
}

DesktopUpdater::~DesktopUpdater() {
    m_checkTimer.stop();
    if (m_checkReply) {
        m_checkReply->disconnect(this);
        m_checkReply->abort();
        m_checkReply->deleteLater();
    }
    cancelDownload();
}

void DesktopUpdater::checkForUpdates(bool manual) {
    if (m_checking) return;

    const int64_t now = QDateTime::currentSecsSinceEpoch();
    if (!manual && m_settings) {
        const auto& s = m_settings->settings();
        if (!s.autoCheckUpdates) return;
        if (s.lastUpdateCheckAt > 0 && now >= s.lastUpdateCheckAt &&
            (now - s.lastUpdateCheckAt) < kAutoCheckIntervalSecs) {
            return;
        }
    }

    m_checking = true;
    const uint64_t gen = ++m_checkGen;
    emit updateStateChanged();

    QString relayBase = m_settings ? m_settings->settings().relayBaseUrl.trimmed()
                                   : QStringLiteral("https://arris.de5.net");
    while (relayBase.endsWith('/')) relayBase.chop(1);
    if (relayBase.isEmpty()) relayBase = QStringLiteral("https://arris.de5.net");

    const QUrl relayUrl(relayBase + QStringLiteral("/api/desktop/latest"));
    if (isTrustedHttpsUrl(relayUrl)) {
        startCheckRequest(relayUrl, kCheckTimeoutRelayMs, true, manual, gen);
    } else {
        startCheckRequest(QUrl(QString::fromLatin1(kGitHubReleasesApi)), kCheckTimeoutGitHubMs, false, manual, gen);
    }
}

void DesktopUpdater::startCheckRequest(const QUrl& url,
                                       int timeoutMs,
                                       bool isRelay,
                                       bool manual,
                                       uint64_t gen) {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", isRelay ? "application/json" : "application/vnd.github+json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_nam.get(req);
    m_checkReply = reply;
    m_checkTimer.start(timeoutMs);

    connect(reply, &QNetworkReply::finished, this, [this, reply, isRelay, manual, gen] {
        if (gen != m_checkGen) {
            reply->deleteLater();
            return;
        }
        m_checkTimer.stop();
        m_checkReply = nullptr;

        const QByteArray body = reply->readAll();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();

        if (netErr == QNetworkReply::NoError && httpStatus >= 200 && httpStatus < 300) {
            const auto info = isRelay ? parseApiDesktopLatest(body) : parseGitHubReleases(body);
            if (info.has_value()) {
                handleCheckSuccess(*info, manual);
                return;
            }
        }

        if (isRelay) {
            // Fall back directly to GitHub Releases API when relay endpoint is unreachable or empty.
            startCheckRequest(QUrl(QString::fromLatin1(kGitHubReleasesApi)),
                              kCheckTimeoutGitHubMs,
                              false,
                              manual,
                              gen);
            return;
        }

        const QString msg = (netErr != QNetworkReply::NoError)
            ? errStr
            : QStringLiteral("未找到桌面端发布信息 (HTTP %1)").arg(httpStatus);
        finishCheckWithError(msg, manual);
    });
}

void DesktopUpdater::handleCheckSuccess(const DesktopUpdateInfo& info, bool manual) {
    m_checking = false;
    const int64_t now = QDateTime::currentSecsSinceEpoch();
    if (m_settings) {
        m_settings->update([now](AppSettings& s) {
            s.lastUpdateCheckAt = now;
        }, /*immediateSave=*/true);
    }

    const DesktopVersion remote = DesktopVersion::parse(info.version);
    const DesktopVersion current = DesktopVersion::parse(m_currentVersion);
    if (remote.isNewerThan(current)) {
        m_latestInfo = info;
        emit updateStateChanged();
        const bool dismissed = !manual && m_settings &&
                               m_settings->settings().dismissedUpdateVersion == info.version;
        if (!dismissed) {
            emit updateAvailable(info, manual);
        }
    } else {
        m_latestInfo.reset();
        emit updateStateChanged();
        if (manual) {
            emit upToDate(m_currentVersion);
        }
    }
}

void DesktopUpdater::finishCheckWithError(const QString& error, bool manual) {
    m_checking = false;
    emit updateStateChanged();
    if (manual) {
        emit checkFailed(error);
    }
}

void DesktopUpdater::dismissVersion(const QString& version) {
    if (!m_settings || version.trimmed().isEmpty()) return;
    m_settings->update([ver = version.trimmed()](AppSettings& s) {
        s.dismissedUpdateVersion = ver;
    }, /*immediateSave=*/true);
    emit updateStateChanged();
}

void DesktopUpdater::startDownload(const DesktopUpdateInfo& info, const DesktopUpdateAsset& asset) {
    if (m_downloading) {
        cancelDownload();
    }
    const QStringList candidates = buildDownloadCandidates(asset, info.mirrors);
    if (candidates.isEmpty()) {
        emit downloadFailed(QStringLiteral("没有可用的下载地址"));
        return;
    }
    if (!QDir().mkpath(m_downloadDir)) {
        emit downloadFailed(QStringLiteral("无法创建下载目录：%1").arg(m_downloadDir));
        return;
    }

    m_dlAsset = asset;
    m_dlCandidates = candidates;
    m_dlCandidateIndex = 0;
    m_dlFinalPath = QDir(m_downloadDir).filePath(asset.name);
    m_dlPartPath = m_dlFinalPath + QStringLiteral(".part");
    m_dlLastError.clear();
    m_downloading = true;
    ++m_dlGen;
    emit updateStateChanged();

    tryNextDownloadCandidate();
}

void DesktopUpdater::tryNextDownloadCandidate() {
    if (!m_downloading) return;
    if (m_dlCandidateIndex >= m_dlCandidates.size()) {
        const QString reason = m_dlLastError.isEmpty()
            ? QStringLiteral("所有下载线路均失败")
            : m_dlLastError;
        cleanupPartFile();
        m_downloading = false;
        emit updateStateChanged();
        emit downloadFailed(reason);
        return;
    }

    const QUrl url(m_dlCandidates[m_dlCandidateIndex++]);
    const QString host = url.host();
    const uint64_t gen = m_dlGen;

    cleanupPartFile();
    m_dlFile.setFileName(m_dlPartPath);
    if (!m_dlFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        m_downloading = false;
        emit updateStateChanged();
        emit downloadFailed(QStringLiteral("无法写入临时文件：%1").arg(m_dlPartPath));
        return;
    }
    m_dlReceived = 0;
    m_dlTotal = m_dlAsset.size;

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_nam.get(req);
    m_dlReply = reply;
    m_dlStallTimer.start(kDownloadStallTimeoutMs);
    emit downloadProgress(0, m_dlTotal, host);

    connect(reply, &QNetworkReply::readyRead, this, [this, reply, host, gen] {
        if (gen != m_dlGen || !m_downloading) return;
        const QByteArray chunk = reply->readAll();
        if (chunk.isEmpty()) return;
        m_dlStallTimer.start(kDownloadStallTimeoutMs);
        if (m_dlFile.isOpen()) {
            const qint64 written = m_dlFile.write(chunk);
            if (written != chunk.size()) {
                m_dlLastError = QStringLiteral("磁盘写入失败");
                reply->abort();
                return;
            }
        }
        m_dlReceived += chunk.size();
        const qint64 cl = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (cl > 0) m_dlTotal = cl;
        emit downloadProgress(m_dlReceived, m_dlTotal, host);
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, host, gen] {
        if (gen != m_dlGen) {
            reply->deleteLater();
            return;
        }
        m_dlStallTimer.stop();
        m_dlReply = nullptr;

        if (m_dlFile.isOpen()) {
            const QByteArray tail = reply->readAll();
            if (!tail.isEmpty()) {
                m_dlFile.write(tail);
                m_dlReceived += tail.size();
            }
            m_dlFile.flush();
            m_dlFile.close();
        }

        const auto netErr = reply->error();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (!m_downloading) {
            cleanupPartFile();
            return;
        }

        if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
            if (m_dlLastError.isEmpty()) {
                m_dlLastError = QStringLiteral("%1 失败：%2 (HTTP %3)").arg(host, errStr).arg(httpStatus);
            }
            cleanupPartFile();
            tryNextDownloadCandidate();
            return;
        }

        if (m_dlAsset.size > 0 && m_dlReceived != m_dlAsset.size) {
            m_dlLastError = QStringLiteral("%1 文件大小不匹配（收到 %2 / 期望 %3）")
                                .arg(host)
                                .arg(m_dlReceived)
                                .arg(m_dlAsset.size);
            cleanupPartFile();
            tryNextDownloadCandidate();
            return;
        }

        if (!m_dlAsset.sha256.isEmpty()) {
            const QString actual = sha256File(m_dlPartPath);
            if (actual.compare(m_dlAsset.sha256, Qt::CaseInsensitive) != 0) {
                m_dlLastError = QStringLiteral("%1 SHA-256 校验未通过，已切换节点").arg(host);
                cleanupPartFile();
                tryNextDownloadCandidate();
                return;
            }
        }

        if (QFile::exists(m_dlFinalPath)) {
            QFile::remove(m_dlFinalPath);
        }
        if (!QFile::rename(m_dlPartPath, m_dlFinalPath)) {
            cleanupPartFile();
            m_downloading = false;
            emit updateStateChanged();
            emit downloadFailed(QStringLiteral("无法保存更新文件到：%1").arg(m_dlFinalPath));
            return;
        }

        const QString finishedPath = m_dlFinalPath;
        const DesktopUpdateAsset finishedAsset = m_dlAsset;
        m_downloading = false;
        emit updateStateChanged();
        emit downloadFinished(finishedPath, finishedAsset);
    });
}

void DesktopUpdater::abortActiveDownloadReply() {
    m_dlStallTimer.stop();
    if (m_dlReply) {
        m_dlReply->disconnect(this);
        m_dlReply->abort();
        m_dlReply->deleteLater();
        m_dlReply = nullptr;
    }
    if (m_dlFile.isOpen()) {
        m_dlFile.close();
    }
}

void DesktopUpdater::cleanupPartFile() {
    if (m_dlFile.isOpen()) {
        m_dlFile.close();
    }
    if (!m_dlPartPath.isEmpty() && QFile::exists(m_dlPartPath)) {
        QFile::remove(m_dlPartPath);
    }
}

void DesktopUpdater::cancelDownload() {
    if (!m_downloading && !m_dlReply) return;
    ++m_dlGen;
    m_downloading = false;
    abortActiveDownloadReply();
    cleanupPartFile();
    emit updateStateChanged();
}

} // namespace arris
