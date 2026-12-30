#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <array>
#include <functional>

namespace arris {

struct AppSettings {
    int themeMode = 0;               // 0=System, 1=Dark, 2=Light
    int accentIndex = 0;             // 0..5 (0=Spruce)
    int accentSource = 0;            // 0=Preset, 1=Cover, 2=System

    QString quality = QStringLiteral("lossless");
    bool gaplessEnabled = false;
    bool vipTrialPlayback = true;
    int volume = 80;                 // 0..100
    bool bilibiliEnabled = false;
    bool bypassProxyForCnMusic = true;
    bool crossSourceUnblock = true;

    bool showTranslation = true;
    bool showRomanization = false;
    double lyricFontScale = 1.0;     // clamped [0.5, 2.5]
    int lyricWordAnimMode = 0;       // 0=GradientSweep, 1=HardCut, 2=Off
    bool ttmlEnabled = true;
    bool ttmlFirst = false;

    bool desktopLyricsEnabled = false;
    bool desktopLyricsLocked = false;
    int desktopLyricsFontSize = 26;  // clamped [16, 54]
    bool desktopLyricsShowTranslation = true;
    int desktopLyricsX = -1;
    int desktopLyricsY = -1;
    double desktopLyricsRatioX = -1.0; // [0.0, 1.0] within screen available area; <0 = default (0.50)
    double desktopLyricsRatioY = -1.0; // [0.0, 1.0] within screen available area; <0 = default (0.92)
    QString desktopLyricsScreen;
    int desktopLyricsWidth = 680;      // clamped [360, 1400]

    bool eqEnabled = false;
    QString eqPresetName = QStringLiteral("平直");
    std::array<int, 10> eqGainsMb{}; // millibels per band
    QJsonArray customEqPresets;

    int offlineCacheLimitMb = 1024;  // clamped [64, 16384]

    QStringList localMusicDirs;
    QString relayBaseUrl = QStringLiteral("https://arris.de5.net");

    bool autoCheckUpdates = true;
    int64_t lastUpdateCheckAt = 0;   // unix seconds
    QString dismissedUpdateVersion;

    bool sidebarCollapsed = false;
    bool playlistListMode = false;
    QStringList collapsedPlaylistSections;

    int windowWidth = 1280;
    int windowHeight = 820;

    static constexpr int kMinOfflineCacheMb = 64;
    static constexpr int kMaxOfflineCacheMb = 16384;

    void clamp();
    QJsonObject toJson() const;
    static AppSettings fromJson(const QJsonObject& obj);

    bool operator==(const AppSettings& o) const = default;
};

class SettingsStore : public QObject {
    Q_OBJECT

public:
    explicit SettingsStore(QString filePath = {}, QObject* parent = nullptr);
    ~SettingsStore() override;

    static QString configDir();
    static QString dataDir();
    static QString cacheDir();

    const QString& filePath() const noexcept { return m_filePath; }
    const AppSettings& settings() const noexcept { return m_settings; }

    bool load();
    bool save() const;

    void setSettings(const AppSettings& settings, bool immediateSave = true);
    void update(const std::function<void(AppSettings&)>& mutator, bool immediateSave = true);

signals:
    void settingsChanged();

private:
    QString m_filePath;
    AppSettings m_settings;
    QTimer m_saveTimer;
    bool m_dirty = false;
};

} // namespace arris
