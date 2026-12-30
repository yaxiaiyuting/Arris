#include "QualityLadder.hpp"

#include <algorithm>
#include <cctype>

namespace arris {

namespace {

bool equalsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return true;
}

} // namespace

int QualityLadder::indexOfLevel(std::string_view level) noexcept {
    for (int i = 0; i < LEVEL_COUNT; ++i) {
        if (LEVELS[static_cast<size_t>(i)] == level) return i;
    }
    return -1;
}

std::string_view QualityLadder::normalizeCapabilityLevel(std::string_view level) noexcept {
    if (level == "sky") return "jyeffect";
    return level;
}

int QualityLadder::indexForQuality(std::string_view level) noexcept {
    if (level.empty()) return -1;
    return indexOfLevel(normalizeCapabilityLevel(level));
}

std::string_view QualityLadder::defaultQualityForIndex(
    int idx, std::string_view fallback) noexcept {
    if (idx >= 0 && idx < LEVEL_COUNT) {
        return LEVELS[static_cast<size_t>(idx)];
    }
    return fallback;
}

bool QualityLadder::isFlacTier(std::string_view level) noexcept {
    return level == "lossless" || level == "hires" ||
           level == "jyeffect" || level == "jymaster" ||
           level == "sky";
}

bool QualityLadder::isImmersiveTier(std::string_view level) noexcept {
    return level == "dolby" || level == "jyeffect" || level == "sky";
}

QString QualityLadder::displayLabel(std::string_view level) {
    const std::string_view normalized = normalizeCapabilityLevel(level);
    if (normalized == "standard") return QStringLiteral("压缩");
    if (normalized == "higher")   return QStringLiteral("较好");
    if (normalized == "exhigh")   return QStringLiteral("更好");
    if (normalized == "lossless") return QStringLiteral("无损");
    if (normalized == "hires")    return QStringLiteral("高解析");
    if (normalized == "jyeffect") return QStringLiteral("高清环绕声");
    if (normalized == "jymaster") return QStringLiteral("超清母带");
    if (normalized == "dolby")    return QStringLiteral("杜比全景声");
    return {};
}

std::optional<std::string_view> QualityLadder::measureLevel(
    int64_t brBps, std::string_view container) noexcept {
    if (equalsIgnoreCaseAscii(container, "mp4")) {
        return std::string_view{"dolby"};
    }
    if (equalsIgnoreCaseAscii(container, "flac")) {
        if (brBps >= MASTER_BR_BPS)   return std::string_view{"jymaster"};
        if (brBps >= HIRES_BR_BPS)    return std::string_view{"hires"};
        if (brBps >= LOSSLESS_BR_BPS) return std::string_view{"lossless"};
        return std::nullopt;
    }
    if (equalsIgnoreCaseAscii(container, "mp3")) {
        if (brBps >= EXHIGH_BR_BPS) return std::string_view{"exhigh"};
        if (brBps >= HIGHER_BR_BPS) return std::string_view{"higher"};
        if (brBps > 0)              return std::string_view{"standard"};
        return std::nullopt;
    }
    return std::nullopt;
}

QString QualityLadder::bitrateLabel(int64_t brBps) {
    const int64_t kbps = brBps / 1000;
    if (kbps <= 0) return {};
    return QString::number(kbps) + QStringLiteral("kbps");
}

std::vector<std::string_view> QualityLadder::neteaseFallbackLadder(std::string_view level) {
    const std::string_view normalized = normalizeCapabilityLevel(level);
    if (normalized == "dolby") {
        return {"dolby", "jymaster", "jyeffect", "hires", "lossless", "exhigh", "higher", "standard"};
    }
    if (normalized == "jymaster") {
        return {"jymaster", "hires", "lossless", "exhigh", "higher", "standard"};
    }
    if (normalized == "jyeffect") {
        return {"jyeffect", "hires", "lossless", "exhigh", "higher", "standard"};
    }
    if (normalized == "hires") {
        return {"hires", "lossless", "exhigh", "higher", "standard"};
    }
    if (normalized == "lossless") {
        return {"lossless", "exhigh", "higher", "standard"};
    }
    if (normalized == "exhigh") {
        return {"exhigh", "higher", "standard"};
    }
    if (normalized == "higher") {
        return {"higher", "standard"};
    }
    return {"standard"};
}

QualityStatus QualityLadder::choiceStatus(
    std::string_view level,
    std::string_view songMaxLevel,
    std::string_view playableLevel,
    std::string_view verifiedLevel) noexcept {
    if (!verifiedLevel.empty() && level == verifiedLevel) {
        return QualityStatus::Normal;
    }
    const int requested = indexForQuality(level);
    if (requested < 0) return QualityStatus::Normal;

    const int catalog = indexForQuality(songMaxLevel);
    if (catalog >= 0 && catalog < requested) {
        return QualityStatus::SongLacksTier;
    }

    if (!playableLevel.empty()) {
        const int playable = (playableLevel == "none") ? -1 : indexForQuality(playableLevel);
        if (catalog >= 0 && (playableLevel == "none" || (playable >= 0 && playable < requested))) {
            return QualityStatus::NoEntitlement;
        }
    }

    return QualityStatus::Normal;
}

bool QualityLadder::needsSongCapability(
    std::string_view requested, int64_t brBps, std::string_view container) noexcept {
    const auto measured = measureLevel(brBps, container);
    if (!measured) return false;
    const int measuredIdx = indexForQuality(*measured);
    const int requestedIdx = indexForQuality(requested);
    if (measuredIdx < 0 || requestedIdx < 0) return false;
    if (measuredIdx >= requestedIdx) return false;
    const int losslessIdx = indexOfLevel("lossless");
    if (isImmersiveTier(requested) && measuredIdx >= losslessIdx) return false;
    return true;
}

QualityVerdict QualityLadder::assess(
    std::string_view requested,
    std::string_view granted,
    int64_t brBps,
    std::string_view container,
    std::string_view songMaxLevel,
    bool levelFromFile,
    std::string_view playableLevel) noexcept {
    const int rawRequestedIdx = indexForQuality(requested);
    const int requestedIdx = rawRequestedIdx >= 0 ? rawRequestedIdx : 0;
    const int grantedIdx = indexForQuality(granted);
    const auto measured = measureLevel(brBps, container);
    const int measuredIdx = measured ? indexForQuality(*measured) : -1;

    const int floorIdx = grantedIdx >= 0 ? grantedIdx : requestedIdx;
    const int displayIdx = (measuredIdx >= 0)
        ? std::clamp(measuredIdx, 0, LEVEL_COUNT - 1)
        : std::clamp(floorIdx, 0, std::max(requestedIdx, 0));

    const int losslessIdx = indexOfLevel("lossless");
    const bool knownDowngrade = (measuredIdx >= 0)
        ? (measuredIdx < requestedIdx && !(isImmersiveTier(requested) && measuredIdx >= losslessIdx))
        : (levelFromFile && grantedIdx >= 0 && grantedIdx < requestedIdx);

    QualityStatus status = QualityStatus::Normal;
    if (knownDowngrade) {
        const QualityStatus inferred = choiceStatus(requested, songMaxLevel, playableLevel);
        status = (inferred != QualityStatus::Normal) ? inferred : QualityStatus::Downgraded;
    }

    return QualityVerdict{displayIdx, status};
}

} // namespace arris
