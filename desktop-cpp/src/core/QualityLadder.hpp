#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <QString>

namespace arris {

enum class QualityStatus : uint8_t {
    Normal = 0,
    NoEntitlement = 1,
    SongLacksTier = 2,
    Downgraded = 3,
};

struct QualityVerdict {
    int displayIndex = 0;
    QualityStatus status = QualityStatus::Normal;
};

struct QualityLadder {
    static constexpr int LADDER_VERSION = 2;
    static constexpr int LEVEL_COUNT = 8;

    static constexpr std::array<std::string_view, LEVEL_COUNT> LEVELS = {
        "standard",
        "higher",
        "exhigh",
        "lossless",
        "hires",
        "jyeffect",
        "jymaster",
        "dolby",
    };

    // Measured anchors (bps): jymaster >= 4M, hires >= 1.4M, lossless >= 700k (flac);
    // exhigh >= 300k, higher >= 190k, standard > 0 (mp3); mp4 -> dolby.
    static constexpr int64_t MASTER_BR_BPS   = 4'000'000;
    static constexpr int64_t HIRES_BR_BPS    = 1'400'000;
    static constexpr int64_t LOSSLESS_BR_BPS =   700'000;
    static constexpr int64_t EXHIGH_BR_BPS   =   300'000;
    static constexpr int64_t HIGHER_BR_BPS   =   190'000;

    /// Returns canonical index [0..7], or -1 if not in the 8-tier ladder.
    static int indexOfLevel(std::string_view level) noexcept;

    /// Resolves known aliases ("sky" -> "jyeffect") for capability comparison.
    static std::string_view normalizeCapabilityLevel(std::string_view level) noexcept;

    /// Returns capability index [0..7] with alias resolution ("sky" -> "jyeffect"), or -1.
    static int indexForQuality(std::string_view level) noexcept;

    /// Returns canonical level string for index, or fallback if out of bounds.
    static std::string_view defaultQualityForIndex(
        int idx, std::string_view fallback = "exhigh") noexcept;

    /// Migrates v1 (7-tier, dolby=6) index to v2 (8-tier, jymaster=6, dolby=7).
    static constexpr int migrateLegacyIndex(int oldIndex) noexcept {
        return oldIndex >= 6 ? oldIndex + 1 : oldIndex;
    }

    static bool isFlacTier(std::string_view level) noexcept;
    static bool isImmersiveTier(std::string_view level) noexcept;

    /// Chinese display label (压缩/较好/更好/无损/高解析/高清环绕声/超清母带/杜比全景声).
    static QString displayLabel(std::string_view level);

    /// Infers actual audio quality tier from bitrate (bps) and container type.
    static std::optional<std::string_view> measureLevel(
        int64_t brBps, std::string_view container) noexcept;

    /// Floor-rounded bitrate text (e.g. "1411kbps"), or empty string if unavailable.
    static QString bitrateLabel(int64_t brBps);

    /// NetEase downgrade fallback sequence for the requested level.
    static std::vector<std::string_view> neteaseFallbackLadder(std::string_view level);

    /// Compares requested tier against catalog maxBrLevel (resolving aliases).
    static QualityStatus choiceStatus(
        std::string_view level,
        std::string_view songMaxLevel,
        std::string_view playableLevel = {},
        std::string_view verifiedLevel = {}) noexcept;

    /// Returns true if measured file may be below requested tier and catalog lookup is worthwhile.
    static bool needsSongCapability(
        std::string_view requested, int64_t brBps, std::string_view container) noexcept;

    /// Evaluates display tier and downgrade status from actual file parameters.
    static QualityVerdict assess(
        std::string_view requested,
        std::string_view granted,
        int64_t brBps,
        std::string_view container,
        std::string_view songMaxLevel = {},
        bool levelFromFile = false,
        std::string_view playableLevel = {}) noexcept;
};

} // namespace arris
