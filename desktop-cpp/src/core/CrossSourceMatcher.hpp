#pragma once

#include "Models.hpp"

#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace arris {

class NameNormalizer {
public:
    static QString toHalfWidth(const QString& text);
    static QString foldTraditionalChinese(const QString& text);
    static QString stripBrackets(const QString& text);

    // NFKC -> Traditional->Simplified CJK fold -> strip brackets & hyphenated edition suffixes
    // -> lowercase -> strip version words -> strip punctuation/spaces.
    static QString normalize(const QString& text);
    static QString normalizeLoose(const QString& text);

    // Returns any subset of {"instrumental", "live", "remix", "acoustic", "cover", "demo"}.
    static QSet<QString> editionKinds(const QString& text);

    static bool sameName(const QString& a, const QString& b);
    static bool artistsOverlap(const QStringList& a, const QStringList& b);
    static bool artistsOverlap(const std::vector<ArtistItem>& a, const std::vector<ArtistItem>& b);
};

class CrossSourceMatcher {
public:
    static constexpr int64_t kDurationToleranceMs = 10000;
    static constexpr int64_t kDurationTightMs = 2000;
    static constexpr double kMinMatchScore = 0.55;

    // NetEase <-> QQ only. Returns 0.0 when rejected, (0.0, 1.0] when matched.
    static double scoreMatch(const SongItem& target, const SongItem& candidate);

    static std::optional<SongItem> findBestMatch(const SongItem& target,
                                                 const std::vector<SongItem>& candidates,
                                                 double* outScore = nullptr);
};

} // namespace arris
