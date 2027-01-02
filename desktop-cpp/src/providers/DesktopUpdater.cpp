#include "providers/DesktopUpdater.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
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
constexpr const char* kDesktopLatestApi = "https://arris.de5.net/api/desktop/latest";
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
        if (a.platform.compare(platform, Qt::CaseInsensitive) == 0 &&
            (!platform.startsWith(QStringLiteral("win")) || DesktopUpdater::isValidWindowsAsset(a))) {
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
    return QFileInfo(uninstaller).isFile() ? WindowsInstallMode::Installer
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
            const QString digest = a.value(QStringLiteral("digest")).toString().trimmed().toLower();
            if (digest.startsWith(QStringLiteral("sha256:"))) {
                asset.sha256 = digest.mid(7);
            } else if (const auto it = shaMap.find(fileName); it != shaMap.end()) {
                asset.sha256 = it->second;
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
           !url.host().trimmed().isEmpty() && url.userInfo().isEmpty();
}

bool DesktopUpdater::isValidWindowsAsset(const DesktopUpdateAsset& asset) {
    // A remote name is also a local file name. Accept only our four Windows
    // artifacts, including the versioned names used in local release folders.
    static const QRegularExpression names(QStringLiteral(
        R"(\AArris-(?:[0-9]+\.[0-9]+\.[0-9]+-)?(?:Setup-x64\.exe|Windows-x64\.zip|Legacy-Win7-(?:Setup-x64\.exe|x64\.zip))\z)"));
    static const QRegularExpression digest(QStringLiteral(R"(\A[0-9a-fA-F]{64}\z)"));
    return asset.size > 0 && names.match(asset.name).hasMatch() &&
           classifyAssetPlatform(asset.name) == asset.platform && digest.match(asset.sha256).hasMatch();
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

bool DesktopUpdater::launchWindowsInstaller(const QString& installerPath,
                                             const DesktopUpdateAsset& asset,
                                             QString* errorOut) {
#ifdef Q_OS_WIN
#ifdef ARRIS_LEGACY_WIN7
    const QString platform = QStringLiteral("win7-setup");
#else
    const QString platform = QStringLiteral("win-setup");
#endif
    const QFileInfo file(installerPath);
    if (!isValidWindowsAsset(asset) || asset.platform != platform || !file.isFile() ||
        file.fileName() != asset.name || file.size() != asset.size ||
        sha256File(installerPath).compare(asset.sha256, Qt::CaseInsensitive) != 0) {
        if (errorOut) *errorOut = QStringLiteral("安装包版本或校验信息不符，已停止更新。");
        return false;
    }

    // Pass a Unicode path directly to Windows. NSIS waits for our process
    // handle before extracting anything, even when tray shutdown takes time.
    const QString waitArg = QStringLiteral("/ARRISPID=%1").arg(QCoreApplication::applicationPid());
    const bool started = QProcess::startDetached(file.absoluteFilePath(), {waitArg}, file.absolutePath());
    if (!started && errorOut) {
        *errorOut = QStringLiteral("未能启动安装程序，请手动运行：%1").arg(QDir::toNativeSeparators(installerPath));
    }
    return started;
#else
    Q_UNUSED(installerPath);
    Q_UNUSED(asset);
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
                               QObject* parent,
                               QNetworkAccessManager* network)
    : QObject(parent),
      m_settings(settings),
      m_currentVersion(std::move(currentVersion)),
      m_downloadDir(std::move(downloadDir)),
      m_nam(network ? network : new QNetworkAccessManager(this)) {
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
    if (m_checking) {
        // A manual click joining the startup check must still receive its result.
        m_manualCheck |= manual;
        return;
    }

    const int64_t now = QDateTime::currentSecsSinceEpoch();
    if (!manual && m_settings) {
        const auto& s = m_settings->settings();
        if (!s.autoCheckUpdates) return;
        if (s.lastUpdateCheckAt > 0 && now >= s.lastUpdateCheckAt &&
            (now - s.lastUpdateCheckAt) < kAutoCheckIntervalSecs) {
            return;
        }
    }

    m_manualCheck = manual;
    m_checking = true;
    const uint64_t gen = ++m_checkGen;
    emit updateStateChanged();

    // A custom Together server must not control executable update metadata.
    startCheckRequest(QUrl(QString::fromLatin1(kDesktopLatestApi)), kCheckTimeoutRelayMs, true, gen);
}

void DesktopUpdater::startCheckRequest(const QUrl& url,
                                       int timeoutMs,
                                       bool isRelay,
                                       uint64_t gen) {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", isRelay ? "application/json" : "application/vnd.github+json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::SameOriginRedirectPolicy);

    QNetworkReply* reply = m_nam->get(req);
    m_checkReply = reply;
    m_checkTimer.start(timeoutMs);

    connect(reply, &QNetworkReply::finished, this, [this, reply, isRelay, gen] {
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
                handleCheckSuccess(*info, m_manualCheck);
                return;
            }
        }

        if (isRelay) {
            // Fall back directly to GitHub Releases API when relay endpoint is unreachable or empty.
            startCheckRequest(QUrl(QString::fromLatin1(kGitHubReleasesApi)),
                              kCheckTimeoutGitHubMs,
                              false,
                              gen);
            return;
        }

        const QString msg = (netErr != QNetworkReply::NoError)
            ? errStr
            : QStringLiteral("未找到桌面端发布信息 (HTTP %1)").arg(httpStatus);
        finishCheckWithError(msg, m_manualCheck);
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
    if (!isValidWindowsAsset(asset)) {
        emit downloadFailed(QStringLiteral("更新包的文件名、平台、大小或 SHA-256 信息无效"));
        return;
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
        m_dlFile.reset();
        m_downloading = false;
        emit updateStateChanged();
        emit downloadFailed(reason);
        return;
    }

    const QUrl url(m_dlCandidates[m_dlCandidateIndex++]);
    const QString host = url.host();
    const uint64_t gen = m_dlGen;

    // An unsuccessful mirror or cancellation must not replace an earlier
    // verified download. QSaveFile also isolates concurrent temporary files.
    m_dlFile = std::make_unique<QSaveFile>(m_dlFinalPath);
    if (!m_dlFile->open(QIODevice::WriteOnly)) {
        const QString reason = m_dlFile->errorString();
        m_dlFile.reset();
        m_downloading = false;
        emit updateStateChanged();
        emit downloadFailed(QStringLiteral("无法创建临时文件：%1").arg(reason));
        return;
    }
    m_dlLastError.clear();
    m_dlHash.reset();
    m_dlReceived = 0;
    m_dlTotal = m_dlAsset.size;

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_nam->get(req);
    m_dlReply = reply;
    reply->setReadBufferSize(kHashChunkBytes);
    m_dlStallTimer.start(kDownloadStallTimeoutMs);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, host, gen] {
        if (gen != m_dlGen || !m_downloading || m_dlReply != reply) return;
        const QByteArray chunk = reply->readAll();
        if (chunk.isEmpty()) return;
        if (!writeDownloadChunk(chunk)) {
            reply->abort();
            return;
        }
        m_dlStallTimer.start(kDownloadStallTimeoutMs);
        emit downloadProgress(m_dlReceived, m_dlTotal, host);
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, host, gen] {
        reply->deleteLater();
        if (gen != m_dlGen || !m_downloading || m_dlReply != reply) return;
        m_dlStallTimer.stop();
        m_dlReply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status != 200) {
            if (m_dlLastError.isEmpty()) {
                m_dlLastError = QStringLiteral("%1 失败：%2 (HTTP %3)")
                                    .arg(host, reply->errorString()).arg(status);
            }
        } else if (writeDownloadChunk(reply->readAll())) {
            const QString actual = QString::fromLatin1(m_dlHash.result().toHex());
            if (m_dlReceived != m_dlAsset.size) {
                m_dlLastError = QStringLiteral("%1 文件大小不匹配（收到 %2 / 期望 %3）")
                                    .arg(host).arg(m_dlReceived).arg(m_dlAsset.size);
            } else if (actual.compare(m_dlAsset.sha256, Qt::CaseInsensitive) != 0) {
                m_dlLastError = QStringLiteral("%1 SHA-256 校验未通过").arg(host);
            }
        }
        if (!m_dlLastError.isEmpty()) {
            m_dlFile.reset();
            tryNextDownloadCandidate();
            return;
        }

        if (!m_dlFile->commit()) {
            const QString reason = m_dlFile->errorString();
            m_dlFile.reset();
            m_downloading = false;
            emit updateStateChanged();
            emit downloadFailed(QStringLiteral("无法保存更新文件：%1").arg(reason));
            return;
        }
        m_dlFile.reset();
        const QString finishedPath = m_dlFinalPath;
        const DesktopUpdateAsset finishedAsset = m_dlAsset;
        m_downloading = false;
        emit updateStateChanged();
        emit downloadFinished(finishedPath, finishedAsset);
    });
    emit downloadProgress(0, m_dlTotal, host);
}

bool DesktopUpdater::writeDownloadChunk(const QByteArray& data) {
    if (data.isEmpty()) return true;
    if (data.size() > m_dlTotal - m_dlReceived) {
        m_dlLastError = QStringLiteral("下载文件超出预期大小");
        return false;
    }
    if (m_dlFile->write(data) != data.size()) {
        m_dlLastError = QStringLiteral("磁盘写入失败");
        return false;
    }
    m_dlHash.addData(data);
    m_dlReceived += data.size();
    return true;
}

void DesktopUpdater::abortActiveDownloadReply() {
    m_dlStallTimer.stop();
    if (m_dlReply) {
        m_dlReply->disconnect(this);
        m_dlReply->abort();
        m_dlReply->deleteLater();
        m_dlReply = nullptr;
    }
    m_dlFile.reset();
}

void DesktopUpdater::cancelDownload() {
    if (!m_downloading && !m_dlReply) return;
    ++m_dlGen;
    m_downloading = false;
    abortActiveDownloadReply();
    emit updateStateChanged();
}

} // namespace arris
