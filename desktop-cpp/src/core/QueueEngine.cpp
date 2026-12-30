#include "QueueEngine.hpp"

#include <QJsonArray>

#include <algorithm>
#include <bit>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

namespace arris {

namespace {

class FenwickBuckets {
public:
    explicit FenwickBuckets(const std::vector<std::vector<int>>& buckets)
        : counts_(buckets.size() + 1, 0),
          highestStep_(buckets.empty() ? 0 : std::bit_floor(buckets.size())) {
        for (size_t slot = 1; slot <= buckets.size(); ++slot) {
            counts_[slot] += static_cast<int>(buckets[slot - 1].size());
            const size_t parent = slot + (slot & (~slot + 1));
            if (parent < counts_.size()) {
                counts_[parent] += counts_[slot];
            }
        }
    }

    int countBefore(int bucket) const noexcept {
        int total = 0;
        for (size_t slot = static_cast<size_t>(bucket); slot > 0; slot -= (slot & (~slot + 1))) {
            total += counts_[slot];
        }
        return total;
    }

    int bucketAt(int rank) const noexcept {
        size_t prefix = 0;
        int remainingRank = rank;
        for (size_t step = highestStep_; step > 0; step >>= 1) {
            const size_t next = prefix + step;
            if (next < counts_.size() && counts_[next] <= remainingRank) {
                prefix = next;
                remainingRank -= counts_[next];
            }
        }
        return static_cast<int>(prefix);
    }

    void removeOne(int bucket) noexcept {
        for (size_t slot = static_cast<size_t>(bucket) + 1; slot < counts_.size(); slot += (slot & (~slot + 1))) {
            counts_[slot]--;
        }
    }

private:
    std::vector<int> counts_;
    size_t highestStep_ = 0;
};

int randomInt(std::mt19937_64& rng, int upperExclusive) {
    std::uniform_int_distribution<int> dist(0, upperExclusive - 1);
    return dist(rng);
}

bool isValidModeInt(int value) noexcept {
    return value >= static_cast<int>(QueueMode::Cycle) &&
           value <= static_cast<int>(QueueMode::Infinity);
}

} // namespace

QString modeDisplayName(QueueMode mode) {
    switch (mode) {
        case QueueMode::Cycle:    return QStringLiteral("列表循环");
        case QueueMode::Single:   return QStringLiteral("单曲循环");
        case QueueMode::Shuffle:  return QStringLiteral("随机播放");
        case QueueMode::Line:     return QStringLiteral("顺序播放");
        case QueueMode::Infinity: return QStringLiteral("无限续播");
    }
    return QStringLiteral("列表循环");
}

// ---------------------------------------------------------------------------
// ShuffleRound
// ---------------------------------------------------------------------------
std::vector<int> ShuffleRound::newRound(
    int size,
    int currentIndex,
    const ArtistKeyFn& keyOf,
    std::mt19937_64& rng) {
    if (size <= 0) return {};
    const int current = std::clamp(currentIndex, 0, size - 1);
    std::vector<int> order;
    order.reserve(static_cast<size_t>(size));
    for (int i = 0; i < size; ++i) {
        if (i != current) order.push_back(i);
    }
    std::shuffle(order.begin(), order.end(), rng);
    order.insert(order.begin(), current);
    return disperse(order, keyOf, rng);
}

std::vector<int> ShuffleRound::newRound(
    int size,
    int currentIndex,
    const ArtistKeyFn& keyOf) {
    std::random_device rd;
    std::mt19937_64 rng((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
    return newRound(size, currentIndex, keyOf, rng);
}

std::vector<int> ShuffleRound::disperse(
    const std::vector<int>& order,
    const ArtistKeyFn& keyOf,
    std::mt19937_64& rng) {
    if (order.size() < 3) return order;

    const int head = order[0];

    struct BucketInfo {
        std::optional<int64_t> artistId;
        std::vector<int> songs;
    };

    std::vector<BucketInfo> bucketInfos;
    std::vector<std::vector<int>> songLists;
    std::unordered_map<int64_t, int> knownBucketByArtist;
    int nullBucketIdx = -1;

    for (size_t i = 1; i < order.size(); ++i) {
        const int idx = order[i];
        const std::optional<int64_t> artist = keyOf ? keyOf(idx) : std::nullopt;
        int bucketIdx = -1;
        if (!artist.has_value()) {
            if (nullBucketIdx < 0) {
                nullBucketIdx = static_cast<int>(bucketInfos.size());
                bucketInfos.push_back(BucketInfo{std::nullopt, {}});
            }
            bucketIdx = nullBucketIdx;
        } else {
            const auto it = knownBucketByArtist.find(*artist);
            if (it == knownBucketByArtist.end()) {
                bucketIdx = static_cast<int>(bucketInfos.size());
                knownBucketByArtist.emplace(*artist, bucketIdx);
                bucketInfos.push_back(BucketInfo{*artist, {}});
            } else {
                bucketIdx = it->second;
            }
        }
        bucketInfos[static_cast<size_t>(bucketIdx)].songs.push_back(idx);
    }

    songLists.reserve(bucketInfos.size());
    for (const auto& info : bucketInfos) {
        songLists.push_back(info.songs);
    }

    FenwickBuckets weights(songLists);

    std::vector<int> out;
    out.reserve(order.size());
    out.push_back(head);

    int previous = -1;
    if (keyOf) {
        if (const auto headArtist = keyOf(head); headArtist.has_value()) {
            const auto it = knownBucketByArtist.find(*headArtist);
            if (it != knownBucketByArtist.end()) previous = it->second;
        }
    }

    for (int remaining = static_cast<int>(order.size()) - 1; remaining >= 1; --remaining) {
        const int half = remaining / 2;
        const int middle = weights.bucketAt(half);
        const int excluded = (previous >= 0)
            ? static_cast<int>(songLists[static_cast<size_t>(previous)].size())
            : 0;

        int chosen = 0;
        if (middle != previous &&
            bucketInfos[static_cast<size_t>(middle)].artistId.has_value() &&
            static_cast<int>(songLists[static_cast<size_t>(middle)].size()) > half) {
            chosen = middle;
        } else if (excluded == remaining) {
            chosen = previous;
        } else {
            const int rank = randomInt(rng, remaining - excluded);
            const int excludedStart = (excluded > 0) ? weights.countBefore(previous) : remaining;
            chosen = weights.bucketAt(rank < excludedStart ? rank : rank + excluded);
        }

        auto& songs = songLists[static_cast<size_t>(chosen)];
        const int pick = randomInt(rng, static_cast<int>(songs.size()));
        out.push_back(songs[static_cast<size_t>(pick)]);
        songs[static_cast<size_t>(pick)] = songs.back();
        songs.pop_back();
        weights.removeOne(chosen);
        previous = bucketInfos[static_cast<size_t>(chosen)].artistId.has_value() ? chosen : -1;
    }

    return out;
}

bool ShuffleRound::isValidBijection(const std::vector<int>& order, int size) noexcept {
    if (size < 0 || static_cast<int>(order.size()) != size) return false;
    if (size == 0) return true;
    std::vector<uint8_t> seen(static_cast<size_t>(size), 0);
    for (int idx : order) {
        if (idx < 0 || idx >= size) return false;
        if (seen[static_cast<size_t>(idx)] != 0) return false;
        seen[static_cast<size_t>(idx)] = 1;
    }
    return true;
}

// ---------------------------------------------------------------------------
// QueueEngine
// ---------------------------------------------------------------------------
QueueEngine::QueueEngine() {
    std::random_device rd;
    rng_.seed((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
}

QueueEngine::QueueEngine(uint64_t rngSeed) : rng_(rngSeed) {}

const SongItem* QueueEngine::currentSong() const noexcept {
    if (currentIndex_ < 0 || currentIndex_ >= static_cast<int>(songs_.size())) return nullptr;
    return &songs_[static_cast<size_t>(currentIndex_)];
}

void QueueEngine::rebuildIndexMap() {
    indexByKey_.clear();
    indexByKey_.reserve(songs_.size() * 2 + 1);
    for (size_t i = 0; i < songs_.size(); ++i) {
        indexByKey_.emplace(keyIdOf(songs_[i]), static_cast<int>(i));
    }
}

int QueueEngine::indexOfKey(const TrackKey& key) const {
    const auto it = indexByKey_.find(keyIdOf(key));
    return it != indexByKey_.end() ? it->second : -1;
}

bool QueueEngine::containsKey(const TrackKey& key) const {
    return indexByKey_.find(keyIdOf(key)) != indexByKey_.end();
}

std::vector<TrackKey> QueueEngine::currentKeys() const {
    std::vector<TrackKey> keys;
    keys.reserve(songs_.size());
    for (const auto& s : songs_) {
        keys.push_back(TrackKey{s.resolvedSource(), s.id, std::nullopt, std::nullopt});
    }
    return keys;
}

std::vector<int> QueueEngine::buildNewRound(int currentIdx) {
    return ShuffleRound::newRound(
        static_cast<int>(songs_.size()),
        currentIdx,
        [this](int idx) -> std::optional<int64_t> {
            if (idx < 0 || idx >= static_cast<int>(songs_.size())) return std::nullopt;
            const auto& artists = songs_[static_cast<size_t>(idx)].artists;
            if (artists.empty()) return std::nullopt;
            return artists.front().id;
        },
        rng_);
}

void QueueEngine::resetShuffle() {
    shuffleOrder_.clear();
    shufflePos_ = 0;
    shuffleValid_ = false;
    pendingRound_.reset();
    pendingRoundValid_ = false;
}

void QueueEngine::reshuffle() {
    if (songs_.empty()) {
        resetShuffle();
        return;
    }
    const int anchor = (currentIndex_ >= 0 && currentIndex_ < static_cast<int>(songs_.size()))
        ? currentIndex_
        : 0;
    shuffleOrder_ = buildNewRound(anchor);
    shufflePos_ = 0;
    shuffleValid_ = (static_cast<int>(shuffleOrder_.size()) == static_cast<int>(songs_.size()));
    pendingRound_.reset();
    pendingRoundValid_ = false;
}

void QueueEngine::alignShufflePos(bool usePendingRound) {
    if (songs_.empty()) {
        resetShuffle();
        return;
    }
    if (usePendingRound && pendingRound_.has_value() && pendingRoundValid_ &&
        static_cast<int>(pendingRound_->size()) == static_cast<int>(songs_.size())) {
        const auto it = std::find(pendingRound_->begin(), pendingRound_->end(), currentIndex_);
        if (it != pendingRound_->end()) {
            shuffleOrder_ = std::move(*pendingRound_);
            pendingRound_.reset();
            pendingRoundValid_ = false;
            shuffleValid_ = true;
            shufflePos_ = static_cast<int>(std::distance(shuffleOrder_.begin(), it));
            return;
        }
    }
    pendingRound_.reset();
    pendingRoundValid_ = false;
    if (!shuffleValid_ || static_cast<int>(shuffleOrder_.size()) != static_cast<int>(songs_.size())) {
        if (!ShuffleRound::isValidBijection(shuffleOrder_, static_cast<int>(songs_.size()))) {
            reshuffle();
            return;
        }
        shuffleValid_ = true;
    }
    const auto it = std::find(shuffleOrder_.begin(), shuffleOrder_.end(), currentIndex_);
    if (it != shuffleOrder_.end()) {
        shufflePos_ = static_cast<int>(std::distance(shuffleOrder_.begin(), it));
    } else {
        reshuffle();
    }
}

void QueueEngine::setMode(QueueMode mode) {
    if (mode != QueueMode::Infinity) {
        lastNonInfinityMode_ = mode;
    }
    mode_ = mode;
    if (mode_ == QueueMode::Shuffle) {
        reshuffle();
    } else {
        resetShuffle();
    }
}

QueueMode QueueEngine::cycleMode() {
    fmMode_ = false;
    const int nextVal = (static_cast<int>(mode_) + 1) % 5;
    setMode(static_cast<QueueMode>(nextVal));
    return mode_;
}

void QueueEngine::setFmMode(bool enabled) {
    if (enabled) {
        fmMode_ = true;
        if (mode_ != QueueMode::Infinity) {
            lastNonInfinityMode_ = mode_;
        }
        setMode(QueueMode::Infinity);
    } else {
        fmMode_ = false;
        if (mode_ == QueueMode::Infinity) {
            setMode(lastNonInfinityMode_);
        }
    }
}

std::optional<std::vector<int>> QueueEngine::shuffleAfterInsert(
    const std::vector<TrackKey>& oldKeys,
    const std::vector<TrackKey>& newKeys,
    const std::vector<int>& shuffled,
    int newCurrentIndex,
    int insertPos) {
    if (shuffled.empty()) return std::nullopt;
    const int newSize = static_cast<int>(newKeys.size());
    if (insertPos < 0 || insertPos >= newSize) return std::nullopt;
    if (newCurrentIndex < 0 || newCurrentIndex >= newSize) return std::nullopt;

    std::unordered_map<TrackKey, int, TrackKeyHash> posByKey;
    posByKey.reserve(newKeys.size() * 2);
    for (int i = 0; i < newSize; ++i) {
        posByKey.emplace(newKeys[static_cast<size_t>(i)], i);
    }

    std::vector<int> shifted;
    shifted.reserve(shuffled.size());
    for (int oldIdx : shuffled) {
        if (oldIdx < 0 || oldIdx >= static_cast<int>(oldKeys.size())) return std::nullopt;
        const auto it = posByKey.find(oldKeys[static_cast<size_t>(oldIdx)]);
        if (it == posByKey.end()) return std::nullopt;
        if (it->second == insertPos) continue;
        shifted.push_back(it->second);
    }

    const auto curIt = std::find(shifted.begin(), shifted.end(), newCurrentIndex);
    if (curIt == shifted.end()) return std::nullopt;

    std::vector<int> out;
    out.reserve(shifted.size() + 1);
    const size_t curPos = static_cast<size_t>(std::distance(shifted.begin(), curIt));
    out.insert(out.end(), shifted.begin(), shifted.begin() + static_cast<std::ptrdiff_t>(curPos + 1));
    out.push_back(insertPos);
    out.insert(out.end(), shifted.begin() + static_cast<std::ptrdiff_t>(curPos + 1), shifted.end());

    if (!ShuffleRound::isValidBijection(out, newSize)) return std::nullopt;
    return out;
}

std::optional<std::vector<int>> QueueEngine::remapShuffleOrder(
    const std::vector<TrackKey>& oldKeys,
    const std::vector<TrackKey>& newKeys) const {
    if (shuffleOrder_.empty() || newKeys.empty()) return std::nullopt;

    std::unordered_map<TrackKey, int, TrackKeyHash> posByKey;
    posByKey.reserve(newKeys.size() * 2);
    for (int i = 0; i < static_cast<int>(newKeys.size()); ++i) {
        posByKey.emplace(newKeys[static_cast<size_t>(i)], i);
    }

    std::vector<int> out;
    out.reserve(newKeys.size());
    for (int oldIdx : shuffleOrder_) {
        if (oldIdx < 0 || oldIdx >= static_cast<int>(oldKeys.size())) return std::nullopt;
        const auto it = posByKey.find(oldKeys[static_cast<size_t>(oldIdx)]);
        if (it == posByKey.end()) continue;
        out.push_back(it->second);
    }

    if (!ShuffleRound::isValidBijection(out, static_cast<int>(newKeys.size()))) {
        return std::nullopt;
    }
    return out;
}

PlayItemResult QueueEngine::playSongItem(const SongItem& song) {
    const KeyId newKey = keyIdOf(song);

    if (songs_.empty() || currentIndex_ < 0 || currentIndex_ >= static_cast<int>(songs_.size())) {
        songs_.clear();
        songs_.push_back(song);
        rebuildIndexMap();
        currentIndex_ = 0;
        if (mode_ == QueueMode::Shuffle) {
            reshuffle();
        } else {
            resetShuffle();
        }
        return PlayItemResult{0, true, false};
    }

    const KeyId currentKey = keyIdOf(songs_[static_cast<size_t>(currentIndex_)]);
    if (newKey == currentKey) {
        // Replay in place; update metadata snapshot without disturbing queue or order.
        songs_[static_cast<size_t>(currentIndex_)] = song;
        return PlayItemResult{currentIndex_, false, true};
    }

    const bool trackShuffle = (mode_ == QueueMode::Shuffle);
    const std::vector<TrackKey> oldKeys = trackShuffle ? currentKeys() : std::vector<TrackKey>{};

    std::vector<SongItem> filtered;
    filtered.reserve(songs_.size());
    int relocated = -1;
    for (auto& existing : songs_) {
        const KeyId ek = keyIdOf(existing);
        if (ek == newKey) continue;
        if (ek == currentKey && relocated < 0) {
            relocated = static_cast<int>(filtered.size());
        }
        filtered.push_back(std::move(existing));
    }

    if (relocated < 0) relocated = 0;
    const int insertPos = std::clamp(relocated + 1, 0, static_cast<int>(filtered.size()));
    filtered.insert(filtered.begin() + insertPos, song);

    songs_ = std::move(filtered);
    rebuildIndexMap();
    currentIndex_ = insertPos;

    if (trackShuffle) {
        const std::vector<TrackKey> newKeys = currentKeys();
        auto patched = shuffleAfterInsert(oldKeys, newKeys, shuffleOrder_, relocated, insertPos);
        if (patched) {
            shuffleOrder_ = std::move(*patched);
            shuffleValid_ = true;
            pendingRound_.reset();
            pendingRoundValid_ = false;
            alignShufflePos(false);
        } else {
            reshuffle();
        }
    } else {
        resetShuffle();
    }

    return PlayItemResult{currentIndex_, true, false};
}

void QueueEngine::replaceQueueAndPlay(
    const std::vector<SongItem>& songs, int startIndex, bool enterFm) {
    if (enterFm) {
        fmMode_ = true;
        if (mode_ != QueueMode::Infinity) {
            lastNonInfinityMode_ = mode_;
        }
        mode_ = QueueMode::Infinity;
        resetShuffle();
    } else {
        fmMode_ = false;
        if (mode_ == QueueMode::Infinity) {
            mode_ = lastNonInfinityMode_;
        }
    }

    std::vector<SongItem> deduped;
    deduped.reserve(songs.size());
    indexByKey_.clear();
    indexByKey_.reserve(songs.size() * 2 + 1);

    int mappedStart = -1;
    for (int i = 0; i < static_cast<int>(songs.size()); ++i) {
        const auto& s = songs[static_cast<size_t>(i)];
        const KeyId k = keyIdOf(s);
        auto [it, inserted] = indexByKey_.emplace(k, static_cast<int>(deduped.size()));
        if (inserted) {
            deduped.push_back(s);
        }
        if (i == startIndex) {
            mappedStart = it->second;
        }
    }

    songs_ = std::move(deduped);
    if (songs_.empty()) {
        currentIndex_ = -1;
        resetShuffle();
        return;
    }

    if (mappedStart < 0) {
        mappedStart = std::clamp(startIndex, 0, static_cast<int>(songs_.size()) - 1);
    }
    currentIndex_ = mappedStart;

    if (mode_ == QueueMode::Shuffle) {
        reshuffle();
    } else {
        resetShuffle();
    }
}

InsertResult QueueEngine::insertNext(const SongItem& song) {
    const KeyId newKey = keyIdOf(song);

    // Empty queue or invalid current index -> append deduped and start playing it.
    if (currentIndex_ < 0 || currentIndex_ >= static_cast<int>(songs_.size())) {
        std::vector<SongItem> rest;
        rest.reserve(songs_.size() + 1);
        for (auto& s : songs_) {
            if (!(keyIdOf(s) == newKey)) rest.push_back(std::move(s));
        }
        rest.push_back(song);
        songs_ = std::move(rest);
        rebuildIndexMap();
        currentIndex_ = static_cast<int>(songs_.size()) - 1;
        if (mode_ == QueueMode::Shuffle) {
            reshuffle();
        } else {
            resetShuffle();
        }
        return InsertResult{InsertOutcome::StartFresh, currentIndex_, currentIndex_};
    }

    const KeyId currentKey = keyIdOf(songs_[static_cast<size_t>(currentIndex_)]);
    if (newKey == currentKey) {
        return InsertResult{InsertOutcome::AlreadyCurrent, -1, currentIndex_};
    }

    const auto existingIt = indexByKey_.find(newKey);
    const int existingIndex = (existingIt != indexByKey_.end()) ? existingIt->second : -1;
    if (existingIndex == currentIndex_ + 1 &&
        (mode_ != QueueMode::Shuffle || nextIndex(true) == existingIndex)) {
        return InsertResult{InsertOutcome::AlreadyNext, existingIndex, currentIndex_};
    }

    const bool trackShuffle = (mode_ == QueueMode::Shuffle);
    const std::vector<TrackKey> oldKeys = trackShuffle ? currentKeys() : std::vector<TrackKey>{};

    std::vector<SongItem> filtered;
    filtered.reserve(songs_.size() + (existingIndex >= 0 ? 0 : 1));
    int relocated = -1;
    for (auto& s : songs_) {
        const KeyId sk = keyIdOf(s);
        if (sk == newKey) continue;
        if (sk == currentKey && relocated < 0) {
            relocated = static_cast<int>(filtered.size());
        }
        filtered.push_back(std::move(s));
    }

    if (relocated < 0) relocated = 0;
    const int insertPos = std::clamp(relocated + 1, 0, static_cast<int>(filtered.size()));
    filtered.insert(filtered.begin() + insertPos, song);

    songs_ = std::move(filtered);
    rebuildIndexMap();
    currentIndex_ = relocated;

    if (trackShuffle) {
        const std::vector<TrackKey> newKeys = currentKeys();
        auto patched = shuffleAfterInsert(oldKeys, newKeys, shuffleOrder_, currentIndex_, insertPos);
        if (patched) {
            shuffleOrder_ = std::move(*patched);
            shuffleValid_ = true;
            pendingRound_.reset();
            pendingRoundValid_ = false;
            alignShufflePos(false);
        } else {
            reshuffle();
        }
    }

    const InsertOutcome outcome = (existingIndex >= 0)
        ? InsertOutcome::MovedToNext
        : InsertOutcome::Inserted;
    return InsertResult{outcome, insertPos, currentIndex_};
}

int QueueEngine::insertAllNext(const std::vector<SongItem>& incoming) {
    if (incoming.empty()) return 0;

    std::vector<SongItem> dedupedIncoming;
    std::unordered_set<KeyId, KeyIdHash> incomingKeys;
    dedupedIncoming.reserve(incoming.size());
    incomingKeys.reserve(incoming.size() * 2);

    const bool hasCurrent = (currentIndex_ >= 0 && currentIndex_ < static_cast<int>(songs_.size()));
    const KeyId currentKey = hasCurrent
        ? keyIdOf(songs_[static_cast<size_t>(currentIndex_)])
        : KeyId{};

    for (const auto& s : incoming) {
        const KeyId k = keyIdOf(s);
        if (hasCurrent && k == currentKey) continue;
        if (incomingKeys.insert(k).second) {
            dedupedIncoming.push_back(s);
        }
    }
    if (dedupedIncoming.empty()) return 0;

    if (!hasCurrent) {
        songs_ = std::move(dedupedIncoming);
        rebuildIndexMap();
        currentIndex_ = 0;
        if (mode_ == QueueMode::Shuffle) {
            reshuffle();
        } else {
            resetShuffle();
        }
        return static_cast<int>(songs_.size());
    }

    std::vector<SongItem> filtered;
    filtered.reserve(songs_.size() + dedupedIncoming.size());
    int relocated = -1;
    for (auto& s : songs_) {
        const KeyId k = keyIdOf(s);
        if (incomingKeys.find(k) != incomingKeys.end()) continue;
        if (k == currentKey && relocated < 0) {
            relocated = static_cast<int>(filtered.size());
        }
        filtered.push_back(std::move(s));
    }

    if (relocated < 0) relocated = 0;
    const int insertPos = std::clamp(relocated + 1, 0, static_cast<int>(filtered.size()));
    filtered.insert(filtered.begin() + insertPos, dedupedIncoming.begin(), dedupedIncoming.end());

    songs_ = std::move(filtered);
    rebuildIndexMap();
    currentIndex_ = relocated;
    if (mode_ == QueueMode::Shuffle) {
        reshuffle();
    }
    return static_cast<int>(dedupedIncoming.size());
}

int QueueEngine::appendToQueue(const SongItem& song) {
    const KeyId k = keyIdOf(song);
    if (indexByKey_.find(k) != indexByKey_.end()) return 0;

    const bool wasEmpty = songs_.empty();
    const int newIdx = static_cast<int>(songs_.size());
    songs_.push_back(song);
    indexByKey_.emplace(k, newIdx);
    if (wasEmpty || currentIndex_ < 0) {
        currentIndex_ = 0;
        if (mode_ == QueueMode::Shuffle) {
            reshuffle();
        }
        return 1;
    }

    if (mode_ == QueueMode::Shuffle) {
        if (shuffleValid_ && static_cast<int>(shuffleOrder_.size()) == newIdx) {
            shuffleOrder_.push_back(newIdx);
            pendingRound_.reset();
            pendingRoundValid_ = false;
        } else {
            reshuffle();
        }
    }
    return 1;
}

int QueueEngine::appendAllToQueue(const std::vector<SongItem>& incoming) {
    if (incoming.empty()) return 0;

    const int oldSize = static_cast<int>(songs_.size());
    int added = 0;
    for (const auto& s : incoming) {
        const KeyId k = keyIdOf(s);
        if (indexByKey_.emplace(k, static_cast<int>(songs_.size())).second) {
            songs_.push_back(s);
            ++added;
        }
    }
    if (added == 0) return 0;

    if (oldSize == 0 || currentIndex_ < 0) {
        currentIndex_ = 0;
        if (mode_ == QueueMode::Shuffle) {
            reshuffle();
        }
        return added;
    }

    if (mode_ == QueueMode::Shuffle) {
        if (shuffleValid_ && static_cast<int>(shuffleOrder_.size()) == oldSize) {
            for (int i = oldSize; i < static_cast<int>(songs_.size()); ++i) {
                shuffleOrder_.push_back(i);
            }
            pendingRound_.reset();
            pendingRoundValid_ = false;
        } else {
            reshuffle();
        }
    }
    return added;
}

bool QueueEngine::removeAt(int index) {
    if (index < 0 || index >= static_cast<int>(songs_.size())) return false;

    const bool hadValidCurrent = (currentIndex_ >= 0 && currentIndex_ < static_cast<int>(songs_.size()));
    const KeyId currentKey = hadValidCurrent
        ? keyIdOf(songs_[static_cast<size_t>(currentIndex_)])
        : KeyId{};
    const int oldCurrent = currentIndex_;
    const std::vector<TrackKey> oldKeys = (mode_ == QueueMode::Shuffle) ? currentKeys() : std::vector<TrackKey>{};

    songs_.erase(songs_.begin() + index);
    rebuildIndexMap();

    if (songs_.empty()) {
        currentIndex_ = -1;
        resetShuffle();
        return true;
    }

    if (!hadValidCurrent) {
        currentIndex_ = -1;
    } else {
        const auto relIt = indexByKey_.find(currentKey);
        if (relIt != indexByKey_.end()) {
            currentIndex_ = relIt->second;
        } else {
            currentIndex_ = std::min(oldCurrent, static_cast<int>(songs_.size()) - 1);
        }
    }

    if (mode_ == QueueMode::Shuffle) {
        const std::vector<TrackKey> newKeys = currentKeys();
        auto remapped = remapShuffleOrder(oldKeys, newKeys);
        if (remapped) {
            shuffleOrder_ = std::move(*remapped);
            shuffleValid_ = true;
            pendingRound_.reset();
            pendingRoundValid_ = false;
            alignShufflePos(false);
        } else {
            reshuffle();
        }
    }

    return true;
}

bool QueueEngine::reorderByIndices(int from, int to) {
    const int n = static_cast<int>(songs_.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return false;

    const bool hadValidCurrent = (currentIndex_ >= 0 && currentIndex_ < n);
    const KeyId currentKey = hadValidCurrent
        ? keyIdOf(songs_[static_cast<size_t>(currentIndex_)])
        : KeyId{};
    const std::vector<TrackKey> oldKeys = (mode_ == QueueMode::Shuffle) ? currentKeys() : std::vector<TrackKey>{};

    SongItem moved = std::move(songs_[static_cast<size_t>(from)]);
    songs_.erase(songs_.begin() + from);
    songs_.insert(songs_.begin() + to, std::move(moved));
    rebuildIndexMap();

    if (hadValidCurrent) {
        const auto relIt = indexByKey_.find(currentKey);
        currentIndex_ = (relIt != indexByKey_.end()) ? relIt->second : currentIndex_;
    }

    if (mode_ == QueueMode::Shuffle) {
        const std::vector<TrackKey> newKeys = currentKeys();
        auto remapped = remapShuffleOrder(oldKeys, newKeys);
        if (remapped) {
            shuffleOrder_ = std::move(*remapped);
            shuffleValid_ = true;
            pendingRound_.reset();
            pendingRoundValid_ = false;
            alignShufflePos(false);
        } else {
            reshuffle();
        }
    }

    return true;
}

bool QueueEngine::reorderByIdentity(const TrackKey& from, const TrackKey& to) {
    const int fromIdx = indexOfKey(from);
    const int toIdx = indexOfKey(to);
    if (fromIdx < 0 || toIdx < 0 || fromIdx == toIdx) return false;
    return reorderByIndices(fromIdx, toIdx);
}

void QueueEngine::clear() {
    songs_.clear();
    indexByKey_.clear();
    currentIndex_ = -1;
    resetShuffle();
}

void QueueEngine::setCurrentIndex(int index) {
    if (songs_.empty()) {
        currentIndex_ = -1;
        resetShuffle();
        return;
    }
    currentIndex_ = std::clamp(index, 0, static_cast<int>(songs_.size()) - 1);
    if (mode_ == QueueMode::Shuffle) {
        alignShufflePos(false);
    }
}

bool QueueEngine::wrapCursorToStart() {
    if (songs_.empty()) {
        currentIndex_ = -1;
        return false;
    }
    currentIndex_ = 0;
    if (mode_ == QueueMode::Shuffle) {
        alignShufflePos(false);
    } else {
        pendingRound_.reset();
        pendingRoundValid_ = false;
    }
    return true;
}

int QueueEngine::preparePendingShuffleRound() {
    if (songs_.empty() || mode_ != QueueMode::Shuffle) return -1;
    if (songs_.size() == 1) {
        pendingRound_ = std::vector<int>{0};
        pendingRoundValid_ = true;
        return 0;
    }
    if (!pendingRound_.has_value() || !pendingRoundValid_ ||
        static_cast<int>(pendingRound_->size()) != static_cast<int>(songs_.size())) {
        pendingRound_ = buildNewRound(currentIndex_);
        pendingRoundValid_ =
            (static_cast<int>(pendingRound_->size()) == static_cast<int>(songs_.size()));
    }
    return (*pendingRound_)[1];
}

int QueueEngine::nextIndex(bool autoAdvance) const {
    const int n = static_cast<int>(songs_.size());
    if (n <= 0 || currentIndex_ < 0 || currentIndex_ >= n) return -1;

    switch (mode_) {
        case QueueMode::Single:
            if (autoAdvance) return currentIndex_;
            return (currentIndex_ + 1) % n;

        case QueueMode::Shuffle: {
            if (!shuffleValid_ || static_cast<int>(shuffleOrder_.size()) != n) return -1;
            const int pos = std::clamp(shufflePos_, 0, n - 1);
            if (pos + 1 < n) {
                return shuffleOrder_[static_cast<size_t>(pos + 1)];
            }
            if (pendingRound_.has_value() && pendingRoundValid_ &&
                static_cast<int>(pendingRound_->size()) == n) {
                return (n > 1) ? (*pendingRound_)[1] : (*pendingRound_)[0];
            }
            return -1;
        }

        case QueueMode::Line:
        case QueueMode::Infinity:
            return (currentIndex_ + 1 < n) ? (currentIndex_ + 1) : -1;

        case QueueMode::Cycle:
            return (currentIndex_ + 1) % n;
    }
    return -1;
}

int QueueEngine::previousIndex() const {
    const int n = static_cast<int>(songs_.size());
    if (n <= 0 || currentIndex_ < 0 || currentIndex_ >= n) return -1;

    if (mode_ == QueueMode::Shuffle) {
        if (!shuffleValid_ || static_cast<int>(shuffleOrder_.size()) != n) return -1;
        if (shufflePos_ < 0 || shufflePos_ >= n) return -1;
        const int prevPos = (shufflePos_ > 0) ? (shufflePos_ - 1) : (n - 1);
        return shuffleOrder_[static_cast<size_t>(prevPos)];
    }

    return (currentIndex_ > 0) ? (currentIndex_ - 1) : (n - 1);
}

int QueueEngine::peekNextIndex(bool allowCurrent) const {
    const int n = static_cast<int>(songs_.size());
    if (n <= 0 || currentIndex_ < 0 || currentIndex_ >= n) return -1;

    switch (mode_) {
        case QueueMode::Single:
            return allowCurrent ? currentIndex_ : -1;

        case QueueMode::Shuffle: {
            if (!shuffleValid_ || static_cast<int>(shuffleOrder_.size()) != n) return -1;
            const int pos = std::clamp(shufflePos_, 0, n - 1);
            if (pos + 1 < n) {
                return shuffleOrder_[static_cast<size_t>(pos + 1)];
            }
            if (pendingRound_.has_value() && pendingRoundValid_ &&
                static_cast<int>(pendingRound_->size()) == n) {
                return (n > 1) ? (*pendingRound_)[1] : -1;
            }
            return -1;
        }

        case QueueMode::Line:
        case QueueMode::Infinity:
            return (currentIndex_ + 1 < n) ? (currentIndex_ + 1) : -1;

        case QueueMode::Cycle:
            // Single-track Cycle must not preload self to avoid pretending to be Single mode.
            if (n <= 1) return -1;
            return (currentIndex_ + 1) % n;
    }
    return -1;
}

int QueueEngine::advanceNext(bool autoAdvance) {
    const int n = static_cast<int>(songs_.size());
    if (n <= 0 || currentIndex_ < 0 || currentIndex_ >= n) return -1;

    if (mode_ == QueueMode::Shuffle) {
        if (!shuffleValid_ || static_cast<int>(shuffleOrder_.size()) != n) {
            reshuffle();
            if (n > 1) {
                shufflePos_ = 1;
                currentIndex_ = shuffleOrder_[1];
            } else {
                shufflePos_ = 0;
                currentIndex_ = shuffleOrder_[0];
            }
            return currentIndex_;
        }
        if (shufflePos_ + 1 < n) {
            ++shufflePos_;
            currentIndex_ = shuffleOrder_[static_cast<size_t>(shufflePos_)];
            return currentIndex_;
        }
        // End of round: commit pending round (or build a new one pinned at currentIndex_).
        if (pendingRound_.has_value() && pendingRoundValid_ &&
            static_cast<int>(pendingRound_->size()) == n) {
            shuffleOrder_ = std::move(*pendingRound_);
            pendingRound_.reset();
            pendingRoundValid_ = false;
            shuffleValid_ = true;
        } else {
            shuffleOrder_ = buildNewRound(currentIndex_);
            shuffleValid_ = (static_cast<int>(shuffleOrder_.size()) == n);
        }
        shufflePos_ = (n > 1) ? 1 : 0;
        currentIndex_ = shuffleOrder_[static_cast<size_t>(shufflePos_)];
        return currentIndex_;
    }

    const int target = nextIndex(autoAdvance);
    if (target >= 0) {
        currentIndex_ = target;
    }
    return target;
}

int QueueEngine::movePrevious() {
    const int target = previousIndex();
    if (target < 0) return -1;
    currentIndex_ = target;
    if (mode_ == QueueMode::Shuffle) {
        const int n = static_cast<int>(songs_.size());
        shufflePos_ = (shufflePos_ > 0) ? (shufflePos_ - 1) : (n - 1);
    }
    return target;
}

QJsonObject QueueEngine::toJson() const {
    QJsonObject obj;
    obj[QStringLiteral("version")] = 1;

    QJsonArray songsArr;
    for (const auto& s : songs_) {
        songsArr.push_back(s.toJson());
    }
    obj[QStringLiteral("songs")] = songsArr;
    obj[QStringLiteral("currentIndex")] = currentIndex_;
    obj[QStringLiteral("mode")] = static_cast<int>(mode_);
    obj[QStringLiteral("fmMode")] = fmMode_;
    obj[QStringLiteral("lastNonInfinityMode")] = static_cast<int>(lastNonInfinityMode_);

    QJsonArray shuffleArr;
    for (int idx : shuffleOrder_) {
        shuffleArr.push_back(idx);
    }
    obj[QStringLiteral("shuffleOrder")] = shuffleArr;
    obj[QStringLiteral("shufflePos")] = shufflePos_;
    return obj;
}

bool QueueEngine::restoreFromJson(const QJsonObject& obj) {
    if (!obj.contains(QStringLiteral("songs")) || !obj.value(QStringLiteral("songs")).isArray()) {
        return false;
    }

    const QJsonArray songsArr = obj.value(QStringLiteral("songs")).toArray();
    const int rawCurrent = obj.value(QStringLiteral("currentIndex")).toInt(-1);

    std::vector<SongItem> restoredSongs;
    restoredSongs.reserve(static_cast<size_t>(songsArr.size()));
    std::unordered_map<KeyId, int, KeyIdHash> seen;
    seen.reserve(static_cast<size_t>(songsArr.size()) * 2 + 1);

    int mappedCurrent = -1;
    for (int i = 0; i < static_cast<int>(songsArr.size()); ++i) {
        if (!songsArr[i].isObject()) continue;
        SongItem item = SongItem::fromJson(songsArr[i].toObject());
        const KeyId k = keyIdOf(item);
        auto [it, inserted] = seen.emplace(k, static_cast<int>(restoredSongs.size()));
        if (inserted) {
            restoredSongs.push_back(std::move(item));
        }
        if (i == rawCurrent) {
            mappedCurrent = it->second;
        }
    }

    const int rawMode = obj.value(QStringLiteral("mode")).toInt(static_cast<int>(QueueMode::Cycle));
    const QueueMode restoredMode = isValidModeInt(rawMode)
        ? static_cast<QueueMode>(rawMode)
        : QueueMode::Cycle;

    const int rawLastNonInf = obj.value(QStringLiteral("lastNonInfinityMode"))
                                  .toInt(static_cast<int>(QueueMode::Cycle));
    const QueueMode restoredLastNonInf = (isValidModeInt(rawLastNonInf) &&
                                          static_cast<QueueMode>(rawLastNonInf) != QueueMode::Infinity)
        ? static_cast<QueueMode>(rawLastNonInf)
        : QueueMode::Cycle;

    songs_ = std::move(restoredSongs);
    indexByKey_ = std::move(seen);
    mode_ = restoredMode;
    lastNonInfinityMode_ = (restoredMode != QueueMode::Infinity) ? restoredMode : restoredLastNonInf;
    fmMode_ = obj.value(QStringLiteral("fmMode")).toBool(false) && mode_ == QueueMode::Infinity;
    pendingRound_.reset();
    pendingRoundValid_ = false;

    if (songs_.empty()) {
        currentIndex_ = -1;
        resetShuffle();
        return true;
    }

    if (mappedCurrent < 0) {
        mappedCurrent = std::clamp(rawCurrent, 0, static_cast<int>(songs_.size()) - 1);
    }
    currentIndex_ = mappedCurrent;

    std::vector<int> restoredShuffle;
    if (obj.contains(QStringLiteral("shuffleOrder")) && obj.value(QStringLiteral("shuffleOrder")).isArray()) {
        const QJsonArray arr = obj.value(QStringLiteral("shuffleOrder")).toArray();
        restoredShuffle.reserve(static_cast<size_t>(arr.size()));
        for (const auto& v : arr) {
            if (v.isDouble()) restoredShuffle.push_back(v.toInt(-1));
        }
    }
    const int restoredPos = obj.value(QStringLiteral("shufflePos")).toInt(0);

    if (mode_ == QueueMode::Shuffle) {
        if (ShuffleRound::isValidBijection(restoredShuffle, static_cast<int>(songs_.size()))) {
            shuffleOrder_ = std::move(restoredShuffle);
            shuffleValid_ = true;
            shufflePos_ = std::clamp(restoredPos, 0, static_cast<int>(songs_.size()) - 1);
            alignShufflePos(false);
        } else {
            reshuffle();
        }
    } else {
        resetShuffle();
    }

    return true;
}

QueueEngine QueueEngine::fromJson(const QJsonObject& obj) {
    QueueEngine engine;
    engine.restoreFromJson(obj);
    return engine;
}

} // namespace arris
