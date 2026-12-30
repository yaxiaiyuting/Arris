#pragma once

#include "Models.hpp"

#include <QJsonObject>
#include <QString>

#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <unordered_map>
#include <vector>

namespace arris {

enum class QueueMode : int {
    Cycle    = 0,
    Single   = 1,
    Shuffle  = 2,
    Line     = 3,
    Infinity = 4,
};

QString modeDisplayName(QueueMode mode);

enum class InsertOutcome : uint8_t {
    StartFresh = 0,
    AlreadyCurrent,
    AlreadyNext,
    Inserted,
    MovedToNext,
};

struct InsertResult {
    InsertOutcome outcome = InsertOutcome::StartFresh;
    int insertPos = -1;
    int currentIndex = -1;

    bool queueChanged() const noexcept {
        return outcome == InsertOutcome::StartFresh ||
               outcome == InsertOutcome::Inserted ||
               outcome == InsertOutcome::MovedToNext;
    }

    bool shouldStartPlayback() const noexcept {
        return outcome == InsertOutcome::StartFresh;
    }

    static constexpr bool shouldPreloadAfterInsert(QueueMode mode) noexcept {
        return mode != QueueMode::Single;
    }
};

struct PlayItemResult {
    int playIndex = -1;
    bool queueChanged = false;
    bool replayedCurrent = false;
};

/// Generates shuffle rounds pinning currentIndex at position 0 and dispersing
/// consecutive songs by primary artist ID using a Fenwick-tree weighted picker.
class ShuffleRound {
public:
    using ArtistKeyFn = std::function<std::optional<int64_t>(int)>;

    static std::vector<int> newRound(
        int size,
        int currentIndex,
        const ArtistKeyFn& keyOf,
        std::mt19937_64& rng);

    static std::vector<int> newRound(
        int size,
        int currentIndex,
        const ArtistKeyFn& keyOf);

    static std::vector<int> disperse(
        const std::vector<int>& order,
        const ArtistKeyFn& keyOf,
        std::mt19937_64& rng);

    /// Validates that order is a bijection covering [0, size).
    static bool isValidBijection(const std::vector<int>& order, int size) noexcept;
};

class QueueEngine {
public:
    QueueEngine();
    explicit QueueEngine(uint64_t rngSeed);

    // State accessors
    const std::vector<SongItem>& songs() const noexcept { return songs_; }
    int size() const noexcept { return static_cast<int>(songs_.size()); }
    bool empty() const noexcept { return songs_.empty(); }
    int currentIndex() const noexcept { return currentIndex_; }
    const SongItem* currentSong() const noexcept;
    QueueMode mode() const noexcept { return mode_; }
    QueueMode lastNonInfinityMode() const noexcept { return lastNonInfinityMode_; }
    bool isFmMode() const noexcept { return fmMode_; }
    const std::vector<int>& shuffleOrder() const noexcept { return shuffleOrder_; }
    int shufflePos() const noexcept { return shufflePos_; }
    const std::optional<std::vector<int>>& pendingRound() const noexcept { return pendingRound_; }

    int indexOfKey(const TrackKey& key) const;
    bool containsKey(const TrackKey& key) const;

    // Mode & FM management
    void setMode(QueueMode mode);
    QueueMode cycleMode();
    void setFmMode(bool enabled);

    // Queue mutations (ALL deduplicate by TrackKey(source, id))
    PlayItemResult playSongItem(const SongItem& song);
    void replaceQueueAndPlay(const std::vector<SongItem>& songs, int startIndex, bool enterFm = false);
    InsertResult insertNext(const SongItem& song);
    int insertAllNext(const std::vector<SongItem>& incoming);
    int appendToQueue(const SongItem& song);
    int appendAllToQueue(const std::vector<SongItem>& incoming);
    bool removeAt(int index);
    bool reorderByIndices(int from, int to);
    bool reorderByIdentity(const TrackKey& from, const TrackKey& to);
    void clear();

    // Cursor & shuffle helpers
    void setCurrentIndex(int index);
    bool wrapCursorToStart();
    void reshuffle();
    int preparePendingShuffleRound();

    /// Bijection-preserving patch for Shuffle order after a deduplicated insert/move.
    /// Returns std::nullopt if the existing shuffle order is inconsistent with the queues.
    static std::optional<std::vector<int>> shuffleAfterInsert(
        const std::vector<TrackKey>& oldKeys,
        const std::vector<TrackKey>& newKeys,
        const std::vector<int>& shuffled,
        int newCurrentIndex,
        int insertPos);

    // Navigation (pure query)
    int nextIndex(bool autoAdvance) const;
    int previousIndex() const;
    int peekNextIndex(bool allowCurrent = false) const;

    // Navigation (advances cursor & commits pending shuffle round if applicable)
    int advanceNext(bool autoAdvance);
    int movePrevious();

    // Persistence
    QJsonObject toJson() const;
    bool restoreFromJson(const QJsonObject& obj);
    static QueueEngine fromJson(const QJsonObject& obj);

private:
    struct KeyId {
        MusicSource source = MusicSource::Netease;
        int64_t id = -1;

        bool operator==(const KeyId& o) const noexcept {
            return source == o.source && id == o.id;
        }
    };

    struct KeyIdHash {
        size_t operator()(const KeyId& k) const noexcept {
            const size_t h1 = std::hash<uint8_t>{}(static_cast<uint8_t>(k.source));
            const size_t h2 = std::hash<int64_t>{}(k.id);
            return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
        }
    };

    static KeyId keyIdOf(const SongItem& song) noexcept {
        return KeyId{song.resolvedSource(), song.id};
    }

    static KeyId keyIdOf(const TrackKey& key) noexcept {
        return KeyId{key.source, key.id};
    }

    void rebuildIndexMap();
    std::vector<TrackKey> currentKeys() const;
    std::vector<int> buildNewRound(int currentIdx);
    void resetShuffle();
    void alignShufflePos(bool usePendingRound);
    std::optional<std::vector<int>> remapShuffleOrder(
        const std::vector<TrackKey>& oldKeys,
        const std::vector<TrackKey>& newKeys) const;

    std::vector<SongItem> songs_;
    std::unordered_map<KeyId, int, KeyIdHash> indexByKey_;
    int currentIndex_ = -1;
    QueueMode mode_ = QueueMode::Cycle;
    QueueMode lastNonInfinityMode_ = QueueMode::Cycle;
    bool fmMode_ = false;
    std::vector<int> shuffleOrder_;
    int shufflePos_ = 0;
    bool shuffleValid_ = false;
    std::optional<std::vector<int>> pendingRound_;
    bool pendingRoundValid_ = false;
    std::mt19937_64 rng_;
};

} // namespace arris
