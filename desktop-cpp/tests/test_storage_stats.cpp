#include "core/CredentialStore.hpp"
#include "core/CrossSourceMatcher.hpp"
#include "core/LocalScanner.hpp"
#include "core/LocalStore.hpp"
#include "core/SettingsStore.hpp"
#include "core/StatsTracker.hpp"

#include <QDate>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTime>
#include <QTimeZone>
#include <QtTest/QtTest>

using namespace arris;

namespace {

SongItem makeNcmSong(int64_t id,
                     const char* name,
                     const char* artist = "Jay Chou",
                     int64_t durationMs = 240000) {
    SongItem s;
    s.id = id;
    s.name = name;
    s.source = "netease";
    if (artist && artist[0] != '\0') {
        s.artists.push_back(ArtistItem{std::nullopt, artist, std::nullopt});
    }
    if (durationMs > 0) s.durationMs = durationMs;
    return s;
}

SongItem makeQqSong(int64_t rawId,
                    const char* mid,
                    const char* name,
                    const char* artist = "Jay Chou",
                    int64_t durationMs = 240000) {
    SongItem s;
    s.id = makeQqId(rawId, mid);
    s.name = name;
    s.source = "qqmusic";
    s.sourceId = mid;
    if (artist && artist[0] != '\0') {
        s.artists.push_back(ArtistItem{std::nullopt, artist, std::nullopt});
    }
    if (durationMs > 0) s.durationMs = durationMs;
    return s;
}

SongItem makeBiliSong(int64_t auid, const char* name) {
    SongItem s;
    s.id = makeBiliAudioId(auid);
    s.name = name;
    s.source = "bilibili";
    s.sourceId = "au:" + std::to_string(auid);
    s.artists.push_back(ArtistItem{std::nullopt, "UP", std::nullopt});
    s.durationMs = 180000;
    return s;
}

SongItem makeLocalSong(const QString& path, const char* name) {
    SongItem s;
    const std::string p = path.toStdString();
    s.id = makeLocalId(p);
    s.name = name;
    s.source = "local";
    s.localPath = p;
    s.artists.push_back(ArtistItem{std::nullopt, "Local", std::nullopt});
    s.durationMs = 200000;
    return s;
}

QByteArray makeMinimalWavBytes(int sampleRate = 8000, int durationSec = 1) {
    const uint32_t dataSize = static_cast<uint32_t>(sampleRate * durationSec * 2);
    const uint32_t riffSize = 36 + dataSize;
    QByteArray out;
    out.append("RIFF", 4);
    auto appendLE32 = [&](uint32_t v) {
        out.append(static_cast<char>(v & 0xFF));
        out.append(static_cast<char>((v >> 8) & 0xFF));
        out.append(static_cast<char>((v >> 16) & 0xFF));
        out.append(static_cast<char>((v >> 24) & 0xFF));
    };
    auto appendLE16 = [&](uint16_t v) {
        out.append(static_cast<char>(v & 0xFF));
        out.append(static_cast<char>((v >> 8) & 0xFF));
    };
    appendLE32(riffSize);
    out.append("WAVEfmt ", 8);
    appendLE32(16);
    appendLE16(1); // PCM
    appendLE16(1); // mono
    appendLE32(static_cast<uint32_t>(sampleRate));
    appendLE32(static_cast<uint32_t>(sampleRate * 2));
    appendLE16(2); // block align
    appendLE16(16); // bits per sample
    out.append("data", 4);
    appendLE32(dataSize);
    out.append(QByteArray(static_cast<qsizetype>(dataSize), '\0'));
    return out;
}

} // namespace

class TestStorageStats : public QObject {
    Q_OBJECT

private slots:
    // ---------------- SettingsStore ----------------
    void settingsRoundtripAndClamp() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("settings.json"));

        SettingsStore store(path);
        QSignalSpy spy(&store, &SettingsStore::settingsChanged);

        // Verify defaults
        QCOMPARE(store.settings().themeMode, 0);
        QCOMPARE(store.settings().accentIndex, 0);
        QCOMPARE(store.settings().accentSource, 0);
        QCOMPARE(store.settings().quality, QStringLiteral("lossless"));
        QCOMPARE(store.settings().volume, 80);
        QCOMPARE(store.settings().offlineCacheLimitMb, 1024);
        QCOMPARE(store.settings().relayBaseUrl, QStringLiteral("https://arris.de5.net"));
        QCOMPARE(store.settings().windowWidth, 1280);
        QCOMPARE(store.settings().windowHeight, 820);
        QCOMPARE(store.settings().eqPresetName, QStringLiteral("平直"));

        store.update([](AppSettings& s) {
            s.themeMode = 9;
            s.accentIndex = -2;
            s.accentSource = 5;
            s.quality = QStringLiteral("hires");
            s.gaplessEnabled = true;
            s.vipTrialPlayback = false;
            s.volume = 150;
            s.bilibiliEnabled = true;
            s.showTranslation = false;
            s.showRomanization = true;
            s.lyricFontScale = 5.0;
            s.lyricWordAnimMode = 1;
            s.ttmlEnabled = false;
            s.ttmlFirst = true;
            s.eqEnabled = true;
            s.eqPresetName = QStringLiteral("Bass");
            s.eqGainsMb = {300, 200, 100, 0, -100, -200, 0, 100, 200, 300};
            s.offlineCacheLimitMb = 10; // below min 64
            s.localMusicDirs = {QStringLiteral("/music/a"), QStringLiteral("/music/b")};
            s.sidebarCollapsed = true;
            s.playlistListMode = true;
            s.collapsedPlaylistSections = {QStringLiteral("created")};
            s.windowWidth = 1440;
            s.windowHeight = 900;
        });
        QCOMPARE(spy.count(), 1);
        QCOMPARE(store.settings().themeMode, 2);
        QCOMPARE(store.settings().accentIndex, 0);
        QCOMPARE(store.settings().accentSource, 2);
        QCOMPARE(store.settings().volume, 100);
        QCOMPARE(store.settings().lyricFontScale, 2.5);
        QCOMPARE(store.settings().offlineCacheLimitMb, 64);

        // Reload in new store instance
        SettingsStore reloaded(path);
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.settings(), store.settings());

        // Upper clamp for offlineCacheLimitMb
        reloaded.update([](AppSettings& s) { s.offlineCacheLimitMb = 999999; });
        QCOMPARE(reloaded.settings().offlineCacheLimitMb, 16384);
    }

    void credentialsRoundTrip() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString path = CredentialStore::filePath(tmp.filePath(QStringLiteral("配置 目录")));
        QVERIFY(CredentialStore::load(path).isEmpty());
        const QJsonObject sample{{QStringLiteral("qqCookie"), QStringLiteral("dummy-token-测试")}};
        QVERIFY(CredentialStore::save(path, sample));
        QCOMPARE(CredentialStore::load(path), sample);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
#ifdef Q_OS_WIN
        QVERIFY(!file.readAll().contains("dummy-token"));
#else
        QVERIFY(file.readAll().contains("dummy-token"));
        QVERIFY(!(file.permissions() & (QFile::ReadGroup | QFile::ReadOther |
                                        QFile::WriteGroup | QFile::WriteOther)));
#endif
        file.close();
        QVERIFY(CredentialStore::save(path, {}));
        QVERIFY(CredentialStore::load(path).isEmpty());
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("not a credential file");
        file.close();
        QVERIFY(CredentialStore::load(path).isEmpty());
        QVERIFY(!CredentialStore::save(path + QStringLiteral("/invalid"), sample));
    }

#ifdef Q_OS_WIN
    void settingsWindowsPaths() {
#ifdef ARRIS_LEGACY_WIN7
        QCOMPARE(QStringLiteral(ARRIS_APP_ID), QStringLiteral("arris-desktop-legacy"));
#else
        QCOMPARE(QStringLiteral(ARRIS_APP_ID), QStringLiteral("arris-desktop"));
#endif
        const auto root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        QVERIFY(QDir::isAbsolutePath(root));
        QCOMPARE(SettingsStore::configDir(), root + QStringLiteral("/config"));
        QCOMPARE(SettingsStore::dataDir(), root + QStringLiteral("/data"));
        QCOMPARE(SettingsStore::cacheDir(), root + QStringLiteral("/cache"));
    }
#else
    void settingsXdgHelpers() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        struct EnvGuard {
            const char* key;
            bool wasSet;
            QByteArray oldVal;
            explicit EnvGuard(const char* k)
                : key(k), wasSet(qEnvironmentVariableIsSet(k)), oldVal(qgetenv(k)) {}
            ~EnvGuard() {
                if (wasSet) qputenv(key, oldVal);
                else qunsetenv(key);
            }
        };
        EnvGuard g1("XDG_CONFIG_HOME"), g2("XDG_DATA_HOME"), g3("XDG_CACHE_HOME");

        const QString cfg = dir.filePath(QStringLiteral("cfg"));
        const QString data = dir.filePath(QStringLiteral("data"));
        const QString cache = dir.filePath(QStringLiteral("cache"));
        qputenv("XDG_CONFIG_HOME", cfg.toUtf8());
        qputenv("XDG_DATA_HOME", data.toUtf8());
        qputenv("XDG_CACHE_HOME", cache.toUtf8());

        QCOMPARE(SettingsStore::configDir(), cfg + QStringLiteral("/arris-desktop"));
        QCOMPARE(SettingsStore::dataDir(), data + QStringLiteral("/arris-desktop"));
        QCOMPARE(SettingsStore::cacheDir(), cache + QStringLiteral("/arris-desktop"));
    }

#endif

    // ---------------- LocalScanner ----------------
    void localScannerBasic() {
        QVERIFY(LocalScanner::isSupportedExtension(QStringLiteral("/a/b/c.FLAC")));
        QVERIFY(LocalScanner::isSupportedExtension(QStringLiteral("/a/b/c.mp3")));
        QVERIFY(LocalScanner::isSupportedExtension(QStringLiteral("/a/b/c.opus")));
        QVERIFY(!LocalScanner::isSupportedExtension(QStringLiteral("/a/b/c.txt")));
        QVERIFY(!LocalScanner::scanFile(QStringLiteral("/does/not/exist.flac")).has_value());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString wavPath = dir.filePath(QStringLiteral("测试 音频.wav"));
        QFile f(wavPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(makeMinimalWavBytes(8000, 1));
        f.close();

        QFile ignored(dir.filePath(QStringLiteral("readme.txt")));
        QVERIFY(ignored.open(QIODevice::WriteOnly));
        ignored.write("hello");
        ignored.close();

        const auto scanned = LocalScanner::scanDirectory(dir.path(), dir.filePath(QStringLiteral("covers")));
        QCOMPARE(scanned.size(), size_t{1});
        QCOMPARE(scanned[0].resolvedSource(), MusicSource::Local);
        QVERIFY(isLocalId(scanned[0].id));
        QCOMPARE(scanned[0].nameQ(), QStringLiteral("测试 音频"));
        QVERIFY(scanned[0].durationMs.has_value());
        QVERIFY(*scanned[0].durationMs >= 900 && *scanned[0].durationMs <= 1100);
    }

    // ---------------- LocalPlaylistStore (7 tombstone rules) ----------------
    void localPlaylistAllSevenRulesAndMaintenance() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("playlists.json"));

        LocalPlaylistStore store(path);
        Playlist remote;
        remote.key = PlaylistKey{MusicSource::Netease, "1001", "u1"};
        remote.name = "My Remote";
        remote.dirId = 42;

        const SongItem s1 = makeNcmSong(1, "A");
        const SongItem s2 = makeNcmSong(2, "B");
        const SongItem s3 = makeNcmSong(3, "C");
        const SongItem sLocal = makeNcmSong(99, "Manual");

        // Rule 1: Remote has + local absent + not tombstoned -> add Remote
        auto r1 = store.syncRemote(remote, {s1, s2}, 1000);
        QCOMPARE(r1.added, 2);
        QCOMPARE(r1.skipped, 0);
        QCOMPARE(store.visibleTracks(remote.key).size(), size_t{2});
        QCOMPARE(store.tracks(remote.key)[0].origin, LocalTrackOrigin::Remote);

        // Rule 5: Manual add -> origin Local, appended to tail
        QVERIFY(store.addTrack(remote.key, sLocal, 1100));
        auto t = store.tracks(remote.key);
        QCOMPARE(t.size(), size_t{3});
        QCOMPARE(t[2].trackKey.id, int64_t{99});
        QCOMPARE(t[2].origin, LocalTrackOrigin::Local);

        // Rule 2 (s1 stays untouched) + Rule 3 (s2 absent from remote stays) + Rule 1 (s3 appended)
        auto r2 = store.syncRemote(remote, {s1, s3}, 1200);
        QCOMPARE(r2.added, 1);
        QCOMPARE(r2.skipped, 0);
        t = store.tracks(remote.key);
        QCOMPARE(t.size(), size_t{4});
        QCOMPARE(t[0].trackKey.id, int64_t{1});
        QCOMPARE(t[0].addedAt, int64_t{1000}); // untouched
        QCOMPARE(t[1].trackKey.id, int64_t{2}); // kept (add-only)
        QCOMPARE(t[2].trackKey.id, int64_t{99}); // manual kept
        QCOMPARE(t[3].trackKey.id, int64_t{3}); // appended

        // Rule 6: Remove marks tombstoned in-place (never physically deletes)
        QVERIFY(store.removeTrack(remote.key, s1.trackKey(), 1300));
        t = store.tracks(remote.key);
        QCOMPARE(t.size(), size_t{4});
        QVERIFY(t[0].tombstoned);
        QCOMPARE(store.visibleTracks(remote.key).size(), size_t{3});

        // Rule 4: Remote has + tombstoned -> skip (must NOT resurrect)
        auto r3 = store.syncRemote(remote, {s1, s3}, 1400);
        QCOMPARE(r3.added, 0);
        QCOMPARE(r3.skipped, 1);
        QVERIFY(store.tracks(remote.key)[0].tombstoned);
        QCOMPARE(store.visibleTracks(remote.key).size(), size_t{3});

        // Persistence roundtrip preserves tombstone
        LocalPlaylistStore reloaded(path);
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.tracks(remote.key).size(), size_t{4});
        QVERIFY(reloaded.tracks(remote.key)[0].tombstoned);

        // Rule 7: Manual re-add clears tombstone, promotes to Local, preserves index
        QVERIFY(reloaded.addTrack(remote.key, s1, 1500));
        t = reloaded.tracks(remote.key);
        QCOMPARE(t[0].trackKey.id, int64_t{1});
        QVERIFY(!t[0].tombstoned);
        QCOMPARE(t[0].origin, LocalTrackOrigin::Local);

        // Clear preserves tombstones on remote-origin tracks so cleared remote tracks don't resurrect
        QVERIFY(reloaded.removeTrack(remote.key, s2.trackKey(), 1600));
        QVERIFY(reloaded.clearPlaylist(remote.key, 1700));
        QCOMPARE(reloaded.visibleTracks(remote.key).size(), size_t{0});
        auto r4 = reloaded.syncRemote(remote, {s2}, 1800);
        QCOMPARE(r4.added, 0);
        QCOMPARE(r4.skipped, 1);

        // Delete drops metadata & tombstones
        QVERIFY(reloaded.deletePlaylist(remote.key));
        QVERIFY(!reloaded.findPlaylist(remote.key).has_value());
        QCOMPARE(reloaded.tracks(remote.key).size(), size_t{0});

        // Rename on local-only playlist
        auto lp = reloaded.createPlaylist("Initial", 2000);
        QVERIFY(!lp.hasRemoteSource());
        QVERIFY(reloaded.renamePlaylist(lp.key, "Renamed", 2100));
        QCOMPARE(reloaded.findPlaylist(lp.key)->name, std::string("Renamed"));
    }

    void localPlaylistTrimToLimit() {
        std::vector<LocalPlaylistTrack> list;
        // 3 live tracks + 3 tombstones (oldest addedAt=1, 2, 3), limit = 4 => drops addedAt=1 and 2
        for (int i = 1; i <= 3; ++i) {
            list.push_back(LocalPlaylistTrack{
                TrackKey::of("netease", i), LocalTrackOrigin::Remote, i * 10, true, makeNcmSong(i, "T")});
        }
        for (int i = 4; i <= 6; ++i) {
            list.push_back(LocalPlaylistTrack{
                TrackKey::of("netease", i), LocalTrackOrigin::Local, i * 10, false, makeNcmSong(i, "L")});
        }

        const auto trimmed = LocalPlaylistSync::trimToLimit(list, 4);
        QCOMPARE(trimmed.size(), size_t{4});
        // Oldest tombstones (1, 2) dropped; newest tombstone (3) and all live tracks (4, 5, 6) kept
        QCOMPARE(trimmed[0].trackKey.id, int64_t{3});
        QCOMPARE(trimmed[1].trackKey.id, int64_t{4});
        QCOMPARE(trimmed[2].trackKey.id, int64_t{5});
        QCOMPARE(trimmed[3].trackKey.id, int64_t{6});

        // Drops all 3 tombstones but never drops live tracks when live > maxTracks
        const auto liveOnly = LocalPlaylistSync::trimToLimit(list, 2);
        QCOMPARE(liveOnly.size(), size_t{3});
        for (const auto& tr : liveOnly) {
            QVERIFY(!tr.tombstoned);
        }
    }

    // ---------------- SavedSongsStore ----------------
    void savedSongsAllSevenRulesAndCap() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("saved.json"));

        SavedSongsStore store(path);
        const SongItem n1 = makeNcmSong(10, "N1");
        const SongItem n2 = makeNcmSong(20, "N2");
        const SongItem n3 = makeNcmSong(30, "N3");
        const SongItem q1 = makeQqSong(10, "qqmid1", "Q1");

        // Remote like gate
        QVERIFY(SavedSongSync::isRemoteLikeEligible(n1.id));
        QVERIFY(!SavedSongSync::isRemoteLikeEligible(q1.id));
        QVERIFY(!SavedSongSync::isRemoteLikeEligible(makeBiliSong(123, "B").id));
        QVERIFY(!SavedSongSync::isRemoteLikeEligible(makeLocalSong(QStringLiteral("/a.flac"), "L").id));

        // Rule 1
        store.syncRemote({n1, n2}, 100);
        QCOMPARE(store.visibleSongs().size(), size_t{2});
        QVERIFY(store.isLiked(n1.trackKey()));

        // Rule 5: manual add prepends to head
        QVERIFY(store.toggleLike(q1, 200));
        QVERIFY(store.isLiked(q1.trackKey()));
        QCOMPARE(store.visibleSongs()[0].id, q1.id);

        // Rule 2 (n1 kept) + Rule 3 (n2 & q1 kept) + Rule 1 (n3 added)
        store.syncRemote({n1, n3}, 300);
        auto vis = store.visibleSongs();
        QCOMPARE(vis.size(), size_t{4});
        QCOMPARE(vis[0].id, q1.id); // manual stays at head
        QCOMPARE(vis[1].id, n1.id);
        QCOMPARE(vis[2].id, n3.id);
        QCOMPARE(vis[3].id, n2.id); // add-only kept

        // Rule 6: remove tombstones in-place
        QVERIFY(!store.toggleLike(n1, 400));
        QVERIFY(!store.isLiked(n1.trackKey()));

        // Rule 4: sync does not resurrect tombstoned n1
        store.syncRemote({n1, n3}, 500);
        QVERIFY(!store.isLiked(n1.trackKey()));

        // Roundtrip
        SavedSongsStore reloaded(path);
        QVERIFY(reloaded.load());
        QVERIFY(!reloaded.isLiked(n1.trackKey()));
        QVERIFY(reloaded.isLiked(q1.trackKey()));

        // Rule 7: re-add clears tombstone & moves to head
        QVERIFY(reloaded.addSong(n1, 600));
        QVERIFY(reloaded.isLiked(n1.trackKey()));
        QCOMPARE(reloaded.visibleSongs()[0].id, n1.id);

        // MAX_TOMBSTONES = 500 cap at tail
        std::vector<SavedSongEntry> entries;
        entries.push_back(SavedSongEntry{q1.trackKey(), SavedSongOrigin::Local, 1, false, q1});
        for (int i = 1; i <= 550; ++i) {
            SongItem s = makeNcmSong(1000 + i, "S");
            entries.push_back(SavedSongEntry{s.trackKey(), SavedSongOrigin::Remote, i, true, s});
        }
        const auto bounded = SavedSongSync::boundTombstones(entries);
        int tombstones = 0;
        for (const auto& e : bounded) {
            if (e.tombstoned) ++tombstones;
        }
        QCOMPARE(tombstones, SavedSongSync::kMaxTombstones);
        QCOMPARE(bounded[0].trackKey, q1.trackKey()); // live untouched at head
        QVERIFY(bounded.back().tombstoned);
    }

    // ---------------- SearchHistoryStore & LocalLibraryStore ----------------
    void searchHistoryCapAndTtl() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("history.json"));
        SearchHistoryStore store(path);

        const int64_t t0 = 1'700'000'000'000LL;
        for (int i = 1; i <= 12; ++i) {
            store.addSong(makeNcmSong(i, "Song"), t0 + i * 1000);
        }
        auto songs = store.items(SearchHistorySection::Songs, t0 + 20000);
        QCOMPARE(songs.size(), size_t{10});
        QCOMPARE(songs[0].id, int64_t{12}); // newest first
        QCOMPARE(songs[9].id, int64_t{3});

        // Dedupe across sources: QQ song with same raw numeric id is distinct due to bit62, and explicit source
        store.addSong(makeQqSong(12, "m12", "QQ12"), t0 + 30000);
        QCOMPARE(store.items(SearchHistorySection::Songs, t0 + 31000).size(), size_t{10});
        QCOMPARE(store.items(SearchHistorySection::Songs, t0 + 31000)[0].source, QStringLiteral("qqmusic"));

        // Album section independent
        SearchHistoryItem alb;
        alb.id = 500;
        alb.title = QStringLiteral("Album");
        store.add(SearchHistorySection::Albums, alb, t0);
        QCOMPARE(store.items(SearchHistorySection::Albums, t0 + 1000).size(), size_t{1});

        // TTL expiry (14 days)
        const int64_t expiredNow = t0 + SearchHistoryStore::kTtlMs + 60000;
        QCOMPARE(store.items(SearchHistorySection::Songs, expiredNow).size(), size_t{0});
        QCOMPARE(store.items(SearchHistorySection::Albums, expiredNow).size(), size_t{0});

        // LocalLibraryStore
        LocalLibraryStore lib(dir.filePath(QStringLiteral("lib.json")));
        const QString existingFile = dir.filePath(QStringLiteral("exist.wav"));
        QFile ef(existingFile);
        QVERIFY(ef.open(QIODevice::WriteOnly));
        ef.write("x");
        ef.close();
        const SongItem existSong = makeLocalSong(existingFile, "Exist");
        const SongItem missingSong = makeLocalSong(dir.filePath(QStringLiteral("gone.wav")), "Gone");
        QCOMPARE(lib.mergeScanned({existSong, missingSong}), 2);
        QCOMPARE(lib.removeMissing(), 1);
        LocalLibraryStore libReloaded(lib.filePath());
        QVERIFY(libReloaded.load());
        QCOMPARE(libReloaded.songs().size(), size_t{1});
        QCOMPARE(libReloaded.songs()[0].id, existSong.id);
    }

    // ---------------- StatsTracker ----------------
    void statsMathAndTracker() {
        // listenDelta filtering
        QCOMPARE(StatsMath::listenDelta(true, 1000, 1500, 10000, 10500), int64_t{500});
        QCOMPARE(StatsMath::listenDelta(false, 1000, 1500, 10000, 10500), int64_t{0}); // paused
        QCOMPARE(StatsMath::listenDelta(true, 5000, 3000, 10000, 10500), int64_t{0}); // backward
        QCOMPARE(StatsMath::listenDelta(true, 1000, 6000, 10000, 10500), int64_t{0}); // seek forward
        QCOMPARE(StatsMath::listenDelta(true, 1000, 13000, 10000, 30000), int64_t{0}); // > 10s cap
        // Clock moved backwards: wallDelta clamps to 0, small 500ms tick still allowed via 1s tolerance
        QCOMPARE(StatsMath::listenDelta(true, 1000, 1500, 20000, 10000), int64_t{500});

        // countsAsPlay
        QVERIFY(StatsMath::countsAsPlay(30000, 300000));
        QVERIFY(!StatsMath::countsAsPlay(29999, 300000));
        QVERIFY(StatsMath::countsAsPlay(8000, 10000));   // 80% short track
        QVERIFY(!StatsMath::countsAsPlay(7999, 10000));
        QVERIFY(!StatsMath::countsAsPlay(10000, 0));     // no duration & < 30s

        // dayAxisLabel unpadded
        QCOMPARE(StatsMath::dayAxisLabel(QStringLiteral("2026-02-04")), QStringLiteral("4"));
        QCOMPARE(StatsMath::dayAxisLabel(QStringLiteral("2026-02-14")), QStringLiteral("14"));

        // Midnight split in UTC
        const QTimeZone utc = QTimeZone::utc();
        const int64_t beforeMidnight = QDateTime(QDate(2026, 2, 3), QTime(23, 59, 58), utc).toMSecsSinceEpoch();
        const int64_t afterMidnight = QDateTime(QDate(2026, 2, 4), QTime(0, 0, 3), utc).toMSecsSinceEpoch();
        const auto slices = StatsMath::splitAcrossDays(beforeMidnight, afterMidnight, utc);
        QCOMPARE(slices.size(), size_t{2});
        QCOMPARE(slices[0].dayKey, QStringLiteral("2026-02-03"));
        QCOMPARE(slices[0].ms, int64_t{2000});
        QCOMPARE(slices[1].dayKey, QStringLiteral("2026-02-04"));
        QCOMPARE(slices[1].ms, int64_t{3000});

        // Tracker: loop restart + midnight split + save/load + series
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("stats.json"));
        StatsTracker tracker(path, utc);

        const SongItem shortSong = makeNcmSong(77, "Short", "Artist", 20000);
        int64_t now = beforeMidnight - 16000;
        // Listen 19s across midnight (5s ticks) -> >= 80% => 1 play
        tracker.recordSample(shortSong, true, 0, 20000, now);
        tracker.recordSample(shortSong, true, 5000, 20000, now + 5000);
        tracker.recordSample(shortSong, true, 10000, 20000, now + 10000);
        tracker.recordSample(shortSong, true, 15000, 20000, now + 15000);
        tracker.recordSample(shortSong, true, 19000, 20000, now + 19000); // crosses midnight!
        QCOMPARE(tracker.totalPlays(), int64_t{1});
        QCOMPARE(tracker.totalMs(), int64_t{19000});
        QCOMPARE(tracker.activeDays(), 2);

        // Single-track loop restart back to 0 from 19s (>= 90% of 20s)
        tracker.recordSample(shortSong, true, 0, 20000, now + 20000);
        tracker.recordSample(shortSong, true, 5000, 20000, now + 25000);
        tracker.recordSample(shortSong, true, 10000, 20000, now + 30000);
        tracker.recordSample(shortSong, true, 16000, 20000, now + 36000);
        QCOMPARE(tracker.totalPlays(), int64_t{2}); // second loop counted separately
        QCOMPARE(tracker.totalMs(), int64_t{35000});

        const auto series = tracker.recentDaySeries(14, afterMidnight);
        QCOMPARE(series.size(), size_t{14});
        QCOMPARE(series.back().dayKey, QStringLiteral("2026-02-04"));
        QCOMPARE(series.back().label, QStringLiteral("4"));
        QVERIFY(series.back().ms > 0);
        QCOMPARE(series[0].ms, int64_t{0});

        QCOMPARE(tracker.topSongs(20).size(), size_t{1});
        QCOMPARE(tracker.sourceShares().size(), size_t{1});
        QCOMPARE(tracker.sourceShares()[0].percent, 100);
        QCOMPARE(tracker.dailyAverageMs(), tracker.totalMs() / 2);

        QVERIFY(tracker.save());
        StatsTracker loaded(path, utc);
        QVERIFY(loaded.load());
        QCOMPARE(loaded.totalMs(), tracker.totalMs());
        QCOMPARE(loaded.totalPlays(), tracker.totalPlays());

        // Pruning bounds (500 songs, 400 day buckets), scalars preserved
        const int64_t baseDay = QDateTime(QDate(2025, 1, 1), QTime(12, 0, 0), utc).toMSecsSinceEpoch();
        for (int i = 0; i < 520; ++i) {
            SongItem s = makeNcmSong(2000 + i, "Many", "A", 60000);
            const int64_t t = baseDay + static_cast<int64_t>(i) * 86400'000LL;
            loaded.recordSample(s, true, 0, 60000, t);
            loaded.recordSample(s, true, 1000, 60000, t + 1000);
        }
        const int64_t totalBeforePrune = loaded.totalMs();
        loaded.prune();
        QCOMPARE(loaded.snapshot().songs.size(), qsizetype{StatsLimits::kMaxSongs});
        QCOMPARE(loaded.snapshot().byDay.size(), qsizetype{StatsLimits::kMaxDayBuckets});
        QCOMPARE(loaded.totalMs(), totalBeforePrune); // scalar never pruned

        loaded.clear();
        QCOMPARE(loaded.totalMs(), int64_t{0});
        QCOMPARE(loaded.totalPlays(), int64_t{0});
    }

    // ---------------- CrossSourceMatcher ----------------
    void crossSourceNormalizationAndMatching() {
        QCOMPARE(NameNormalizer::normalize(QStringLiteral("叶惠美（Deluxe Edition）")),
                 QStringLiteral("叶惠美"));
        QCOMPARE(NameNormalizer::normalize(QStringLiteral("ＡＢＣ Remastered - 豪华版")),
                 QStringLiteral("abc"));
        // Simplified/Traditional folding enabled for common music/artist chars
        QCOMPARE(NameNormalizer::normalize(QStringLiteral("周杰伦")),
                 NameNormalizer::normalize(QStringLiteral("周杰倫")));
        // Hyphenated edition suffix matches bracketed edition
        QCOMPARE(NameNormalizer::normalize(QStringLiteral("晴天 - Live")),
                 NameNormalizer::normalize(QStringLiteral("晴天 (Live)")));

        const auto liveKinds = NameNormalizer::editionKinds(QStringLiteral("晴天 (Live)"));
        QVERIFY(liveKinds.contains(QStringLiteral("live")));
        QCOMPARE(liveKinds.size(), 1);

        const auto instKinds = NameNormalizer::editionKinds(QStringLiteral("晴天（伴奏）"));
        QVERIFY(instKinds.contains(QStringLiteral("instrumental")));

        const auto remixKinds = NameNormalizer::editionKinds(QStringLiteral("Song [Remix]"));
        QVERIFY(remixKinds.contains(QStringLiteral("remix")));

        const auto acousticKinds = NameNormalizer::editionKinds(QStringLiteral("Song (Acoustic)"));
        QVERIFY(acousticKinds.contains(QStringLiteral("acoustic")));

        const auto coverKinds = NameNormalizer::editionKinds(QStringLiteral("Song （翻唱）"));
        QVERIFY(coverKinds.contains(QStringLiteral("cover")));

        const auto demoKinds = NameNormalizer::editionKinds(QStringLiteral("Song Demo"));
        QVERIFY(demoKinds.contains(QStringLiteral("demo")));

        // Matching NetEase <-> QQ
        const SongItem target = makeNcmSong(1, "晴天", "周杰伦", 269000);
        const SongItem qqExact = makeQqSong(100, "m1", "晴天", "周杰伦", 269500);
        const SongItem qqFarDur = makeQqSong(101, "m2", "晴天", "周杰伦", 290000); // >10s off
        const SongItem qqLive = makeQqSong(102, "m3", "晴天 (Live)", "周杰伦", 269000);
        const SongItem ncmSame = makeNcmSong(2, "晴天", "周杰伦", 269000); // same source
        const SongItem bili = makeBiliSong(3, "晴天");
        const SongItem qqClose = makeQqSong(103, "m4", "晴天", "周杰伦", 275000); // +6s ok, lower score

        QVERIFY(CrossSourceMatcher::scoreMatch(target, ncmSame) == 0.0);
        QVERIFY(CrossSourceMatcher::scoreMatch(target, bili) == 0.0);
        QVERIFY(CrossSourceMatcher::scoreMatch(target, qqLive) == 0.0);
        QVERIFY(CrossSourceMatcher::scoreMatch(target, qqFarDur) == 0.0);

        const double sExact = CrossSourceMatcher::scoreMatch(target, qqExact);
        const double sClose = CrossSourceMatcher::scoreMatch(target, qqClose);
        QVERIFY(sExact > sClose);
        QCOMPARE(sExact, 1.0);

        double bestScore = 0.0;
        const auto best = CrossSourceMatcher::findBestMatch(
            target, {qqFarDur, qqLive, qqClose, qqExact, ncmSame, bili}, &bestScore);
        QVERIFY(best.has_value());
        QCOMPARE(best->id, qqExact.id);
        QCOMPARE(bestScore, 1.0);

        // Matching identical editionKinds succeeds
        const SongItem ncmLive = makeNcmSong(5, "晴天（现场）", "周杰伦", 300000);
        QVERIFY(CrossSourceMatcher::scoreMatch(ncmLive, makeQqSong(104, "m5", "晴天 (Live)", "周杰伦", 301000)) > 0.9);
    }

    void savedSongsStoreBatchAddIsFastAndIdempotent() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString filePath = tmp.filePath(QStringLiteral("saved_songs.json"));
        SavedSongsStore store(filePath);

        SongItem removed = makeNcmSong(42, "Previously Removed", "Artist", 200000);
        QVERIFY(store.addSong(removed, 1000));
        QVERIFY(store.removeSong(removed.trackKey()));
        QVERIFY(!store.isLiked(removed.trackKey()));

        std::vector<SongItem> batch;
        batch.reserve(1502);
        batch.push_back(removed);
        for (int i = 1; i <= 1500; ++i) {
            const std::string title = "Track " + std::to_string(i);
            batch.push_back(makeNcmSong(1000 + i, title.c_str(), "Artist", 180000));
        }
        batch.push_back(makeNcmSong(1005, "Track 5 Duplicate", "Artist", 180000));

        QElapsedTimer et;
        et.start();
        const int added = store.addSongs(batch, 2000);
        QVERIFY2(et.elapsed() < 2000, qPrintable(QStringLiteral("batch add took %1ms").arg(et.elapsed())));
        QCOMPARE(added, 1501);
        QCOMPARE(store.visibleSongs().size(), size_t{1501});
        QVERIFY(store.isLiked(removed.trackKey()));

        // Second call is idempotent
        QCOMPARE(store.addSongs(batch, 3000), 0);

        SavedSongsStore reloaded(filePath);
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.visibleSongs().size(), size_t{1501});
        QVERIFY(reloaded.isLiked(removed.trackKey()));
    }

    void playlistImportAndBatchSavePreserveForwardOrder() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const SongItem s1 = makeNcmSong(101, "First", "Artist", 180000);
        const SongItem s2 = makeNcmSong(102, "Second", "Artist", 180000);
        const SongItem s3 = makeNcmSong(103, "Third", "Artist", 180000);
        const SongItem s4 = makeNcmSong(104, "Fourth", "Artist", 180000);
        const SongItem existing = makeNcmSong(999, "Existing", "Artist", 180000);

        // SavedSongsStore: forward order for brand-new batch
        {
            const QString ssPath = tmp.filePath(QStringLiteral("order_saved.json"));
            SavedSongsStore store(ssPath);
            QCOMPARE(store.addSongs({s1, s2, s3, s4}, 1000), 4);
            auto vis = store.visibleSongs();
            QCOMPARE(vis.size(), size_t{4});
            QCOMPARE(vis[0].id, int64_t{101});
            QCOMPARE(vis[1].id, int64_t{102});
            QCOMPARE(vis[2].id, int64_t{103});
            QCOMPARE(vis[3].id, int64_t{104});

            SavedSongsStore reloaded(ssPath);
            QVERIFY(reloaded.load());
            vis = reloaded.visibleSongs();
            QCOMPARE(vis.size(), size_t{4});
            QCOMPARE(vis[0].id, int64_t{101});
            QCOMPARE(vis[1].id, int64_t{102});
            QCOMPARE(vis[2].id, int64_t{103});
            QCOMPARE(vis[3].id, int64_t{104});
        }

        // SavedSongsStore: resurrecting tombstoned tracks added in reverse keeps forward order at head
        {
            const QString ssPath = tmp.filePath(QStringLiteral("order_tombstone.json"));
            SavedSongsStore store(ssPath);
            QVERIFY(store.addSong(existing, 1000));
            QVERIFY(store.addSong(s3, 1001));
            QVERIFY(store.addSong(s2, 1002));
            QVERIFY(store.removeSong(s3.trackKey()));
            QVERIFY(store.removeSong(s2.trackKey()));

            QCOMPARE(store.addSongs({s1, s2, s3, s4}, 2000), 4);
            auto vis = store.visibleSongs();
            QCOMPARE(vis.size(), size_t{5});
            QCOMPARE(vis[0].id, int64_t{101});
            QCOMPARE(vis[1].id, int64_t{102});
            QCOMPARE(vis[2].id, int64_t{103});
            QCOMPARE(vis[3].id, int64_t{104});
            QCOMPARE(vis[4].id, int64_t{999});
        }

        // LocalPlaylistStore: addTracks preserves forward order before and after reload
        {
            const QString lpPath = tmp.filePath(QStringLiteral("order_playlists.json"));
            LocalPlaylistStore store(lpPath);
            const auto pl = store.createPlaylist("Imported", 1000);
            QVERIFY(store.addTracks(pl.key, {s1, s2, s3, s4}, 1001));
            auto vis = store.visibleTracks(pl.key);
            QCOMPARE(vis.size(), size_t{4});
            QCOMPARE(vis[0].trackKey.id, int64_t{101});
            QCOMPARE(vis[1].trackKey.id, int64_t{102});
            QCOMPARE(vis[2].trackKey.id, int64_t{103});
            QCOMPARE(vis[3].trackKey.id, int64_t{104});

            LocalPlaylistStore reloaded(lpPath);
            QVERIFY(reloaded.load());
            vis = reloaded.visibleTracks(pl.key);
            QCOMPARE(vis.size(), size_t{4});
            QCOMPARE(vis[0].trackKey.id, int64_t{101});
            QCOMPARE(vis[1].trackKey.id, int64_t{102});
            QCOMPARE(vis[2].trackKey.id, int64_t{103});
            QCOMPARE(vis[3].trackKey.id, int64_t{104});
        }
    }
};

QTEST_MAIN(TestStorageStats)
#include "test_storage_stats.moc"
