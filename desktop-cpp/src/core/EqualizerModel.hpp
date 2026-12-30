#pragma once

#include <QByteArray>
#include <QString>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace arris {

class EqualizerModel {
public:
    static constexpr int BAND_COUNT = 10;
    static constexpr std::array<int, BAND_COUNT> BAND_FREQUENCIES_HZ = {
        31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000
    };
    static constexpr int MIN_GAIN_MB = -1200;
    static constexpr int MAX_GAIN_MB = 1200;

    static constexpr const char* PRESET_FORMAT = "arris-equalizer";
    static constexpr int PRESET_VERSION = 1;
    static constexpr int MAX_PRESET_FILE_BYTES = 16 * 1024;
    static constexpr int MAX_PRESET_NAME_LENGTH = 48;
    static constexpr int MAX_IMPORTED_PRESETS = 64;

    using GainsArray = std::array<int, BAND_COUNT>;

    struct Preset {
        QString name;
        GainsArray gainsMb{};

        bool operator==(const Preset& other) const noexcept {
            return name == other.name && gainsMb == other.gainsMb;
        }
    };

    /// The 5 built-in presets: 平直, 流行, 摇滚, 人声, 低音.
    static const std::vector<Preset>& builtInPresets();

    static std::optional<Preset> findBuiltInPreset(const QString& name);

    static constexpr int clampGainMb(int gainMb) noexcept {
        return gainMb < MIN_GAIN_MB ? MIN_GAIN_MB
             : (gainMb > MAX_GAIN_MB ? MAX_GAIN_MB : gainMb);
    }

    static GainsArray clampedGains(const GainsArray& gainsMb) noexcept;

    /// Log-frequency linear interpolation across BAND_FREQUENCIES_HZ,
    /// clamped to endpoints and [MIN_GAIN_MB, MAX_GAIN_MB].
    static int gainAtFrequency(const GainsArray& gainsMb, double freqHz) noexcept;

    /// Generates an FFmpeg lavfi equalizer filter chain for libmpv
    /// ("equalizer=f=31:t=o:w=1:g=3,..."), or empty string if all bands are zero.
    static std::string buildMpvLavfiFilter(const GainsArray& gainsMb);
    static QString buildMpvLavfiFilterQ(const GainsArray& gainsMb);

    /// Exports a preset as UTF-8 pretty JSON in arris-equalizer v1 format.
    static QByteArray exportPresetJson(const Preset& preset);

    /// Imports and validates an arris-equalizer v1 JSON payload (<= 16 KiB).
    static std::optional<Preset> importPresetJson(
        const QByteArray& jsonBytes, QString* errorOut = nullptr);

    /// Resolves name collisions on import: identical curve reuses name;
    /// conflicting curve receives " (2)", " (3)", ... truncated to 48 chars.
    static QString nameForImport(
        const Preset& incoming, const std::vector<Preset>& existing);

    /// Persists/loads imported preset lists (up to MAX_IMPORTED_PRESETS).
    static QByteArray encodeStoredPresets(const std::vector<Preset>& presets);
    static std::vector<Preset> decodeStoredPresets(const QByteArray& jsonBytes);
};

} // namespace arris
