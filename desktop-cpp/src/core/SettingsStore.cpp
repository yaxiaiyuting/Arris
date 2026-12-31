#include "SettingsStore.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace arris {

namespace {

#ifdef Q_OS_WIN
QString windowsAppDir() {
    const QString root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return root.isEmpty() ? QDir::homePath() + QStringLiteral("/AppData/Local/Arris/" ARRIS_APP_ID)
                          : root;
}
#elif !defined(Q_OS_DARWIN)
QString xdgDir(const char* envVar, const QString& fallbackRelative) {
    const QString env = qEnvironmentVariable(envVar).trimmed();
    if (!env.isEmpty() && QDir::isAbsolutePath(env)) {
        return QDir::cleanPath(env + QStringLiteral("/arris-desktop"));
    }
    return QDir::cleanPath(QDir::homePath() + fallbackRelative);
}
#endif

QStringList jsonArrayToStringList(const QJsonArray& arr) {
    QStringList out;
    out.reserve(arr.size());
    for (const auto& v : arr) {
        if (v.isString()) {
            const QString s = v.toString();
            if (!s.isEmpty()) out.push_back(s);
        }
    }
    return out;
}

QJsonArray stringListToJsonArray(const QStringList& list) {
    QJsonArray out;
    for (const auto& s : list) {
        out.push_back(s);
    }
    return out;
}

} // namespace

void AppSettings::clamp() {
    themeMode = std::clamp(themeMode, 0, 2);
    accentIndex = std::clamp(accentIndex, 0, 5);
    accentSource = std::clamp(accentSource, 0, 2);
    volume = std::clamp(volume, 0, 100);
    if (quality.trimmed().isEmpty()) {
        quality = QStringLiteral("lossless");
    }
    if (!std::isfinite(lyricFontScale)) {
        lyricFontScale = 1.0;
    }
    lyricFontScale = std::clamp(lyricFontScale, 0.5, 2.5);
    lyricWordAnimMode = std::clamp(lyricWordAnimMode, 0, 2);
    desktopLyricsFontSize = std::clamp(desktopLyricsFontSize, 16, 54);
    desktopLyricsWidth = std::clamp(desktopLyricsWidth, 360, 1400);
    if (!std::isfinite(desktopLyricsRatioX) || desktopLyricsRatioX < 0.0) {
        desktopLyricsRatioX = -1.0;
    } else {
        desktopLyricsRatioX = std::clamp(desktopLyricsRatioX, 0.0, 1.0);
    }
    if (!std::isfinite(desktopLyricsRatioY) || desktopLyricsRatioY < 0.0) {
        desktopLyricsRatioY = -1.0;
    } else {
        desktopLyricsRatioY = std::clamp(desktopLyricsRatioY, 0.0, 1.0);
    }
    if (eqPresetName.isEmpty()) {
        eqPresetName = QStringLiteral("平直");
    }
    for (int& g : eqGainsMb) {
        g = std::clamp(g, -1200, 1200);
    }
    offlineCacheLimitMb = std::clamp(offlineCacheLimitMb, kMinOfflineCacheMb, kMaxOfflineCacheMb);
    if (relayBaseUrl.trimmed().isEmpty()) {
        relayBaseUrl = QStringLiteral("https://arris.de5.net");
    }
    if (lastUpdateCheckAt < 0) {
        lastUpdateCheckAt = 0;
    }
    windowWidth = std::max(windowWidth, 320);
    windowHeight = std::max(windowHeight, 240);
}

QJsonObject AppSettings::toJson() const {
    QJsonObject obj;
    obj[QStringLiteral("themeMode")] = themeMode;
    obj[QStringLiteral("accentIndex")] = accentIndex;
    obj[QStringLiteral("accentSource")] = accentSource;

    obj[QStringLiteral("quality")] = quality;
    obj[QStringLiteral("gaplessEnabled")] = gaplessEnabled;
    obj[QStringLiteral("vipTrialPlayback")] = vipTrialPlayback;
    obj[QStringLiteral("volume")] = volume;
    obj[QStringLiteral("bilibiliEnabled")] = bilibiliEnabled;
    obj[QStringLiteral("bypassProxyForCnMusic")] = bypassProxyForCnMusic;
    obj[QStringLiteral("crossSourceUnblock")] = crossSourceUnblock;

    obj[QStringLiteral("showTranslation")] = showTranslation;
    obj[QStringLiteral("showRomanization")] = showRomanization;
    obj[QStringLiteral("lyricFontScale")] = lyricFontScale;
    obj[QStringLiteral("lyricWordAnimMode")] = lyricWordAnimMode;
    obj[QStringLiteral("ttmlEnabled")] = ttmlEnabled;
    obj[QStringLiteral("ttmlFirst")] = ttmlFirst;

    obj[QStringLiteral("desktopLyricsEnabled")] = desktopLyricsEnabled;
    obj[QStringLiteral("desktopLyricsLocked")] = desktopLyricsLocked;
    obj[QStringLiteral("desktopLyricsFontSize")] = desktopLyricsFontSize;
    obj[QStringLiteral("desktopLyricsShowTranslation")] = desktopLyricsShowTranslation;
    obj[QStringLiteral("desktopLyricsX")] = desktopLyricsX;
    obj[QStringLiteral("desktopLyricsY")] = desktopLyricsY;
    obj[QStringLiteral("desktopLyricsRatioX")] = desktopLyricsRatioX;
    obj[QStringLiteral("desktopLyricsRatioY")] = desktopLyricsRatioY;
    if (!desktopLyricsScreen.isEmpty()) {
        obj[QStringLiteral("desktopLyricsScreen")] = desktopLyricsScreen;
    }
    obj[QStringLiteral("desktopLyricsWidth")] = desktopLyricsWidth;

    obj[QStringLiteral("eqEnabled")] = eqEnabled;
    obj[QStringLiteral("eqPresetName")] = eqPresetName;
    QJsonArray gains;
    for (int g : eqGainsMb) gains.push_back(g);
    obj[QStringLiteral("eqGainsMb")] = gains;
    obj[QStringLiteral("customEqPresets")] = customEqPresets;

    obj[QStringLiteral("offlineCacheLimitMb")] = offlineCacheLimitMb;
    obj[QStringLiteral("localMusicDirs")] = stringListToJsonArray(localMusicDirs);
    obj[QStringLiteral("relayBaseUrl")] = relayBaseUrl;

    obj[QStringLiteral("autoCheckUpdates")] = autoCheckUpdates;
    obj[QStringLiteral("lastUpdateCheckAt")] = static_cast<qint64>(lastUpdateCheckAt);
    if (!dismissedUpdateVersion.isEmpty()) {
        obj[QStringLiteral("dismissedUpdateVersion")] = dismissedUpdateVersion;
    }

    obj[QStringLiteral("sidebarCollapsed")] = sidebarCollapsed;
    obj[QStringLiteral("playlistListMode")] = playlistListMode;
    obj[QStringLiteral("collapsedPlaylistSections")] = stringListToJsonArray(collapsedPlaylistSections);

    obj[QStringLiteral("windowWidth")] = windowWidth;
    obj[QStringLiteral("windowHeight")] = windowHeight;
    return obj;
}

AppSettings AppSettings::fromJson(const QJsonObject& obj) {
    AppSettings s;
    s.themeMode = obj.value(QStringLiteral("themeMode")).toInt(s.themeMode);
    s.accentIndex = obj.value(QStringLiteral("accentIndex")).toInt(s.accentIndex);
    s.accentSource = obj.value(QStringLiteral("accentSource")).toInt(s.accentSource);

    s.quality = obj.value(QStringLiteral("quality")).toString(s.quality);
    s.gaplessEnabled = obj.value(QStringLiteral("gaplessEnabled")).toBool(s.gaplessEnabled);
    s.vipTrialPlayback = obj.value(QStringLiteral("vipTrialPlayback")).toBool(s.vipTrialPlayback);
    s.volume = obj.value(QStringLiteral("volume")).toInt(s.volume);
    s.bilibiliEnabled = obj.value(QStringLiteral("bilibiliEnabled")).toBool(s.bilibiliEnabled);
    s.bypassProxyForCnMusic = obj.value(QStringLiteral("bypassProxyForCnMusic")).toBool(s.bypassProxyForCnMusic);
    s.crossSourceUnblock = obj.value(QStringLiteral("crossSourceUnblock")).toBool(s.crossSourceUnblock);

    s.showTranslation = obj.value(QStringLiteral("showTranslation")).toBool(s.showTranslation);
    s.showRomanization = obj.value(QStringLiteral("showRomanization")).toBool(s.showRomanization);
    s.lyricFontScale = obj.value(QStringLiteral("lyricFontScale")).toDouble(s.lyricFontScale);
    s.lyricWordAnimMode = obj.value(QStringLiteral("lyricWordAnimMode")).toInt(s.lyricWordAnimMode);
    s.ttmlEnabled = obj.value(QStringLiteral("ttmlEnabled")).toBool(s.ttmlEnabled);
    s.ttmlFirst = obj.value(QStringLiteral("ttmlFirst")).toBool(s.ttmlFirst);

    s.desktopLyricsEnabled = obj.value(QStringLiteral("desktopLyricsEnabled")).toBool(s.desktopLyricsEnabled);
    s.desktopLyricsLocked = obj.value(QStringLiteral("desktopLyricsLocked")).toBool(s.desktopLyricsLocked);
    s.desktopLyricsFontSize = obj.value(QStringLiteral("desktopLyricsFontSize")).toInt(s.desktopLyricsFontSize);
    s.desktopLyricsShowTranslation =
        obj.value(QStringLiteral("desktopLyricsShowTranslation")).toBool(s.desktopLyricsShowTranslation);
    s.desktopLyricsX = obj.value(QStringLiteral("desktopLyricsX")).toInt(s.desktopLyricsX);
    s.desktopLyricsY = obj.value(QStringLiteral("desktopLyricsY")).toInt(s.desktopLyricsY);
    if (obj.contains(QStringLiteral("desktopLyricsRatioX"))) {
        s.desktopLyricsRatioX = obj.value(QStringLiteral("desktopLyricsRatioX")).toDouble(-1.0);
    }
    if (obj.contains(QStringLiteral("desktopLyricsRatioY"))) {
        s.desktopLyricsRatioY = obj.value(QStringLiteral("desktopLyricsRatioY")).toDouble(-1.0);
    }
    s.desktopLyricsScreen = obj.value(QStringLiteral("desktopLyricsScreen")).toString();
    s.desktopLyricsWidth = obj.value(QStringLiteral("desktopLyricsWidth")).toInt(s.desktopLyricsWidth);

    s.eqEnabled = obj.value(QStringLiteral("eqEnabled")).toBool(s.eqEnabled);
    s.eqPresetName = obj.value(QStringLiteral("eqPresetName")).toString(s.eqPresetName);
    if (obj.value(QStringLiteral("eqGainsMb")).isArray()) {
        const auto gains = obj.value(QStringLiteral("eqGainsMb")).toArray();
        const qsizetype count = std::min<qsizetype>(gains.size(), 10);
        for (qsizetype i = 0; i < count; ++i) {
            s.eqGainsMb[static_cast<size_t>(i)] = gains.at(i).toInt(0);
        }
    }
    if (obj.value(QStringLiteral("customEqPresets")).isArray()) {
        s.customEqPresets = obj.value(QStringLiteral("customEqPresets")).toArray();
    }

    s.offlineCacheLimitMb = obj.value(QStringLiteral("offlineCacheLimitMb")).toInt(s.offlineCacheLimitMb);
    if (obj.value(QStringLiteral("localMusicDirs")).isArray()) {
        s.localMusicDirs = jsonArrayToStringList(obj.value(QStringLiteral("localMusicDirs")).toArray());
    }
    s.relayBaseUrl = obj.value(QStringLiteral("relayBaseUrl")).toString(s.relayBaseUrl);

    s.autoCheckUpdates = obj.value(QStringLiteral("autoCheckUpdates")).toBool(s.autoCheckUpdates);
    s.lastUpdateCheckAt = obj.value(QStringLiteral("lastUpdateCheckAt")).toInteger(s.lastUpdateCheckAt);
    s.dismissedUpdateVersion = obj.value(QStringLiteral("dismissedUpdateVersion")).toString();

    s.sidebarCollapsed = obj.value(QStringLiteral("sidebarCollapsed")).toBool(s.sidebarCollapsed);
    s.playlistListMode = obj.value(QStringLiteral("playlistListMode")).toBool(s.playlistListMode);
    if (obj.value(QStringLiteral("collapsedPlaylistSections")).isArray()) {
        s.collapsedPlaylistSections =
            jsonArrayToStringList(obj.value(QStringLiteral("collapsedPlaylistSections")).toArray());
    }

    s.windowWidth = obj.value(QStringLiteral("windowWidth")).toInt(s.windowWidth);
    s.windowHeight = obj.value(QStringLiteral("windowHeight")).toInt(s.windowHeight);

    s.clamp();
    return s;
}

QString SettingsStore::configDir() {
#if defined(Q_OS_DARWIN)
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/config");
#elif defined(Q_OS_WIN)
    return windowsAppDir() + QStringLiteral("/config");
#else
    return xdgDir("XDG_CONFIG_HOME", QStringLiteral("/.config/arris-desktop"));
#endif
}

QString SettingsStore::dataDir() {
#if defined(Q_OS_DARWIN)
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/data");
#elif defined(Q_OS_WIN)
    return windowsAppDir() + QStringLiteral("/data");
#else
    return xdgDir("XDG_DATA_HOME", QStringLiteral("/.local/share/arris-desktop"));
#endif
}

QString SettingsStore::cacheDir() {
#if defined(Q_OS_DARWIN)
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
#elif defined(Q_OS_WIN)
    return windowsAppDir() + QStringLiteral("/cache");
#else
    return xdgDir("XDG_CACHE_HOME", QStringLiteral("/.cache/arris-desktop"));
#endif
}

SettingsStore::SettingsStore(QString filePath, QObject* parent)
    : QObject(parent)
    , m_filePath(filePath.isEmpty() ? configDir() + QStringLiteral("/settings.json") : std::move(filePath)) {
    m_settings.clamp();
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(300);
    connect(&m_saveTimer, &QTimer::timeout, this, [this]() {
        if (!m_dirty) return;
        m_dirty = false;
        save();
    });
}

SettingsStore::~SettingsStore() {
    if (m_dirty) {
        m_saveTimer.stop();
        m_dirty = false;
        save();
    }
}

bool SettingsStore::load() {
    QFile file(m_filePath);
    if (!file.exists()) {
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return false;
    }
    m_settings = AppSettings::fromJson(doc.object());
    return true;
}

bool SettingsStore::save() const {
    const QFileInfo fi(m_filePath);
    if (!QDir().mkpath(fi.absolutePath())) {
        return false;
    }
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    QJsonObject copy = m_settings.toJson();
    const QJsonDocument doc(copy);
    const QByteArray bytes = doc.toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

void SettingsStore::setSettings(const AppSettings& settings, bool immediateSave) {
    AppSettings clamped = settings;
    clamped.clamp();
    if (clamped == m_settings) {
        return;
    }
    m_settings = std::move(clamped);
    if (immediateSave) {
        m_saveTimer.stop();
        m_dirty = false;
        save();
    } else {
        m_dirty = true;
        m_saveTimer.start();
    }
    emit settingsChanged();
}

void SettingsStore::update(const std::function<void(AppSettings&)>& mutator, bool immediateSave) {
    if (!mutator) return;
    AppSettings next = m_settings;
    mutator(next);
    setSettings(next, immediateSave);
}

} // namespace arris
