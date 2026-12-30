#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <set>

#include "core/AudioFingerprint.hpp"
#include "core/EqualizerModel.hpp"
#include "core/QualityLadder.hpp"
#include "core/QueueEngine.hpp"

#include <QElapsedTimer>

using namespace arris;

namespace {

SongItem makeSong(int64_t id,
                  std::optional<int64_t> artistId = std::nullopt,
                  std::string source = "netease",
                  std::string name = {}) {
    SongItem s;
    s.id = id;
    s.name = name.empty() ? ("Song " + std::to_string(id)) : std::move(name);
    s.source = std::move(source);
    ArtistItem a;
    a.id = artistId;
    a.name = artistId ? ("Artist " + std::to_string(*artistId)) : "Unknown";
    s.artists.push_back(std::move(a));
    return s;
}

bool allUniqueKeys(const QueueEngine& q) {
    std::set<std::pair<MusicSource, int64_t>> seen;
    for (const auto& s : q.songs()) {
        const auto k = s.trackKey();
        if (!seen.emplace(k.source, k.id).second) return false;
    }
    return true;
}

} // namespace

class TestQueueEq : public QObject {
    Q_OBJECT

private slots:
    // -----------------------------------------------------------------------
    // QualityLadder tests
    // -----------------------------------------------------------------------
    void qualityLadderCanonicalOrder() {
        QCOMPARE(QualityLadder::LEVELS.size(), size_t{8});
        QCOMPARE(QualityLadder::indexOfLevel("standard"), 0);
        QCOMPARE(QualityLadder::indexOfLevel("higher"), 1);
        QCOMPARE(QualityLadder::indexOfLevel("exhigh"), 2);
        QCOMPARE(QualityLadder::indexOfLevel("lossless"), 3);
        QCOMPARE(QualityLadder::indexOfLevel("hires"), 4);
        QCOMPARE(QualityLadder::indexOfLevel("jyeffect"), 5);
        QCOMPARE(QualityLadder::indexOfLevel("jymaster"), 6);
        QCOMPARE(QualityLadder::indexOfLevel("dolby"), 7);
        QCOMPARE(QualityLadder::indexOfLevel("sky"), -1);
        QCOMPARE(QualityLadder::indexOfLevel("unknown"), -1);

        QCOMPARE(QualityLadder::indexForQuality("sky"), 5);
        QCOMPARE(QualityLadder::indexForQuality("exhigh"), 2);
        QCOMPARE(QualityLadder::indexForQuality(""), -1);
        QCOMPARE(QualityLadder::defaultQualityForIndex(0), std::string_view{"standard"});
        QCOMPARE(QualityLadder::defaultQualityForIndex(7), std::string_view{"dolby"});
        QCOMPARE(QualityLadder::defaultQualityForIndex(99), std::string_view{"exhigh"});
        QCOMPARE(QualityLadder::migrateLegacyIndex(5), 5);
        QCOMPARE(QualityLadder::migrateLegacyIndex(6), 7);
    }

    void qualityLadderTiersAndLabels() {
        QVERIFY(!QualityLadder::isFlacTier("standard"));
        QVERIFY(!QualityLadder::isFlacTier("exhigh"));
        QVERIFY(QualityLadder::isFlacTier("lossless"));
        QVERIFY(QualityLadder::isFlacTier("hires"));
        QVERIFY(QualityLadder::isFlacTier("jyeffect"));
        QVERIFY(QualityLadder::isFlacTier("jymaster"));
        QVERIFY(!QualityLadder::isFlacTier("dolby"));

        QVERIFY(QualityLadder::isImmersiveTier("dolby"));
        QVERIFY(QualityLadder::isImmersiveTier("jyeffect"));
        QVERIFY(!QualityLadder::isImmersiveTier("jymaster"));
        QVERIFY(!QualityLadder::isImmersiveTier("lossless"));

        QCOMPARE(QualityLadder::displayLabel("standard"), QStringLiteral("压缩"));
        QCOMPARE(QualityLadder::displayLabel("higher"), QStringLiteral("较好"));
        QCOMPARE(QualityLadder::displayLabel("exhigh"), QStringLiteral("更好"));
        QCOMPARE(QualityLadder::displayLabel("lossless"), QStringLiteral("无损"));
        QCOMPARE(QualityLadder::displayLabel("hires"), QStringLiteral("高解析"));
        QCOMPARE(QualityLadder::displayLabel("jyeffect"), QStringLiteral("高清环绕声"));
        QCOMPARE(QualityLadder::displayLabel("jymaster"), QStringLiteral("超清母带"));
        QCOMPARE(QualityLadder::displayLabel("dolby"), QStringLiteral("杜比全景声"));
        QCOMPARE(QualityLadder::displayLabel("sky"), QStringLiteral("高清环绕声"));
    }

    void qualityLadderMeasureLevelThresholds() {
        QCOMPARE(QualityLadder::measureLevel(0, "mp4"), std::optional<std::string_view>{"dolby"});
        QCOMPARE(QualityLadder::measureLevel(768000, "MP4"), std::optional<std::string_view>{"dolby"});

        QCOMPARE(QualityLadder::measureLevel(4'000'000, "flac"), std::optional<std::string_view>{"jymaster"});
        QCOMPARE(QualityLadder::measureLevel(3'999'999, "flac"), std::optional<std::string_view>{"hires"});
        QCOMPARE(QualityLadder::measureLevel(1'400'000, "FLAC"), std::optional<std::string_view>{"hires"});
        QCOMPARE(QualityLadder::measureLevel(1'399'999, "flac"), std::optional<std::string_view>{"lossless"});
        QCOMPARE(QualityLadder::measureLevel(700'000, "flac"), std::optional<std::string_view>{"lossless"});
        QVERIFY(!QualityLadder::measureLevel(699'999, "flac").has_value());

        QCOMPARE(QualityLadder::measureLevel(300'000, "mp3"), std::optional<std::string_view>{"exhigh"});
        QCOMPARE(QualityLadder::measureLevel(299'999, "mp3"), std::optional<std::string_view>{"higher"});
        QCOMPARE(QualityLadder::measureLevel(190'000, "MP3"), std::optional<std::string_view>{"higher"});
        QCOMPARE(QualityLadder::measureLevel(189'999, "mp3"), std::optional<std::string_view>{"standard"});
        QCOMPARE(QualityLadder::measureLevel(1, "mp3"), std::optional<std::string_view>{"standard"});
        QVERIFY(!QualityLadder::measureLevel(0, "mp3").has_value());
        QVERIFY(!QualityLadder::measureLevel(320'000, "ogg").has_value());

        QCOMPARE(QualityLadder::bitrateLabel(1'399'600), QStringLiteral("1399kbps"));
        QCOMPARE(QualityLadder::bitrateLabel(999), QString{});
        QCOMPARE(QualityLadder::bitrateLabel(0), QString{});
    }

    void qualityLadderFallbacksAndAssessment() {
        using V = std::vector<std::string_view>;
        QCOMPARE(QualityLadder::neteaseFallbackLadder("dolby"),
                 (V{"dolby", "jymaster", "jyeffect", "hires", "lossless", "exhigh", "higher", "standard"}));
        QCOMPARE(QualityLadder::neteaseFallbackLadder("jymaster"),
                 (V{"jymaster", "hires", "lossless", "exhigh", "higher", "standard"}));
        QCOMPARE(QualityLadder::neteaseFallbackLadder("jyeffect"),
                 (V{"jyeffect", "hires", "lossless", "exhigh", "higher", "standard"}));
        QCOMPARE(QualityLadder::neteaseFallbackLadder("hires"),
                 (V{"hires", "lossless", "exhigh", "higher", "standard"}));
        QCOMPARE(QualityLadder::neteaseFallbackLadder("lossless"),
                 (V{"lossless", "exhigh", "higher", "standard"}));
        QCOMPARE(QualityLadder::neteaseFallbackLadder("exhigh"),
                 (V{"exhigh", "higher", "standard"}));
        QCOMPARE(QualityLadder::neteaseFallbackLadder("sky"),
                 (V{"jyeffect", "hires", "lossless", "exhigh", "higher", "standard"}));
        QCOMPARE(QualityLadder::neteaseFallbackLadder("higher"),
                 (V{"higher", "standard"}));
        QCOMPARE(QualityLadder::neteaseFallbackLadder("standard"),
                 (V{"standard"}));

        // sky alias resolves to jyeffect (immersive spatial FLAC) in capability comparison
        QCOMPARE(QualityLadder::choiceStatus("jymaster", "sky"), QualityStatus::SongLacksTier);
        QCOMPARE(QualityLadder::choiceStatus("lossless", "sky"), QualityStatus::Normal);
        QCOMPARE(QualityLadder::choiceStatus("lossless", "jymaster", "exhigh"), QualityStatus::NoEntitlement);

        // Immersive tier satisfied by lossless flac is not flagged as downgrade
        const auto vImm = QualityLadder::assess("jyeffect", "lossless", 900'000, "flac", "jyeffect");
        QCOMPARE(vImm.displayIndex, 3);
        QCOMPARE(vImm.status, QualityStatus::Normal);
        QVERIFY(!QualityLadder::needsSongCapability("dolby", 900'000, "flac"));

        // Requested jymaster, label claims jymaster, actual file is 320k mp3 -> display exhigh + downgraded
        const auto vDown = QualityLadder::assess("jymaster", "jymaster", 320'000, "mp3", "jymaster");
        QCOMPARE(vDown.displayIndex, 2);
        QCOMPARE(vDown.status, QualityStatus::Downgraded);

        // Without br/type, levelFromFile=true detects downgrade
        const auto vFile = QualityLadder::assess("hires", "exhigh", 0, "", "hires", true);
        QCOMPARE(vFile.displayIndex, 2);
        QCOMPARE(vFile.status, QualityStatus::Downgraded);
    }

    // -----------------------------------------------------------------------
    // QueueEngine tests
    // -----------------------------------------------------------------------
    void queueModesAndFm() {
        QueueEngine q(42);
        QCOMPARE(q.mode(), QueueMode::Cycle);
        QCOMPARE(q.cycleMode(), QueueMode::Single);
        QCOMPARE(q.cycleMode(), QueueMode::Shuffle);
        QCOMPARE(q.cycleMode(), QueueMode::Line);
        QCOMPARE(q.cycleMode(), QueueMode::Infinity);
        QCOMPARE(q.cycleMode(), QueueMode::Cycle);

        QVERIFY(!modeDisplayName(QueueMode::Cycle).isEmpty());
        QVERIFY(!modeDisplayName(QueueMode::Single).isEmpty());
        QVERIFY(!modeDisplayName(QueueMode::Shuffle).isEmpty());
        QVERIFY(!modeDisplayName(QueueMode::Line).isEmpty());
        QVERIFY(!modeDisplayName(QueueMode::Infinity).isEmpty());

        q.setMode(QueueMode::Shuffle);
        QCOMPARE(q.lastNonInfinityMode(), QueueMode::Shuffle);
        q.setFmMode(true);
        QVERIFY(q.isFmMode());
        QCOMPARE(q.mode(), QueueMode::Infinity);
        QCOMPARE(q.lastNonInfinityMode(), QueueMode::Shuffle);
        q.setFmMode(false);
        QVERIFY(!q.isFmMode());
        QCOMPARE(q.mode(), QueueMode::Shuffle);
    }

    void queuePlaySongItemAndReplaceDedupe() {
        QueueEngine q(7);
        auto r0 = q.playSongItem(makeSong(1, 10));
        QCOMPARE(r0.playIndex, 0);
        QVERIFY(r0.queueChanged);
        QVERIFY(!r0.replayedCurrent);

        // Replay same song in place
        auto r1 = q.playSongItem(makeSong(1, 10));
        QCOMPARE(r1.playIndex, 0);
        QVERIFY(!r1.queueChanged);
        QVERIFY(r1.replayedCurrent);

        // Replace with duplicates; startIndex pointing at duplicate maps to first occurrence
        q.replaceQueueAndPlay({makeSong(1), makeSong(2), makeSong(1), makeSong(3), makeSong(2)}, 4);
        QCOMPARE(q.size(), 3);
        QCOMPARE(q.currentIndex(), 1); // Song 2 first appeared at index 1
        QVERIFY(allUniqueKeys(q));

        // Play existing Song 1 (currently before currentIndex): removed & inserted after Song 2
        auto r2 = q.playSongItem(makeSong(1));
        QVERIFY(r2.queueChanged);
        QCOMPARE(q.songs()[0].id, int64_t{2});
        QCOMPARE(q.songs()[1].id, int64_t{1});
        QCOMPARE(q.songs()[2].id, int64_t{3});
        QCOMPARE(q.currentIndex(), 1);
        QVERIFY(allUniqueKeys(q));

        // Cross-source same raw id stays distinct
        auto rCross = q.playSongItem(makeSong(1, 20, "qqmusic"));
        QVERIFY(rCross.queueChanged);
        QCOMPARE(q.size(), 4);
        QVERIFY(allUniqueKeys(q));
    }

    void queueInsertNextBoundariesAndShufflePatch() {
        QueueEngine q(99);
        // Empty queue -> StartFresh
        auto ins0 = q.insertNext(makeSong(1, 10));
        QCOMPARE(ins0.outcome, InsertOutcome::StartFresh);
        QVERIFY(ins0.shouldStartPlayback());
        QVERIFY(ins0.queueChanged());
        QCOMPARE(q.currentIndex(), 0);

        // Same as current -> AlreadyCurrent
        auto insSelf = q.insertNext(makeSong(1, 10));
        QCOMPARE(insSelf.outcome, InsertOutcome::AlreadyCurrent);
        QVERIFY(!insSelf.queueChanged());

        // Insert after tail -> Inserted
        auto ins1 = q.insertNext(makeSong(2, 20));
        QCOMPARE(ins1.outcome, InsertOutcome::Inserted);
        QCOMPARE(ins1.insertPos, 1);
        QCOMPARE(q.currentIndex(), 0);

        // Already next -> AlreadyNext (idempotent)
        auto insAgain = q.insertNext(makeSong(2, 20));
        QCOMPARE(insAgain.outcome, InsertOutcome::AlreadyNext);
        QVERIFY(!insAgain.queueChanged());

        // Append more tracks and test MovedToNext
        QCOMPARE(q.appendToQueue(makeSong(3, 30)), 1);
        QCOMPARE(q.appendToQueue(makeSong(3, 30)), 0); // deduped
        QCOMPARE(q.appendToQueue(makeSong(4, 40)), 1);
        auto insMove = q.insertNext(makeSong(4, 40));
        QCOMPARE(insMove.outcome, InsertOutcome::MovedToNext);
        QCOMPARE(insMove.insertPos, 1);
        QCOMPARE(q.songs()[1].id, int64_t{4});
        QVERIFY(allUniqueKeys(q));

        // Single mode must not preload inserted next
        QVERIFY(!InsertResult::shouldPreloadAfterInsert(QueueMode::Single));
        QVERIFY(InsertResult::shouldPreloadAfterInsert(QueueMode::Cycle));
        QVERIFY(InsertResult::shouldPreloadAfterInsert(QueueMode::Shuffle));

        // Shuffle mode: insertNext MUST place song immediately after current in shuffleOrder
        q.setMode(QueueMode::Shuffle);
        QVERIFY(ShuffleRound::isValidBijection(q.shuffleOrder(), q.size()));
        const auto insShuf = q.insertNext(makeSong(5, 50));
        QCOMPARE(insShuf.outcome, InsertOutcome::Inserted);
        QVERIFY(ShuffleRound::isValidBijection(q.shuffleOrder(), q.size()));
        QCOMPARE(q.nextIndex(true), insShuf.insertPos);
        QCOMPARE(q.peekNextIndex(false), insShuf.insertPos);

        // Moving existing song in Shuffle also preserves bijection & sets next
        const int movedFrom = q.indexOfKey(makeSong(3, 30).trackKey());
        QVERIFY(movedFrom >= 0);
        const auto movShuf = q.insertNext(makeSong(3, 30));
        QCOMPARE(movShuf.outcome, InsertOutcome::MovedToNext);
        QVERIFY(ShuffleRound::isValidBijection(q.shuffleOrder(), q.size()));
        QCOMPARE(q.nextIndex(true), movShuf.insertPos);
    }

    void queueBulkRemoveReorderAndClear() {
        QueueEngine q(123);
        q.replaceQueueAndPlay({makeSong(1), makeSong(2), makeSong(3), makeSong(4)}, 2); // current=Song 3
        QCOMPARE(q.insertAllNext({makeSong(3), makeSong(5), makeSong(1), makeSong(5), makeSong(6)}), 3);
        // Expected: [2, 3, 5, 1, 6, 4], current = Song 3 (idx 1)
        QCOMPARE(q.songs()[0].id, int64_t{2});
        QCOMPARE(q.songs()[1].id, int64_t{3});
        QCOMPARE(q.songs()[2].id, int64_t{5});
        QCOMPARE(q.songs()[3].id, int64_t{1});
        QCOMPARE(q.songs()[4].id, int64_t{6});
        QCOMPARE(q.songs()[5].id, int64_t{4});
        QCOMPARE(q.currentIndex(), 1);
        QVERIFY(allUniqueKeys(q));

        QCOMPARE(q.appendAllToQueue({makeSong(2), makeSong(7), makeSong(7), makeSong(8)}), 2);
        QCOMPARE(q.size(), 8);

        // Remove before current -> currentIndex shifts left to keep pointing at Song 3
        QVERIFY(q.removeAt(0));
        QCOMPARE(q.currentSong()->id, int64_t{3});
        QCOMPARE(q.currentIndex(), 0);

        // Reorder by identity
        q.setMode(QueueMode::Shuffle);
        const int64_t curId = q.currentSong()->id;
        QVERIFY(q.reorderByIdentity(makeSong(7).trackKey(), makeSong(3).trackKey()));
        QCOMPARE(q.currentSong()->id, curId);
        QVERIFY(ShuffleRound::isValidBijection(q.shuffleOrder(), q.size()));

        // Reorder by index moving current
        const int curIdx = q.currentIndex();
        QVERIFY(q.reorderByIndices(curIdx, q.size() - 1));
        QCOMPARE(q.currentIndex(), q.size() - 1);
        QCOMPARE(q.currentSong()->id, curId);
        QVERIFY(ShuffleRound::isValidBijection(q.shuffleOrder(), q.size()));

        // Remove current at tail -> clamps to new last index
        QVERIFY(q.removeAt(q.currentIndex()));
        QCOMPARE(q.currentIndex(), q.size() - 1);
        QVERIFY(ShuffleRound::isValidBijection(q.shuffleOrder(), q.size()));

        q.clear();
        QVERIFY(q.empty());
        QCOMPARE(q.currentIndex(), -1);
        QVERIFY(q.shuffleOrder().empty());
    }

    void queueNavigationSemantics() {
        QueueEngine q(11);
        q.replaceQueueAndPlay({makeSong(1), makeSong(2), makeSong(3)}, 2);

        // Cycle wraps
        q.setMode(QueueMode::Cycle);
        QCOMPARE(q.nextIndex(true), 0);
        QCOMPARE(q.peekNextIndex(false), 0);
        q.setCurrentIndex(0);
        QCOMPARE(q.previousIndex(), 2);

        // Single-track Cycle must not preload self
        QueueEngine singleTrack(11);
        singleTrack.replaceQueueAndPlay({makeSong(1)}, 0);
        singleTrack.setMode(QueueMode::Cycle);
        QCOMPARE(singleTrack.peekNextIndex(false), -1);
        QCOMPARE(singleTrack.peekNextIndex(true), -1);

        // Single repeats on auto, wraps on manual, peek obeys allowCurrent
        q.setMode(QueueMode::Single);
        q.setCurrentIndex(2);
        QCOMPARE(q.nextIndex(true), 2);
        QCOMPARE(q.nextIndex(false), 0);
        QCOMPARE(q.peekNextIndex(false), -1);
        QCOMPARE(q.peekNextIndex(true), 2);

        // Line stops at tail returning -1, wrap helper returns to 0
        q.setMode(QueueMode::Line);
        q.setCurrentIndex(2);
        QCOMPARE(q.nextIndex(true), -1);
        QCOMPARE(q.nextIndex(false), -1);
        QCOMPARE(q.peekNextIndex(true), -1);
        QVERIFY(q.wrapCursorToStart());
        QCOMPARE(q.currentIndex(), 0);
        QCOMPARE(q.previousIndex(), 2);

        // Infinity returns -1 at tail
        q.setMode(QueueMode::Infinity);
        q.setCurrentIndex(2);
        QCOMPARE(q.nextIndex(true), -1);
        QCOMPARE(q.peekNextIndex(true), -1);

        // Shuffle round navigation & wrap on previousIndex
        q.setMode(QueueMode::Shuffle);
        QVERIFY(ShuffleRound::isValidBijection(q.shuffleOrder(), 3));
        QCOMPARE(q.shuffleOrder()[0], q.currentIndex());
        QCOMPARE(q.previousIndex(), q.shuffleOrder()[2]);
        QCOMPARE(q.advanceNext(true), q.shuffleOrder()[1]);
        QCOMPARE(q.advanceNext(true), q.shuffleOrder()[2]);
        QCOMPARE(q.nextIndex(true), -1); // End of round until pendingRound prepared
        const int nextRoundFirst = q.preparePendingShuffleRound();
        QVERIFY(nextRoundFirst >= 0 && nextRoundFirst != q.currentIndex());
        QCOMPARE(q.peekNextIndex(false), nextRoundFirst);
        QCOMPARE(q.advanceNext(true), nextRoundFirst);
        QCOMPARE(q.shufflePos(), 1);
        QVERIFY(ShuffleRound::isValidBijection(q.shuffleOrder(), 3));
    }

    void shuffleRoundBijectionAndDispersion() {
        std::mt19937_64 rng(20261229ULL);
        for (int n : {0, 1, 2, 3, 10, 50}) {
            const auto order = ShuffleRound::newRound(
                n, n > 0 ? n / 2 : 0,
                [](int idx) -> std::optional<int64_t> { return idx % 4; },
                rng);
            QVERIFY(ShuffleRound::isValidBijection(order, n));
            if (n > 0) QCOMPARE(order[0], n / 2);
        }

        // Exact half-split: artist 1 has 5 songs, artists 2..6 have 1 song each (total 10).
        // With dispersion, artist 1 should never appear consecutively!
        std::vector<int64_t> artists = {1, 1, 1, 1, 1, 2, 3, 4, 5, 6};
        for (int trial = 0; trial < 30; ++trial) {
            const auto order = ShuffleRound::newRound(
                static_cast<int>(artists.size()), 0,
                [&artists](int idx) -> std::optional<int64_t> {
                    return artists[static_cast<size_t>(idx)];
                },
                rng);
            QVERIFY(ShuffleRound::isValidBijection(order, static_cast<int>(artists.size())));
            QCOMPARE(order[0], 0);
            for (size_t i = 1; i < order.size(); ++i) {
                QVERIFY(artists[static_cast<size_t>(order[i - 1])] !=
                        artists[static_cast<size_t>(order[i])]);
            }
        }
    }

    void queueJsonRoundtrip() {
        QueueEngine q(555);
        q.replaceQueueAndPlay(
            {makeSong(10, 1), makeSong(20, 2), makeSong(30, 3), makeSong(40, 4)}, 1);
        q.setMode(QueueMode::Shuffle);
        q.advanceNext(true);

        const QJsonObject json = q.toJson();
        const QueueEngine restored = QueueEngine::fromJson(json);

        QCOMPARE(restored.size(), q.size());
        QCOMPARE(restored.currentIndex(), q.currentIndex());
        QCOMPARE(restored.mode(), q.mode());
        QCOMPARE(restored.shuffleOrder(), q.shuffleOrder());
        QCOMPARE(restored.shufflePos(), q.shufflePos());
        QCOMPARE(restored.isFmMode(), q.isFmMode());
        QCOMPARE(restored.lastNonInfinityMode(), q.lastNonInfinityMode());
        for (int i = 0; i < q.size(); ++i) {
            QCOMPARE(restored.songs()[static_cast<size_t>(i)].trackKey(),
                     q.songs()[static_cast<size_t>(i)].trackKey());
        }

        // Corrupted shuffleOrder falls back to valid bijection
        QJsonObject bad = json;
        bad[QStringLiteral("shuffleOrder")] = QJsonArray{0, 0, 1, 2};
        const QueueEngine repaired = QueueEngine::fromJson(bad);
        QVERIFY(ShuffleRound::isValidBijection(repaired.shuffleOrder(), repaired.size()));
    }

    // -----------------------------------------------------------------------
    // EqualizerModel tests
    // -----------------------------------------------------------------------
    void equalizerPresetsAndConstants() {
        const std::array<int, 10> expectedFreqs = {
            31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000
        };
        QCOMPARE(EqualizerModel::BAND_FREQUENCIES_HZ, expectedFreqs);
        QCOMPARE(EqualizerModel::MIN_GAIN_MB, -1200);
        QCOMPARE(EqualizerModel::MAX_GAIN_MB, 1200);

        const auto& presets = EqualizerModel::builtInPresets();
        QCOMPARE(presets.size(), size_t{5});
        QCOMPARE(presets[0].name, QStringLiteral("平直"));
        QCOMPARE(presets[0].gainsMb, (EqualizerModel::GainsArray{0, 0, 0, 0, 0, 0, 0, 0, 0, 0}));
        QCOMPARE(presets[1].name, QStringLiteral("流行"));
        QCOMPARE(presets[1].gainsMb, (EqualizerModel::GainsArray{300, 200, 0, -100, -100, 0, 200, 400, 500, 500}));
        QCOMPARE(presets[2].name, QStringLiteral("摇滚"));
        QCOMPARE(presets[2].gainsMb, (EqualizerModel::GainsArray{500, 350, 200, 0, -150, -100, 200, 400, 500, 550}));
        QCOMPARE(presets[3].name, QStringLiteral("人声"));
        QCOMPARE(presets[3].gainsMb, (EqualizerModel::GainsArray{-150, -100, 0, 200, 400, 450, 300, 0, -100, -150}));
        QCOMPARE(presets[4].name, QStringLiteral("低音"));
        QCOMPARE(presets[4].gainsMb, (EqualizerModel::GainsArray{700, 600, 450, 250, 0, -100, -150, -150, -100, 0}));
    }

    void equalizerInterpolationAndLavfi() {
        const EqualizerModel::GainsArray curve = {
            -1500, 200, 0, 0, 0, 400, 0, 0, 0, 1500
        };
        // Endpoints and clamping
        QCOMPARE(EqualizerModel::gainAtFrequency(curve, 10.0), -1200);
        QCOMPARE(EqualizerModel::gainAtFrequency(curve, 31.0), -1200);
        QCOMPARE(EqualizerModel::gainAtFrequency(curve, 16000.0), 1200);
        QCOMPARE(EqualizerModel::gainAtFrequency(curve, 24000.0), 1200);
        QCOMPARE(EqualizerModel::gainAtFrequency(curve, -5.0), -1200);

        // Log-frequency midpoint between 500 Hz (0 mB) and 1000 Hz (400 mB)
        const double midHz = std::sqrt(500.0 * 1000.0);
        QCOMPARE(EqualizerModel::gainAtFrequency(curve, midHz), 200);

        // Flat curve yields empty lavfi filter
        QVERIFY(EqualizerModel::buildMpvLavfiFilter({0, 0, 0, 0, 0, 0, 0, 0, 0, 0}).empty());

        // Non-flat curve generates valid FFmpeg equalizer chain with '.' decimal separator
        const std::string popFilter = EqualizerModel::buildMpvLavfiFilter(
            EqualizerModel::builtInPresets()[1].gainsMb);
        QVERIFY(popFilter.find("equalizer=f=31:t=o:w=1:g=3") != std::string::npos);
        QVERIFY(popFilter.find("equalizer=f=250:t=o:w=1:g=-1") != std::string::npos);
        QVERIFY(popFilter.find("equalizer=f=125:") == std::string::npos); // 0 dB omitted
        QVERIFY(popFilter.find("equalizer=f=16000:t=o:w=1:g=5") != std::string::npos);

        const std::string rockFilter = EqualizerModel::buildMpvLavfiFilter(
            EqualizerModel::builtInPresets()[2].gainsMb);
        QVERIFY(rockFilter.find("equalizer=f=62:t=o:w=1:g=3.5") != std::string::npos);
        QVERIFY(rockFilter.find("equalizer=f=500:t=o:w=1:g=-1.5") != std::string::npos);
        QVERIFY(rockFilter.find("equalizer=f=16000:t=o:w=1:g=5.5") != std::string::npos);
    }

    void equalizerJsonImportExportAndValidation() {
        const EqualizerModel::Preset p{
            QStringLiteral("My Studio"),
            {100, 200, -50, 0, 300, -300, 150, 250, 400, -100},
        };
        const QByteArray exported = EqualizerModel::exportPresetJson(p);
        QVERIFY(exported.size() <= EqualizerModel::MAX_PRESET_FILE_BYTES);

        // Roundtrip
        QString err;
        const auto imported = EqualizerModel::importPresetJson(exported, &err);
        QVERIFY2(imported.has_value(), qPrintable(err));
        QCOMPARE(*imported, p);

        // UTF-8 BOM accepted
        const auto importedBom = EqualizerModel::importPresetJson(QByteArray("\xEF\xBB\xBF") + exported, &err);
        QVERIFY(importedBom.has_value());
        QCOMPARE(*importedBom, p);

        // > 16 KiB rejected
        QByteArray huge(EqualizerModel::MAX_PRESET_FILE_BYTES + 1, ' ');
        QVERIFY(!EqualizerModel::importPresetJson(huge).has_value());

        // Bad format / version / frequencies / gains / name
        QJsonObject obj = QJsonDocument::fromJson(exported).object();
        auto checkInvalid = [](const QJsonObject& bad) {
            QVERIFY(!EqualizerModel::importPresetJson(QJsonDocument(bad).toJson()).has_value());
        };
        { auto b = obj; b[QStringLiteral("format")] = QStringLiteral("other"); checkInvalid(b); }
        { auto b = obj; b[QStringLiteral("version")] = 2; checkInvalid(b); }
        { auto b = obj; b[QStringLiteral("version")] = 1.5; checkInvalid(b); }
        { auto b = obj; b[QStringLiteral("name")] = QStringLiteral("   "); checkInvalid(b); }
        { auto b = obj; b[QStringLiteral("name")] = QString(49, QLatin1Char('a')); checkInvalid(b); }
        { auto b = obj; b[QStringLiteral("name")] = QStringLiteral("bad\nname"); checkInvalid(b); }
        {
            auto b = obj;
            QJsonArray freqs = b[QStringLiteral("frequenciesHz")].toArray();
            freqs[0] = 32;
            b[QStringLiteral("frequenciesHz")] = freqs;
            checkInvalid(b);
        }
        {
            auto b = obj;
            QJsonArray gains = b[QStringLiteral("gainsMb")].toArray();
            gains[0] = 1201;
            b[QStringLiteral("gainsMb")] = gains;
            checkInvalid(b);
        }
        {
            auto b = obj;
            QJsonArray gains = b[QStringLiteral("gainsMb")].toArray();
            gains[0] = 10.5;
            b[QStringLiteral("gainsMb")] = gains;
            checkInvalid(b);
        }

        // Name collision suffixing
        std::vector<EqualizerModel::Preset> existing = {p};
        QCOMPARE(EqualizerModel::nameForImport(p, existing), QStringLiteral("My Studio")); // identical curve
        EqualizerModel::Preset conflict = p;
        conflict.gainsMb[0] = 500;
        const QString name2 = EqualizerModel::nameForImport(conflict, existing);
        QCOMPARE(name2, QStringLiteral("My Studio (2)"));
        conflict.name = name2;
        existing.push_back(conflict);
        EqualizerModel::Preset conflict3 = p;
        conflict3.gainsMb[0] = 600;
        QCOMPARE(EqualizerModel::nameForImport(conflict3, existing), QStringLiteral("My Studio (3)"));

        // Long name truncated cleanly to 48 chars including suffix
        EqualizerModel::Preset longP{QString(48, QLatin1Char('x')), p.gainsMb};
        EqualizerModel::Preset longConflict{longP.name, {1, 0, 0, 0, 0, 0, 0, 0, 0, 0}};
        const QString longName2 = EqualizerModel::nameForImport(longConflict, {longP});
        QCOMPARE(longName2.size(), 48);
        QVERIFY(longName2.endsWith(QStringLiteral(" (2)")));

        // Stored presets roundtrip
        const QByteArray stored = EqualizerModel::encodeStoredPresets(existing);
        const auto decoded = EqualizerModel::decodeStoredPresets(stored);
        QCOMPARE(decoded.size(), existing.size());
        QCOMPARE(decoded[0], existing[0]);
        QCOMPARE(decoded[1], existing[1]);
    }

    void queueLargePlaylistStressAndAudioFingerprint() {
        // 3,000-song stress test for QueueEngine (replace, shuffle, navigate, JSON roundtrip)
        std::vector<SongItem> big;
        big.reserve(3000);
        for (int i = 1; i <= 3000; ++i) {
            big.push_back(makeSong(i, (i % 120) + 1, "netease", "Track " + std::to_string(i)));
        }
        QElapsedTimer et;
        et.start();
        QueueEngine q(12345);
        q.replaceQueueAndPlay(big, 0);
        q.setMode(QueueMode::Shuffle);
        for (int step = 0; step < 50; ++step) {
            QVERIFY(q.advanceNext(false) >= 0);
        }
        const QJsonObject snap = q.toJson();
        const QueueEngine restored = QueueEngine::fromJson(snap);
        QCOMPARE(restored.size(), 3000);
        QVERIFY2(et.elapsed() < 2000, qPrintable(QStringLiteral("3000-song queue ops took %1 ms").arg(et.elapsed())));

        // Native C++20 shazam_v2 audio fingerprint sanity check
        std::vector<float> pcm(8000 * 3, 0.0f);
        for (size_t i = 0; i < pcm.size(); ++i) {
            const double t = static_cast<double>(i) / 8000.0;
            pcm[i] = static_cast<float>(0.5 * std::sin(2.0 * 3.1415926535 * 440.0 * t));
        }
        const auto fp = AudioFingerprint::generateFrom8kMono(pcm, 3.0);
        QVERIFY(fp.ok);
        QVERIFY(!fp.audioFP.isEmpty());
        QCOMPARE(fp.durationSec, 3.0);
    }
};

QTEST_MAIN(TestQueueEq)
#include "test_queue_eq.moc"
