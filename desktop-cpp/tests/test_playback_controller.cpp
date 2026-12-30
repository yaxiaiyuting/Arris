#include <QtTest/QtTest>

#include "audio/IAudioEngine.hpp"
#include "audio/PlaybackController.hpp"
#include "core/LocalStore.hpp"
#include "core/SettingsStore.hpp"
#include "core/StatsTracker.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "providers/ProviderManager.hpp"
#include "providers/TogetherClient.hpp"

#include <QSemaphore>
#include <QTemporaryDir>
#include <QThreadPool>

using namespace arris;

class MockAudioEngine final : public IAudioEngine {
    Q_OBJECT
public:
    explicit MockAudioEngine(QObject* parent = nullptr) : IAudioEngine(parent) {}

    void playMedia(const QString& uri, const HttpHeaders& headers, int64_t startPosMs) override {
        lastUri = uri;
        lastHeaders = headers;
        posMs_ = startPosMs;
        durMs_ = 180'000;
        state_ = PlaybackState::Playing;
        ++playCallCount;
        emit stateChanged(state_);
        emit durationChanged(durMs_);
        emit positionChanged(posMs_);
    }

    void setNextMedia(const QString& uri, const HttpHeaders& headers) override {
        nextUri = uri;
        nextHeaders = headers;
        ++setNextCallCount;
    }

    void clearNextMedia() override {
        nextUri.clear();
        nextHeaders.clear();
    }

    void pause() override {
        state_ = PlaybackState::Paused;
        emit stateChanged(state_);
    }

    void resume() override {
        state_ = PlaybackState::Playing;
        emit stateChanged(state_);
    }

    void stop() override {
        state_ = PlaybackState::Stopped;
        posMs_ = 0;
        emit stateChanged(state_);
    }

    void seekMs(int64_t positionMs) override {
        posMs_ = positionMs;
        ++seekCallCount;
        emit positionChanged(posMs_);
    }

    void setVolume(int percent) override { volume_ = std::clamp(percent, 0, 100); }
    int volume() const override { return volume_; }

    void setSpeed(double speed) override { speed_ = speed; }
    double speed() const override { return speed_; }

    void setEqualizer(bool enabled, const std::array<int, 10>& gainsMb) override {
        eqEnabled = enabled;
        eqGains = gainsMb;
        ++eqCallCount;
    }

    PlaybackState state() const override { return state_; }
    int64_t positionMs() const override { return posMs_; }
    int64_t durationMs() const override { return durMs_; }

    void simulateTrackFinished() { emit trackFinished(); }
    void simulatePosition(int64_t ms) {
        posMs_ = ms;
        emit positionChanged(ms);
    }

    QString lastUri;
    HttpHeaders lastHeaders;
    QString nextUri;
    HttpHeaders nextHeaders;
    int playCallCount = 0;
    int seekCallCount = 0;
    int setNextCallCount = 0;
    bool eqEnabled = false;
    std::array<int, 10> eqGains{};
    int eqCallCount = 0;

private:
    PlaybackState state_ = PlaybackState::Stopped;
    int64_t posMs_ = 0;
    int64_t durMs_ = 0;
    int volume_ = 80;
    double speed_ = 1.0;
};

namespace {

SongItem makeLocalTrack(const QString& dir, const QString& name, int64_t durMs = 180'000) {
    const QString path = dir + QLatin1Char('/') + name;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        f.write("dummy-audio-bytes");
        f.close();
    }
    SongItem s;
    s.id = makeLocalId(path.toStdString());
    s.name = name.toStdString();
    s.source = "local";
    s.localPath = path.toStdString();
    s.durationMs = durMs;
    s.artists.push_back(ArtistItem{std::nullopt, "Test Artist", std::nullopt});
    return s;
}

} // namespace

class TestMediaControls final : public MediaControls {
public:
    void updateTrack(const SongItem& song, int64_t duration, const QString&) override {
        track = song.id;
        durationMs = duration;
    }
    void updatePlaybackState(PlaybackState value) override { state = value; }
    void updateDurationMs(int64_t value) override { durationMs = value; }
    void updatePositionMs(int64_t value) override { positionMs = value; }
    void notifySeeked(int64_t value) override { seekMs = value; }
    void updateCapabilities(bool, bool, bool play, bool, bool seek) override {
        canPlay = play;
        canSeek = seek;
    }
    void clearTrack() override { track = 0; }

    PlaybackState state = PlaybackState::Stopped;
    int64_t track = 0, durationMs = 0, positionMs = 0, seekMs = 0;
    bool canPlay = false, canSeek = false;
};

class PlaybackControllerTest final : public QObject {
    Q_OBJECT
private slots:
    void exitPreservesTrackAndPlayhead() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        LocalLibraryStore library(tmp.filePath(QStringLiteral("local.json")));
        ProviderManager providers(nullptr, nullptr, nullptr, &library);
        MockAudioEngine audio;
        const auto path = tmp.filePath(QStringLiteral("playback.json"));
        const auto first = makeLocalTrack(tmp.path(), QStringLiteral("第一首.flac"));
        const auto second = makeLocalTrack(tmp.path(), QStringLiteral("第二首.mp3"));
        {
            PlaybackController ctrl(&audio, &providers, nullptr, nullptr, nullptr, nullptr, nullptr,
                                    nullptr, nullptr, path);
            ctrl.playList({first, second}, 1);
            ctrl.seekMs(23'456);
            ctrl.pause();
            ctrl.saveAndStopForExit();
            QCOMPARE(audio.state(), PlaybackState::Stopped);
            QCOMPARE(audio.positionMs(), int64_t{0});
        }
        for (int launch = 0; launch < 2; ++launch) {
            PlaybackController ctrl(&audio, &providers, nullptr, nullptr, nullptr, nullptr, nullptr,
                                    nullptr, nullptr, path);
            ctrl.restorePlaybackState();
            QVERIFY(ctrl.currentSong().has_value());
            QCOMPARE(ctrl.currentSong()->id, second.id);
            QCOMPARE(ctrl.positionMs(), int64_t{23'456});
            QCOMPARE(audio.state(), PlaybackState::Stopped);
            if (launch == 0) {
                ctrl.saveAndStopForExit(); // Closing again without pressing play.
            } else {
                ctrl.play();
                QCOMPARE(audio.positionMs(), int64_t{23'456});
                ctrl.stop();
                QCOMPARE(ctrl.positionMs(), int64_t{0});
            }
        }
    }

    void exitSaveWinsOverPendingLargeQueue() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        LocalLibraryStore library(tmp.filePath(QStringLiteral("local.json")));
        ProviderManager providers(nullptr, nullptr, nullptr, &library);
        MockAudioEngine audio;
        const auto path = tmp.filePath(QStringLiteral("state.json"));
        auto* pool = QThreadPool::globalInstance();
        // Hold the background writer until the synchronous exit save has committed.
        QSemaphore gate;
        const int previousLimit = pool->maxThreadCount();
        pool->setMaxThreadCount(1);
        pool->start([&gate] { gate.acquire(); });
        {
            PlaybackController ctrl(&audio, &providers, nullptr, nullptr, nullptr, nullptr, nullptr,
                                    nullptr, nullptr, path);
            const auto track = makeLocalTrack(tmp.path(), QStringLiteral("测试.flac"));
            std::vector<SongItem> songs(201, track);
            for (int i = 0; i < 201; ++i) songs[i].id = track.id + i;
            ctrl.playList(songs);
            ctrl.seekMs(1'000);
            QTest::qWait(1500); // Let the 1200 ms save timer queue an old snapshot.
            ctrl.seekMs(17'500);
            ctrl.saveAndStopForExit();
        }
        gate.release();
        pool->waitForDone();
        pool->setMaxThreadCount(previousLimit);
        PlaybackController restored(&audio, &providers, nullptr, nullptr, nullptr, nullptr, nullptr,
                                    nullptr, nullptr, path);
        restored.restorePlaybackState();
        QCOMPARE(restored.queue().size(), 201);
        QCOMPARE(restored.positionMs(), int64_t{17'500});
    }

    void systemMediaCommandsAndPublishedState() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        LocalLibraryStore library(tmp.filePath(QStringLiteral("local.json")));
        ProviderManager providers(nullptr, nullptr, nullptr, &library);
        MockAudioEngine audio;
        TestMediaControls controls;
        PlaybackController ctrl(&audio, &providers, nullptr, nullptr, nullptr, nullptr, nullptr,
                                &controls, nullptr, tmp.filePath(QStringLiteral("playback.json")));
        QVERIFY(!controls.canPlay);
        const auto first = makeLocalTrack(tmp.path(), QStringLiteral("第一首.flac"));
        const auto second = makeLocalTrack(tmp.path(), QStringLiteral("第二首.flac"));
        ctrl.playList({first, second});
        QCOMPARE(controls.track, first.id);
        QCOMPARE(controls.durationMs, audio.durationMs());
        QVERIFY(controls.canPlay && controls.canSeek);
        emit controls.pauseRequested();
        QCOMPARE(controls.state, PlaybackState::Paused);
        emit controls.playRequested();
        QCOMPARE(controls.state, PlaybackState::Playing);
        emit controls.nextRequested();
        QCOMPARE(controls.track, second.id);
        emit controls.previousRequested();
        QCOMPARE(controls.track, first.id);
        emit controls.setPositionUsRequested(12'345'000);
        QCOMPARE(controls.seekMs, 12'345);
        QCOMPARE(controls.positionMs, 12'345);
        emit controls.stopRequested();
        QCOMPARE(controls.state, PlaybackState::Stopped);
        ctrl.clearQueue();
        QCOMPARE(controls.track, 0);
        QVERIFY(!controls.canPlay && !controls.canSeek);
    }

    void playPauseNextPrevSeek() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        SettingsStore settings(tmp.path() + QStringLiteral("/settings.json"));
        StatsTracker stats(tmp.path() + QStringLiteral("/stats.json"));
        SavedSongsStore saved(tmp.path() + QStringLiteral("/saved.json"));
        LocalLibraryStore localLib(tmp.path() + QStringLiteral("/local.json"));
        OfflineAudioCache offline(tmp.path() + QStringLiteral("/offline"), 64);
        ProviderManager providers(nullptr, nullptr, nullptr, &localLib);
        MockAudioEngine audio;

        PlaybackController ctrl(&audio, &providers, &offline, &settings, &stats, &saved, nullptr, nullptr, nullptr,
                                tmp.path() + QStringLiteral("/playback_state.json"));

        const SongItem a = makeLocalTrack(tmp.path(), QStringLiteral("a.flac"));
        const SongItem b = makeLocalTrack(tmp.path(), QStringLiteral("b.flac"));
        const SongItem c = makeLocalTrack(tmp.path(), QStringLiteral("c.flac"));

        ctrl.playList({a, b, c}, 0);
        QCOMPARE(ctrl.currentSong().value().id, a.id);
        QCOMPARE(ctrl.playbackState(), PlaybackState::Playing);
        QCOMPARE(audio.lastUri, QString::fromStdString(*a.localPath));

        ctrl.togglePlayPause();
        QCOMPARE(ctrl.playbackState(), PlaybackState::Paused);
        ctrl.togglePlayPause();
        QCOMPARE(ctrl.playbackState(), PlaybackState::Playing);

        ctrl.seekMs(42'000);
        QCOMPARE(ctrl.positionMs(), int64_t{42'000});

        // Previous when > 3.5s restarts current track
        ctrl.previous();
        QCOMPARE(ctrl.currentSong().value().id, a.id);
        QCOMPARE(ctrl.positionMs(), int64_t{0});

        // Next moves to b
        ctrl.next(false);
        QCOMPARE(ctrl.currentSong().value().id, b.id);

        // Previous when <= 3.5s goes back to a
        ctrl.previous();
        QCOMPARE(ctrl.currentSong().value().id, a.id);

        // Auto-finish advances to b
        audio.simulateTrackFinished();
        QCOMPARE(ctrl.currentSong().value().id, b.id);
    }

    void queueModesAndGaplessPreload() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        SettingsStore settings(tmp.path() + QStringLiteral("/settings.json"));
        auto s = settings.settings();
        s.gaplessEnabled = true;
        settings.setSettings(s);

        StatsTracker stats(tmp.path() + QStringLiteral("/stats.json"));
        SavedSongsStore saved(tmp.path() + QStringLiteral("/saved.json"));
        LocalLibraryStore localLib(tmp.path() + QStringLiteral("/local.json"));
        OfflineAudioCache offline(tmp.path() + QStringLiteral("/offline"), 64);
        ProviderManager providers(nullptr, nullptr, nullptr, &localLib);
        MockAudioEngine audio;

        PlaybackController ctrl(&audio, &providers, &offline, &settings, &stats, &saved, nullptr, nullptr, nullptr,
                                tmp.path() + QStringLiteral("/playback_state.json"));

        const SongItem a = makeLocalTrack(tmp.path(), QStringLiteral("a.mp3"));
        const SongItem b = makeLocalTrack(tmp.path(), QStringLiteral("b.mp3"));

        ctrl.playList({a, b}, 0);
        QCOMPARE(audio.nextUri, QString::fromStdString(*b.localPath));

        ctrl.setQueueMode(QueueMode::Single);
        audio.simulateTrackFinished();
        QCOMPARE(ctrl.currentSong().value().id, a.id);

        ctrl.setQueueMode(QueueMode::Line);
        ctrl.playIndex(1);
        audio.simulateTrackFinished();
        QCOMPARE(ctrl.playbackState(), PlaybackState::Stopped);
        QCOMPARE(ctrl.currentSong().value().id, a.id);
    }

    void equalizerAndInsertNextAndRemove() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        SettingsStore settings(tmp.path() + QStringLiteral("/settings.json"));
        StatsTracker stats(tmp.path() + QStringLiteral("/stats.json"));
        SavedSongsStore saved(tmp.path() + QStringLiteral("/saved.json"));
        LocalLibraryStore localLib(tmp.path() + QStringLiteral("/local.json"));
        OfflineAudioCache offline(tmp.path() + QStringLiteral("/offline"), 64);
        ProviderManager providers(nullptr, nullptr, nullptr, &localLib);
        MockAudioEngine audio;

        PlaybackController ctrl(&audio, &providers, &offline, &settings, &stats, &saved, nullptr, nullptr, nullptr,
                                tmp.path() + QStringLiteral("/playback_state.json"));

        EqualizerModel::GainsArray rock = EqualizerModel::findBuiltInPreset(QStringLiteral("摇滚"))->gainsMb;
        ctrl.applyEqualizer(true, QStringLiteral("摇滚"), rock);
        QVERIFY(audio.eqEnabled);
        QCOMPARE(audio.eqGains, rock);
        QCOMPARE(settings.settings().eqPresetName, QStringLiteral("摇滚"));

        const SongItem a = makeLocalTrack(tmp.path(), QStringLiteral("a.wav"));
        const SongItem b = makeLocalTrack(tmp.path(), QStringLiteral("b.wav"));
        const SongItem c = makeLocalTrack(tmp.path(), QStringLiteral("c.wav"));
        ctrl.playList({a, b}, 0);
        ctrl.insertNext(c);
        QCOMPARE(ctrl.queue().size(), 3);
        QCOMPARE(ctrl.queue().songs()[1].id, c.id);

        ctrl.moveInQueue(2, 1);
        QCOMPARE(ctrl.queue().songs()[1].id, b.id);

        ctrl.removeFromQueue(0);
        QCOMPARE(ctrl.queue().size(), 2);
        QCOMPARE(ctrl.currentSong().value().id, b.id);

        ctrl.clearQueue();
        QVERIFY(ctrl.queue().empty());
        QCOMPARE(ctrl.playbackState(), PlaybackState::Stopped);
    }

    void togetherHostTriggersMemberPlaybackOverLan() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const SongItem trackA = makeLocalTrack(tmp.path(), QStringLiteral("lan_a.flac"), 200'000);
        const SongItem trackB = makeLocalTrack(tmp.path(), QStringLiteral("lan_b.flac"), 210'000);

        auto makeNode = [&](const QString& tag, LocalLibraryStore& lib, TogetherClient& client,
                            MockAudioEngine& audio, SettingsStore& settings, StatsTracker& stats,
                            SavedSongsStore& saved, OfflineAudioCache& offline, ProviderManager& providers) {
            lib.mergeScanned({trackA, trackB});
            return std::make_unique<PlaybackController>(
                &audio, &providers, &offline, &settings, &stats, &saved, &client, nullptr, nullptr,
                tmp.path() + QLatin1Char('/') + tag + QStringLiteral("_state.json"));
        };

        SettingsStore hSet(tmp.path() + QStringLiteral("/h_set.json"));
        StatsTracker hStats(tmp.path() + QStringLiteral("/h_stats.json"));
        SavedSongsStore hSaved(tmp.path() + QStringLiteral("/h_saved.json"));
        LocalLibraryStore hLib(tmp.path() + QStringLiteral("/h_lib.json"));
        OfflineAudioCache hOff(tmp.path() + QStringLiteral("/h_off"), 64);
        ProviderManager hProv(nullptr, nullptr, nullptr, &hLib);
        TogetherClient hClient;
        MockAudioEngine hAudio;
        auto hostCtrl = makeNode(QStringLiteral("host"), hLib, hClient, hAudio, hSet, hStats, hSaved, hOff, hProv);

        SettingsStore mSet(tmp.path() + QStringLiteral("/m_set.json"));
        StatsTracker mStats(tmp.path() + QStringLiteral("/m_stats.json"));
        SavedSongsStore mSaved(tmp.path() + QStringLiteral("/m_saved.json"));
        LocalLibraryStore mLib(tmp.path() + QStringLiteral("/m_lib.json"));
        OfflineAudioCache mOff(tmp.path() + QStringLiteral("/m_off"), 64);
        ProviderManager mProv(nullptr, nullptr, nullptr, &mLib);
        TogetherClient mClient;
        MockAudioEngine mAudio;
        auto memberCtrl = makeNode(QStringLiteral("member"), mLib, mClient, mAudio, mSet, mStats, mSaved, mOff, mProv);

        const QString addr = hClient.createLanRoom(QStringLiteral("Host"), 0);
        QVERIFY(!addr.isEmpty());
        const QString loopback = QStringLiteral("127.0.0.1:") + addr.mid(addr.lastIndexOf(QLatin1Char(':')) + 1);

        QVERIFY(mClient.joinLanRoom(loopback, QStringLiteral("Member1")));
        QTRY_VERIFY_WITH_TIMEOUT(mClient.isInRoom() && mClient.hasClockOffset(), 4000);

        // Host plays trackA -> idle Member starts trackA in Playing state
        hostCtrl->playList({trackA, trackB}, 0);
        QTRY_VERIFY_WITH_TIMEOUT(
            memberCtrl->currentSong().has_value() &&
            memberCtrl->currentSong()->id == trackA.id &&
            memberCtrl->playbackState() == PlaybackState::Playing,
            4000);

        // Host seeks to 60s -> Member follows seek
        hostCtrl->seekMs(60'000);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(memberCtrl->positionMs() - 60'000) < 6000, 4000);

        // Host pauses -> Member pauses (after 2-confirmation debounce)
        hostCtrl->pause();
        QTRY_VERIFY_WITH_TIMEOUT(memberCtrl->playbackState() == PlaybackState::Paused, 4000);

        // Host next() -> Member switches to trackB and resumes Playing
        hostCtrl->next(false);
        QTRY_VERIFY_WITH_TIMEOUT(
            memberCtrl->currentSong().has_value() &&
            memberCtrl->currentSong()->id == trackB.id &&
            memberCtrl->playbackState() == PlaybackState::Playing,
            4000);

        // Late-joiner Member2 joins -> immediately starts trackB
        SettingsStore m2Set(tmp.path() + QStringLiteral("/m2_set.json"));
        StatsTracker m2Stats(tmp.path() + QStringLiteral("/m2_stats.json"));
        SavedSongsStore m2Saved(tmp.path() + QStringLiteral("/m2_saved.json"));
        LocalLibraryStore m2Lib(tmp.path() + QStringLiteral("/m2_lib.json"));
        OfflineAudioCache m2Off(tmp.path() + QStringLiteral("/m2_off"), 64);
        ProviderManager m2Prov(nullptr, nullptr, nullptr, &m2Lib);
        TogetherClient m2Client;
        MockAudioEngine m2Audio;
        auto member2Ctrl = makeNode(QStringLiteral("member2"), m2Lib, m2Client, m2Audio, m2Set, m2Stats, m2Saved, m2Off, m2Prov);

        QVERIFY(m2Client.joinLanRoom(loopback, QStringLiteral("Member2")));
        QTRY_VERIFY_WITH_TIMEOUT(
            member2Ctrl->currentSong().has_value() &&
            member2Ctrl->currentSong()->id == trackB.id &&
            member2Ctrl->playbackState() == PlaybackState::Playing,
            4000);

        hClient.leaveRoom();
    }

    void togetherCandidateSelectionPrefersExactIdentityAndEdition() {
        auto makeCand = [](int64_t id, const char* src, const char* mid,
                           const char* title, const char* artist, int64_t durMs) {
            SongItem s;
            s.id = id;
            s.source = src;
            if (mid && mid[0] != '\0') s.sourceId = mid;
            s.name = title;
            s.artists.push_back(ArtistItem{std::nullopt, artist, std::nullopt});
            if (durMs > 0) s.durationMs = durMs;
            return s;
        };

        // Popular title with DJ remix first in search results must NOT pick DJ remix or wrong artist.
        TogetherTrack req;
        req.title = QStringLiteral("梨花香");
        req.artist = QStringLiteral("李宇春");
        req.sourceKey = QStringLiteral("netease");
        req.songId = QStringLiteral("110002");
        req.durationMs = 236000;

        const std::vector<SongItem> cands = {
            makeCand(9001, "netease", "", "梨花香 (DJ版)", "DJ清风", 106000),
            makeCand(9002, "qqmusic", "002abc", "梨花香", "云熙", 216000),
            makeCand(9003, "netease", "", "梨花香", "李宇春", 236500),
            makeCand(9004, "qqmusic", "003xyz", "梨花香", "李宇春", 236200),
        };
        const auto pickedExactId = PlaybackController::selectBestTogetherCandidate(req, {cands[0], cands[1], cands[2]});
        QVERIFY(pickedExactId.has_value());
        QCOMPARE(pickedExactId->id, int64_t{9003});

        // When numeric id is unavailable, still rejects DJ remix / wrong artist and prefers host source.
        req.songId.clear();
        const auto pickedMeta = PlaybackController::selectBestTogetherCandidate(req, cands);
        QVERIFY(pickedMeta.has_value());
        QCOMPARE(pickedMeta->id, int64_t{9003});

        // Exact sourceId wins immediately for QQ Music.
        TogetherTrack qqReq;
        qqReq.title = QStringLiteral("梨花香");
        qqReq.artist = QStringLiteral("杨佳莹");
        qqReq.sourceKey = QStringLiteral("qqmusic");
        qqReq.sourceId = QStringLiteral("002abc");
        qqReq.durationMs = 199000;
        const auto pickedMid = PlaybackController::selectBestTogetherCandidate(qqReq, cands);
        QVERIFY(pickedMid.has_value());
        QCOMPARE(pickedMid->id, int64_t{9002});
    }

    void togetherFollowerSmoothDriftAvoidsAudioDropouts() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const SongItem trackA = makeLocalTrack(tmp.path(), QStringLiteral("smooth_a.flac"), 240'000);

        SettingsStore hSet(tmp.path() + QStringLiteral("/sh_set.json"));
        StatsTracker hStats(tmp.path() + QStringLiteral("/sh_stats.json"));
        SavedSongsStore hSaved(tmp.path() + QStringLiteral("/sh_saved.json"));
        LocalLibraryStore hLib(tmp.path() + QStringLiteral("/sh_lib.json"));
        OfflineAudioCache hOff(tmp.path() + QStringLiteral("/sh_off"), 64);
        ProviderManager hProv(nullptr, nullptr, nullptr, &hLib);
        TogetherClient hClient;
        MockAudioEngine hAudio;
        hLib.mergeScanned({trackA});
        PlaybackController hostCtrl(&hAudio, &hProv, &hOff, &hSet, &hStats, &hSaved, &hClient, nullptr, nullptr,
                                    tmp.path() + QStringLiteral("/sh_state.json"));

        SettingsStore mSet(tmp.path() + QStringLiteral("/sm_set.json"));
        StatsTracker mStats(tmp.path() + QStringLiteral("/sm_stats.json"));
        SavedSongsStore mSaved(tmp.path() + QStringLiteral("/sm_saved.json"));
        LocalLibraryStore mLib(tmp.path() + QStringLiteral("/sm_lib.json"));
        OfflineAudioCache mOff(tmp.path() + QStringLiteral("/sm_off"), 64);
        ProviderManager mProv(nullptr, nullptr, nullptr, &mLib);
        TogetherClient mClient;
        MockAudioEngine mAudio;
        mLib.mergeScanned({trackA});
        PlaybackController memberCtrl(&mAudio, &mProv, &mOff, &mSet, &mStats, &mSaved, &mClient, nullptr, nullptr,
                                      tmp.path() + QStringLiteral("/sm_state.json"));

        const QString addr = hClient.createLanRoom(QStringLiteral("Host"), 0);
        QVERIFY(!addr.isEmpty());
        const QString loopback = QStringLiteral("127.0.0.1:") + addr.mid(addr.lastIndexOf(QLatin1Char(':')) + 1);

        QVERIFY(mClient.joinLanRoom(loopback, QStringLiteral("Member")));
        QTRY_VERIFY_WITH_TIMEOUT(mClient.isInRoom() && mClient.hasClockOffset(), 4000);

        hostCtrl.playList({trackA}, 0);
        QTRY_VERIFY_WITH_TIMEOUT(
            memberCtrl.currentSong().has_value() &&
            memberCtrl.currentSong()->id == trackA.id &&
            memberCtrl.playbackState() == PlaybackState::Playing,
            4000);

        // 1. Moderate drift (member falls behind host by ~1500ms) -> speed up smoothly, NO hard seek.
        const int seeksBeforeDrift = mAudio.seekCallCount;
        hAudio.simulatePosition(20'000);
        mAudio.simulatePosition(18'500);
        QTRY_VERIFY_WITH_TIMEOUT(mAudio.speed() > 1.01, 4000);
        QCOMPARE(mAudio.seekCallCount, seeksBeforeDrift);

        // 2. Caught up within deadzone (<= 200ms) -> speed restores to 1.0.
        mAudio.simulatePosition(19'950);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(mAudio.speed() - 1.0) < 0.005, 4000);

        // 3. Explicit host jump (+60s) -> immediate seek and speed resets to 1.0.
        hostCtrl.seekMs(80'000);
        QTRY_VERIFY_WITH_TIMEOUT(mAudio.seekCallCount > seeksBeforeDrift &&
                                 std::abs(memberCtrl.positionMs() - 80'000) < 4000,
                                 4000);
        QVERIFY(std::abs(mAudio.speed() - 1.0) < 0.005);

        // 4. Leaving room resets any active speed nudge to 1.0.
        mAudio.simulatePosition(78'500);
        QTRY_VERIFY_WITH_TIMEOUT(mAudio.speed() > 1.01, 4000);
        mClient.leaveRoom();
        QVERIFY(std::abs(mAudio.speed() - 1.0) < 0.005);

        hClient.leaveRoom();
    }
};

QTEST_GUILESS_MAIN(PlaybackControllerTest)
#include "test_playback_controller.moc"
