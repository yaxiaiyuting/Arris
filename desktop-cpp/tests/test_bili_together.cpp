#include "providers/BiliClient.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "providers/TogetherClient.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QtTest/QtTest>

using namespace arris;

class TestBiliTogether : public QObject {
    Q_OBJECT

private slots:
    // ------------------------------------------------------------------
    // BiliWbi Tests
    // ------------------------------------------------------------------
    void wbiMixinKeyAndFileStem() {
        const QString imgUrl = QStringLiteral(
            "https://i0.hdslb.com/bfs/wbi/7cd084941338484aae1ad9425b84077c.png");
        const QString subUrl = QStringLiteral(
            "https://i0.hdslb.com/bfs/wbi/4932caff0ff746eab6f01bf08b70ac45.png");
        QCOMPARE(BiliWbi::fileStem(imgUrl), QStringLiteral("7cd084941338484aae1ad9425b84077c"));
        QCOMPARE(BiliWbi::fileStem(QStringLiteral("barekey123")), QStringLiteral("barekey123"));

        const QString mixin = BiliWbi::deriveMixinKey(imgUrl, subUrl);
        QCOMPARE(mixin.size(), 32);
        // Official Bilibili golden vector mixin key for the pair above
        QCOMPARE(mixin, QStringLiteral("ea1db124af3c7062474693fa704f4ff8"));
        // Bare stems produce identical mixin key
        QCOMPARE(BiliWbi::deriveMixinKey(
                     QStringLiteral("7cd084941338484aae1ad9425b84077c"),
                     QStringLiteral("4932caff0ff746eab6f01bf08b70ac45")),
                 mixin);
        // Too-short inputs return empty
        QVERIFY(BiliWbi::deriveMixinKey(QStringLiteral("short"), QStringLiteral("key")).isEmpty());
    }

    void wbiSignParamsStripsAndUsesPlus() {
        const QString mixin = QStringLiteral("ea1db124af3c7062474693fa704f4ff8");
        const std::map<QString, QString> params = {
            {QStringLiteral("keyword"), QStringLiteral("Jay Chou!'()* 晴天")},
            {QStringLiteral("search_type"), QStringLiteral("video")},
            {QStringLiteral("wts"), QStringLiteral("999")}, // must be overwritten
        };
        const int64_t ts = 1700000000;
        const QString signedQuery = BiliWbi::signParams(params, mixin, ts);

        // Verify `!'()*` were stripped and spaces became `+` (not `%20`)
        QVERIFY(signedQuery.contains(QStringLiteral("keyword=Jay+Chou+%E6%99%B4%E5%A4%A9")));
        QVERIFY(!signedQuery.contains(QStringLiteral("%20")));
        QVERIFY(!signedQuery.contains(QLatin1Char('!')));
        QVERIFY(!signedQuery.contains(QLatin1Char('\'')));
        QVERIFY(!signedQuery.contains(QLatin1Char('(')));
        QVERIFY(!signedQuery.contains(QLatin1Char(')')));
        QVERIFY(!signedQuery.contains(QLatin1Char('*')));
        QVERIFY(signedQuery.contains(QStringLiteral("wts=1700000000")));

        // Verify MD5 w_rid matches exact formula md5(queryWithoutRid + mixin)
        const qsizetype ridPos = signedQuery.lastIndexOf(QStringLiteral("&w_rid="));
        QVERIFY(ridPos > 0);
        const QString baseQuery = signedQuery.left(ridPos);
        const QString actualRid = signedQuery.mid(ridPos + 7);
        const QString expectedRid = QString::fromLatin1(
            QCryptographicHash::hash((baseQuery + mixin).toUtf8(), QCryptographicHash::Md5).toHex());
        QCOMPARE(actualRid, expectedRid);
    }

    // ------------------------------------------------------------------
    // BiliClient Pure Helpers, DASH Selection & Subtitle Filter
    // ------------------------------------------------------------------
    void biliMediaHostAndHeaders() {
        BiliClient::clearLearnedHosts();
        QVERIFY(BiliClient::isBiliMediaHost(QStringLiteral("upos-sz-mirrorhw.bilivideo.com")));
        QVERIFY(BiliClient::isBiliMediaHost(QStringLiteral("i0.hdslb.com")));
        QVERIFY(!BiliClient::isBiliMediaHost(QStringLiteral("m704.music.126.net")));
        QVERIFY(!BiliClient::isBiliMediaHost(QStringLiteral("aqqmusic.tc.qq.com")));

        // Learned PCDN host LRU capped at 64 entries
        BiliClient::markStreamUrl(QStringLiteral("https://pcdn0.edge.example.cn/audio.m4a"));
        QVERIFY(BiliClient::isBiliMediaHost(QStringLiteral("pcdn0.edge.example.cn")));
        for (int i = 1; i <= 70; ++i) {
            BiliClient::markStreamUrl(
                QStringLiteral("https://pcdn%1.edge.example.cn/audio.m4a").arg(i));
        }
        QCOMPARE(BiliClient::learnedHostCount(), BiliClient::kLearnedHostLimit);
        QVERIFY(!BiliClient::isBiliMediaHost(QStringLiteral("pcdn0.edge.example.cn")));
        QVERIFY(BiliClient::isBiliMediaHost(QStringLiteral("pcdn70.edge.example.cn")));
        BiliClient::clearLearnedHosts();

        // Media headers must include Referer + desktop Chrome UA, NO Cookie, no blacklisted UA token
        const auto headers = BiliClient::mediaHeaders();
        bool hasRef = false;
        bool hasUa = false;
        bool hasCookie = false;
        for (const auto& [k, v] : headers) {
            const QString key = QString::fromStdString(k).toLower();
            const QString val = QString::fromStdString(v);
            if (key == QStringLiteral("referer")) {
                hasRef = (val == QStringLiteral("https://www.bilibili.com/"));
            } else if (key == QStringLiteral("user-agent")) {
                hasUa = true;
                const QString lv = val.toLower();
                QVERIFY(!lv.contains(QStringLiteral("android")));
                QVERIFY(!lv.contains(QStringLiteral("dalvik")));
                QVERIFY(!lv.contains(QStringLiteral("curl")));
                QVERIFY(!lv.contains(QStringLiteral("python")));
                QVERIFY(!lv.contains(QStringLiteral("vlc")));
            } else if (key == QStringLiteral("cookie")) {
                hasCookie = true;
            }
        }
        QVERIFY(hasRef);
        QVERIFY(hasUa);
        QVERIFY(!hasCookie);
    }

    void biliSearchAndDashSelection() {
        const QByteArray searchJson =
            "{"
            "\"code\":0,"
            "\"data\":{"
            "\"result\":["
            "{"
            "\"type\":\"video\","
            "\"bvid\":\"BV1cN4y167BJ\","
            "\"aid\":877869754,"
            "\"title\":\"赵雷《<em class=\\\"keyword\\\">成都</em>》 &amp; MV\","
            "\"author\":\"赵雷工作室\","
            "\"pic\":\"//i2.hdslb.com/bfs/archive/abc.jpg\","
            "\"duration\":\"5:28\""
            "},"
            "{"
            "\"type\":\"ketang\","
            "\"bvid\":\"\","
            "\"aid\":123"
            "}"
            "]"
            "}"
            "}";
        const auto songs = BiliClient::parseSearchResponse(searchJson, 20);
        QCOMPARE(songs.size(), size_t{1});
        QCOMPARE(QString::fromStdString(songs[0].name), QStringLiteral("赵雷《成都》 & MV"));
        QCOMPARE(songs[0].coverUrl(), QStringLiteral("https://i2.hdslb.com/bfs/archive/abc.jpg"));
        QCOMPARE(songs[0].durationMs.value_or(0), int64_t{328'000});
        QCOMPARE(BiliClient::parseDurationMs(QStringLiteral("1:02:03")), int64_t{3723'000});
        QCOMPARE(BiliClient::parseAuidKeyword(QStringLiteral("https://www.bilibili.com/audio/au39")).value_or(0),
                 int64_t{39});
        QCOMPARE(BiliClient::parseAuidKeyword(QStringLiteral("au12345")).value_or(0), int64_t{12345});
        QVERIFY(!BiliClient::parseAuidKeyword(QStringLiteral("audio test")).has_value());

        const int64_t nowMs = 1'700'000'000'000LL;
        const QByteArray dashJson =
            "{"
            "\"code\":0,"
            "\"data\":{"
            "\"dash\":{"
            "\"flac\":{"
            "\"audio\":{"
            "\"baseUrl\":\"https://upos.bilivideo.com/hi.flac?e=1&deadline=1700007200\","
            "\"bandwidth\":2247494,"
            "\"mimeType\":\"audio/mp4\","
            "\"codecs\":\"fLaC\""
            "}"
            "},"
            "\"dolby\":{"
            "\"audio\":["
            "{"
            "\"baseUrl\":\"https://upos.bilivideo.com/dolby.mp4?deadline=1700007200\","
            "\"bandwidth\":512000,"
            "\"mimeType\":\"audio/mp4\","
            "\"codecs\":\"ec-3\""
            "}"
            "]"
            "},"
            "\"audio\":["
            "{"
            "\"baseUrl\":\"https://upos.bilivideo.com/low.m4a?deadline=1700007200\","
            "\"bandwidth\":66000,"
            "\"mimeType\":\"audio/mp4\","
            "\"codecs\":\"mp4a.40.2\""
            "},"
            "{"
            "\"baseUrl\":\"https://upos.bilivideo.com/high.m4a?deadline=1700007200\","
            "\"bandwidth\":213610,"
            "\"mimeType\":\"audio/mp4\","
            "\"codecs\":\"mp4a.40.2\""
            "}"
            "]"
            "}"
            "}"
            "}";
        const auto streams = BiliClient::parseDashAudios(dashJson, nowMs);
        QCOMPARE(streams.size(), size_t{4});
        QCOMPARE(streams[0].kind, BiliAudioKind::Flac);
        QCOMPARE(streams[0].container, QStringLiteral("flac"));
        // deadline 1700007200s minus 60s safety margin
        QCOMPARE(streams[0].expiresAtMs, 1'700'007'140'000LL);

        // Lossless with preferFlac=true picks FLAC
        auto pick1 = BiliClient::selectDashStream(streams, "lossless", true);
        QVERIFY(pick1.has_value());
        QCOMPARE(pick1->kind, BiliAudioKind::Flac);

        // Lossless with preferFlac=false picks highest-bandwidth AAC
        auto pick2 = BiliClient::selectDashStream(streams, "lossless", false);
        QVERIFY(pick2.has_value());
        QCOMPARE(pick2->kind, BiliAudioKind::Aac);
        QCOMPARE(pick2->brBps, int64_t{213610});

        // Dolby picks Dolby stream
        auto pick3 = BiliClient::selectDashStream(streams, "dolby", true);
        QVERIFY(pick3.has_value());
        QCOMPARE(pick3->kind, BiliAudioKind::Dolby);

        // Escaped %26deadline= still parsed
        QCOMPARE(BiliClient::deadlineOfUrl(
                     QStringLiteral("https://cdn.example.com/a.m4a?e=1%26deadline=1700009999")),
                 std::optional<int64_t>{1700009999});
    }

    void biliSubtitleToLrcFilter() {
        const QByteArray lyricSub =
            "{"
            "\"body\":["
            "{\"from\":7.94,\"to\":8.96,\"content\":\"昨晚他来了吗\",\"music\":0.0},"
            "{\"from\":59.46,\"to\":66.84,\"content\":\"♪ 让我掉下眼泪的不止昨夜的酒 ♪\",\"music\":0.99999},"
            "{\"from\":67.30,\"to\":74.82,\"content\":\"♪ 让我依依不舍的不止你的温柔 ♪\",\"music\":0.99999},"
            "{\"from\":75.10,\"to\":82.00,\"content\":\"余路还要走多久\",\"music\":0.0},"
            "{\"from\":83.00,\"to\":89.00,\"content\":\"♪ 你攥着我的手 ♪\",\"music\":0.0}"
            "]"
            "}";
        const auto cues = BiliClient::parseSubtitleCues(lyricSub);
        QCOMPARE(cues.size(), size_t{5});
        const auto kept = BiliClient::filterLyricCues(cues);
        // 3 of 5 = 60% >= 50%, 3 >= 3
        QCOMPARE(kept.size(), size_t{3});
        const QString lrc = BiliClient::cuesToLrc(kept);
        QVERIFY(lrc.contains(QStringLiteral("[00:59.46]让我掉下眼泪的不止昨夜的酒\n")));
        QVERIFY(lrc.contains(QStringLiteral("[01:23.00]你攥着我的手\n")));
        QVERIFY(!lrc.contains(QChar(0x266A)));

        // Too few cues (<3) rejected
        std::vector<BiliSubtitleCue> twoCues = {kept[0], kept[1]};
        QVERIFY(BiliClient::filterLyricCues(twoCues).empty());

        // Low ratio (<50%) rejected
        std::vector<BiliSubtitleCue> noisyCues = cues;
        for (int i = 0; i < 4; ++i) {
            noisyCues.push_back(BiliSubtitleCue{100000 + i * 1000, 100500 + i * 1000,
                                                QStringLiteral("dialog"), 0.0});
        }
        QVERIFY(BiliClient::filterLyricCues(noisyCues).empty());

        // Raw non-URL-decoded Set-Cookie extraction
        const QList<QByteArray> setCookies = {
            "SESSDATA=abc%2Cdef%2C123; Path=/; HttpOnly; Secure",
            "bili_jct=csrf999; Path=/",
            "ignored_cookie=xyz; Path=/",
        };
        const QString cookie = BiliClient::extractCookiesFromSetCookie(setCookies);
        QVERIFY(cookie.contains(QStringLiteral("SESSDATA=abc%2Cdef%2C123")));
        QVERIFY(cookie.contains(QStringLiteral("bili_jct=csrf999")));
        QVERIFY(!cookie.contains(QStringLiteral("ignored_cookie")));
    }

    // ------------------------------------------------------------------
    // OfflineAudioCache Tests
    // ------------------------------------------------------------------
    void offlineCacheKeysAtomicCommitLruAndRemove() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        OfflineAudioCache cache(tmp.path(), 64);
        QCOMPARE(OfflineAudioCache::songKey(42, "lossless"), QStringLiteral("song:42:lossless"));
        QCOMPARE(OfflineAudioCache::trialSongKey(42, "exhigh", 30000, 60000),
                 QStringLiteral("song:42:exhigh~trial_30000_60000"));
        QCOMPARE(OfflineAudioCache::biliKeyFromUrl(
                     QStringLiteral("https://cdn.bilivideo.com/ugaxcode/hash-320k.m4a?e=1&deadline=2")),
                 QStringLiteral("bili:hash-320k.m4a"));

        // Enforce small byte limit for LRU eviction test
        cache.setLimitBytes(200);

        auto writePending = [&](const QString& name, const QByteArray& data) -> QString {
            const QString p = tmp.path() + QLatin1Char('/') + name + QStringLiteral(".pending");
            QFile f(p);
            if (!f.open(QIODevice::WriteOnly)) return {};
            if (f.write(data) != data.size()) return {};
            f.close();
            return p;
        };

        SongItem s1;
        s1.id = 1;
        s1.name = "Track 1";
        SongItem s2;
        s2.id = 2;
        s2.name = "Track 2";
        SongItem s3;
        s3.id = 3;
        s3.name = "Track 3";

        const QString p1 = writePending(QStringLiteral("t1"), QByteArray(90, 'A'));
        QVERIFY(cache.commitPendingFile(
            OfflineAudioCache::songKey(1, "lossless"), s1, "lossless", false, 0, 0, "flac", p1,
            1000000, 100));
        QVERIFY(!QFileInfo::exists(p1)); // staging file moved atomically

        // Replacing an existing destination must work with Unicode staging paths.
        const auto key = OfflineAudioCache::songKey(1, "lossless");
        const QString replacement = writePending(QStringLiteral("缓存 副本"), QByteArray(90, 'R'));
        QVERIFY(cache.commitPendingFile(key, s1, "lossless", false, 0, 0, "flac", replacement,
                                        1000000, 110));
        QVERIFY(!QFileInfo::exists(replacement));
        QCOMPARE(cache.totalBytes(), 90);
        const auto hit = cache.findCachedPath(s1, "lossless", false);
        QVERIFY(hit.has_value());
        QFile replaced(hit->localPath);
        QVERIFY(replaced.open(QIODevice::ReadOnly));
        QCOMPARE(replaced.readAll(), QByteArray(90, 'R'));
        replaced.close();

        const QString p2 = writePending(QStringLiteral("t2"), QByteArray(90, 'B'));
        QVERIFY(cache.commitPendingFile(
            OfflineAudioCache::songKey(2, "exhigh"), s2, "exhigh", false, 0, 0, "mp3", p2,
            320000, 200));

        // Touch s1 so s2 becomes least recently used
        const auto hit1 = cache.findCachedPath(s1, "lossless", false);
        QVERIFY(hit1.has_value());
        QVERIFY(QFileInfo::exists(hit1->localPath));

        // Adding s3 (90 bytes) exceeds 200-byte limit -> evicts s2 (oldest access after touch)
        const QString p3 = writePending(QStringLiteral("t3"), QByteArray(90, 'C'));
        QVERIFY(cache.commitPendingFile(
            OfflineAudioCache::songKey(3, "standard"), s3, "standard", false, 0, 0, "mp3", p3,
            128000, QDateTime::currentMSecsSinceEpoch() + 1000));

        QVERIFY(cache.totalBytes() <= 200);
        QVERIFY(cache.findCachedPath(s1).has_value());
        QVERIFY(!cache.findCachedPath(s2).has_value());
        QVERIFY(cache.findCachedPath(s3).has_value());

        // Reload persisted index in a fresh instance
        OfflineAudioCache reloaded(tmp.path(), 64);
        QCOMPARE(reloaded.cachedTracks().size(), size_t{2});
        QVERIFY(reloaded.findCachedPath(s1).has_value());

        // Trial exclusion check
        reloaded.setLimitBytes(1024);
        const QString pt = writePending(QStringLiteral("trial"), QByteArray(50, 'T'));
        QVERIFY(reloaded.commitPendingFile(
            OfflineAudioCache::trialSongKey(99, "exhigh", 0, 30000),
            SongItem{99, "Trial", {}, std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                     std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                     false, std::nullopt, std::nullopt, std::nullopt},
            "exhigh", true, 0, 30000, "mp3", pt, 320000));
        SongItem st;
        st.id = 99;
        QVERIFY(!reloaded.findCachedPath(st, "exhigh", false).has_value());
        QVERIFY(reloaded.findCachedPath(st, "exhigh", true).has_value());

        // removeSong
        QCOMPARE(reloaded.removeSong(s1.trackKey()), 1);
        QVERIFY(!reloaded.findCachedPath(s1).has_value());
    }

    // ------------------------------------------------------------------
    // RoomClock, PlayStateFilter & TogetherClient Tests
    // ------------------------------------------------------------------
    void roomClockMinRttAndBounds() {
        RoomClock clock;
        // Out-of-bounds RTT ignored
        QVERIFY(!clock.recordSample(1000, 1500, 900));   // negative
        QVERIFY(!clock.recordSample(1000, 3000, 4500));  // > 3000 ms
        QVERIFY(!clock.hasOffset());

        // High-RTT sample: send=1000, recv=1200 (rtt=200, mid=1100), server=1600 -> offset=+500
        QVERIFY(clock.recordSample(1000, 1600, 1200));
        QCOMPARE(clock.offsetMs(), int64_t{500});
        QCOMPARE(clock.minRttMs(), int64_t{200});

        // Lower-RTT sample wins: send=2000, recv=2040 (rtt=40, mid=2020), server=2120 -> offset=+100
        QVERIFY(clock.recordSample(2000, 2120, 2040));
        QCOMPARE(clock.offsetMs(), int64_t{100});
        QCOMPARE(clock.minRttMs(), int64_t{40});
        QCOMPARE(clock.toServerMs(5000), int64_t{5100});

        // Rolling window capped at 8 samples
        for (int i = 0; i < 10; ++i) {
            QVERIFY(clock.recordSample(10000 + i * 100, 10200 + i * 100, 10100 + i * 100));
        }
        QCOMPARE(clock.sampleCount(), RoomClock::kMaxSamples);
    }

    void playStateFilterTwoConfirmations() {
        PlayStateFilter filter(false);
        QVERIFY(!filter.observe(false).has_value());
        QVERIFY(!filter.observe(true).has_value());       // 1st confirmation
        QCOMPARE(filter.stableState(), false);
        QCOMPARE(filter.observe(true), std::optional<bool>{true}); // 2nd confirmation flips
        QCOMPARE(filter.stableState(), true);
        QVERIFY(!filter.observe(false).has_value());      // 1st pause
        QVERIFY(!filter.observe(true).has_value());       // bounce resets counter
        QVERIFY(!filter.observe(false).has_value());      // 1st pause again
        QCOMPARE(filter.observe(false), std::optional<bool>{false});
    }

    void togetherDeriveRoomIdAndSnapshotRoundtrip() {
        const QString secret = TogetherClient::generateSecret();
        QCOMPARE(secret.size(), 32);
        const QString roomId = TogetherClient::deriveRoomId(secret);
        QCOMPARE(roomId.size(), 24);
        const QString expected = QString::fromLatin1(
            QCryptographicHash::hash(secret.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
        QCOMPARE(roomId, expected);

        const QUrl wsUrl = TogetherClient::toWebSocketUrl(
            QStringLiteral("https://arris.de5.net"), roomId, QStringLiteral("host"),
            QStringLiteral("Alice Bob"));
        QCOMPARE(wsUrl.scheme(), QStringLiteral("wss"));
        QVERIFY(wsUrl.path().endsWith(roomId));

        TogetherSnapshot snap;
        snap.protocolVersion = 1;
        snap.roomId = roomId;
        snap.epoch = 3;
        snap.seq = 42;
        snap.hostUserId = QStringLiteral("u1");
        snap.members.push_back(TogetherMember{QStringLiteral("u1"), QStringLiteral("Host"), 1000, true});
        snap.members.push_back(TogetherMember{QStringLiteral("u2"), QStringLiteral("Guest"), 2000, false});
        snap.queue.push_back(TogetherTrack{
            QStringLiteral("rt1"), QStringLiteral("晴天"), QStringLiteral("周杰伦"),
            QStringLiteral("叶惠美"), 269000, QStringLiteral("186016"),
            QStringLiteral("netease"), {}, {}});
        snap.currentRoomTrackId = QStringLiteral("rt1");
        snap.playing = true;
        snap.positionMs = 12345;
        snap.rate = 1.0;
        snap.stampedAtMs = 1700000000123LL;

        const QJsonObject json = TogetherClient::serializeSnapshot(snap);
        // Assert canonical RoomWire schema required by relay/src/index.mjs & Android RoomWire.kt
        QVERIFY(json.contains(QStringLiteral("transport")));
        const QJsonObject transport = json.value(QStringLiteral("transport")).toObject();
        QCOMPARE(transport.value(QStringLiteral("playing")).toBool(), true);
        QCOMPARE(transport.value(QStringLiteral("positionMs")).toInteger(), qint64{12345});
        QCOMPARE(transport.value(QStringLiteral("rate")).toDouble(), 1.0);
        const QJsonArray queueArr = json.value(QStringLiteral("queue")).toArray();
        QCOMPARE(queueArr.size(), 1);
        const QJsonObject track0 = queueArr[0].toObject();
        const QJsonObject pubIds = track0.value(QStringLiteral("publicIds")).toObject();
        QCOMPARE(pubIds.value(QStringLiteral("songId")).toString(), QStringLiteral("186016"));
        QCOMPARE(pubIds.value(QStringLiteral("source")).toString(), QStringLiteral("netease"));
        QVERIFY(track0.contains(QStringLiteral("editionKinds")));
        QVERIFY(track0.value(QStringLiteral("editionKinds")).isArray());

        const auto parsed = TogetherClient::parseSnapshot(json);
        QVERIFY(parsed.has_value());
        QCOMPARE(parsed->roomId, snap.roomId);
        QCOMPARE(parsed->epoch, snap.epoch);
        QCOMPARE(parsed->seq, snap.seq);
        QCOMPARE(parsed->hostUserId, snap.hostUserId);
        QCOMPARE(parsed->members.size(), size_t{2});
        QCOMPARE(parsed->members[1].nickname, QStringLiteral("Guest"));
        QCOMPARE(parsed->queue.size(), size_t{1});
        QCOMPARE(parsed->queue[0].title, QStringLiteral("晴天"));
        QCOMPARE(parsed->currentRoomTrackId, QStringLiteral("rt1"));
        QCOMPARE(parsed->playing, true);
        QCOMPARE(parsed->positionMs, int64_t{12345});
        QCOMPARE(parsed->stampedAtMs, int64_t{1700000000123LL});

        // Parse exact Android RoomWire.kt JSON (seq = 0, no sourceId)
        const QJsonObject androidJson{
            {QStringLiteral("protocolVersion"), 1},
            {QStringLiteral("roomId"), QStringLiteral("abc123def456abc123def456")},
            {QStringLiteral("epoch"), 1},
            {QStringLiteral("seq"), 0},
            {QStringLiteral("hostUserId"), QStringLiteral("host-u1")},
            {QStringLiteral("currentRoomTrackId"), QStringLiteral("rt-0")},
            {QStringLiteral("stampedAtMs"), qint64{1700000001000LL}},
            {QStringLiteral("editionKinds"), QJsonArray{}},
            {QStringLiteral("transport"), QJsonObject{
                {QStringLiteral("playing"), true},
                {QStringLiteral("positionMs"), qint64{5000}},
                {QStringLiteral("rate"), 1.0},
            }},
            {QStringLiteral("queue"), QJsonArray{
                QJsonObject{
                    {QStringLiteral("roomTrackId"), QStringLiteral("rt-0")},
                    {QStringLiteral("title"), QStringLiteral("Android Track")},
                    {QStringLiteral("artist"), QStringLiteral("Artist")},
                    {QStringLiteral("album"), QStringLiteral("Album")},
                    {QStringLiteral("durationMs"), qint64{200000}},
                    {QStringLiteral("publicIds"), QJsonObject{
                        {QStringLiteral("songId"), QStringLiteral("123456")},
                        {QStringLiteral("source"), QStringLiteral("qqmusic")},
                    }},
                },
            }},
        };
        const auto parsedAndroid = TogetherClient::parseSnapshot(androidJson);
        QVERIFY(parsedAndroid.has_value());
        QCOMPARE(parsedAndroid->seq, int64_t{0});
        QCOMPARE(parsedAndroid->playing, true);
        QCOMPARE(parsedAndroid->positionMs, int64_t{5000});
        QCOMPARE(parsedAndroid->queue.size(), size_t{1});
        QCOMPARE(parsedAndroid->queue[0].songId, QStringLiteral("123456"));
        QCOMPARE(parsedAndroid->queue[0].sourceKey, QStringLiteral("qqmusic"));
        QVERIFY(parsedAndroid->queue[0].sourceId.isEmpty());
    }

    void togetherMockRelayHostMemberHandshakeAndSnapshot() {
        QWebSocketServer server(QStringLiteral("mock-relay"), QWebSocketServer::NonSecureMode);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());

        QWebSocket* hostWs = nullptr;
        QList<QWebSocket*> peerSockets;
        bool hostAuthOk = false;

        QObject::connect(&server, &QWebSocketServer::newConnection, this, [&] {
            QWebSocket* ws = server.nextPendingConnection();
            const QUrl reqUrl = ws->requestUrl();
            const QString role = QUrlQuery(reqUrl).queryItemValue(QStringLiteral("role"));
            if (role == QStringLiteral("host")) {
                const QByteArray auth = ws->request().rawHeader("Authorization");
                const QByteArray prefix = "Bearer ";
                if (auth.startsWith(prefix) && auth.mid(prefix.size()).size() == 32) {
                    hostAuthOk = true;
                }
                hostWs = ws;
            } else {
                peerSockets.append(ws);
                if (hostWs) {
                    const QJsonObject presence{
                        {QStringLiteral("t"), QStringLiteral("presence")},
                        {QStringLiteral("members"), QJsonArray{
                            QJsonObject{{QStringLiteral("role"), QStringLiteral("host")}, {QStringLiteral("name"), QStringLiteral("Host")}},
                            QJsonObject{{QStringLiteral("role"), QStringLiteral("peer")}, {QStringLiteral("name"), QStringLiteral("Guest")}},
                        }},
                    };
                    hostWs->sendTextMessage(QString::fromUtf8(QJsonDocument(presence).toJson(QJsonDocument::Compact)));
                    ws->sendTextMessage(QString::fromUtf8(QJsonDocument(presence).toJson(QJsonDocument::Compact)));
                }
            }
            QObject::connect(ws, &QWebSocket::textMessageReceived, ws, [&, ws, isHostSock = (role == QStringLiteral("host"))](const QString& msg) {
                const auto obj = QJsonDocument::fromJson(msg.toUtf8()).object();
                const QString t = obj.value(QStringLiteral("t")).toString();
                // Mimic relay/src/index.mjs strict discriminator filtering
                if (t.isEmpty()) return;
                if (isHostSock) {
                    if (t == QStringLiteral("snapshot") || t == QStringLiteral("pong")) {
                        for (QWebSocket* peer : peerSockets) {
                            peer->sendTextMessage(msg);
                        }
                    }
                } else {
                    if (t == QStringLiteral("ping") && hostWs) {
                        hostWs->sendTextMessage(msg);
                    }
                }
            });
            QObject::connect(ws, &QWebSocket::disconnected, ws, [&, ws] {
                if (ws == hostWs) {
                    hostWs = nullptr;
                    const QJsonObject closed{
                        {QStringLiteral("t"), QStringLiteral("closed")},
                        {QStringLiteral("reason"), QStringLiteral("host-left")},
                    };
                    const QString payload = QString::fromUtf8(QJsonDocument(closed).toJson(QJsonDocument::Compact));
                    for (QWebSocket* peer : peerSockets) {
                        peer->sendTextMessage(payload);
                    }
                } else {
                    peerSockets.removeAll(ws);
                }
                ws->deleteLater();
            });
        });

        TogetherClient host(baseUrl);
        TogetherClient member(baseUrl);

        QString roomId;
        bool created = false;
        host.createRoom(QStringLiteral("Host"), [&](bool ok, const QString& rid, const QString&) {
            created = ok;
            roomId = rid;
        });
        QTRY_VERIFY_WITH_TIMEOUT(created && host.isInRoom(), 3000);
        QVERIFY(hostAuthOk);

        bool hostSawMember = false;
        QObject::connect(&host, &TogetherClient::memberJoined, this, [&](const QString&) {
            hostSawMember = true;
        });

        std::optional<TogetherSnapshot> receivedSnap;
        QObject::connect(&member, &TogetherClient::snapshotReceived, this, [&](const TogetherSnapshot& s) {
            receivedSnap = s;
        });

        member.joinRoom(roomId, QStringLiteral("Guest"));
        QTRY_VERIFY_WITH_TIMEOUT(member.isInRoom() && hostSawMember, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(member.hasClockOffset(), 4000);

        TogetherSnapshot snap;
        snap.roomId = roomId;
        snap.seq = 0;
        snap.currentRoomTrackId = QStringLiteral("rt-1");
        snap.playing = true;
        snap.positionMs = 4200;
        snap.stampedAtMs = QDateTime::currentMSecsSinceEpoch();
        snap.queue.push_back(TogetherTrack{
            QStringLiteral("rt-1"), QStringLiteral("Song"), QStringLiteral("Artist"),
            QStringLiteral("Album"), 180000, QStringLiteral("12345"),
            QStringLiteral("netease"), {}, {}});
        host.sendSnapshot(snap);

        QTRY_VERIFY_WITH_TIMEOUT(receivedSnap.has_value(), 3000);
        QCOMPARE(receivedSnap->seq, int64_t{0});
        QCOMPARE(receivedSnap->playing, true);
        QCOMPARE(receivedSnap->positionMs, int64_t{4200});

        QString closeReason;
        QObject::connect(&member, &TogetherClient::roomClosed, this, [&](const QString& r) {
            closeReason = r;
        });
        host.leaveRoom();
        QTRY_VERIFY_WITH_TIMEOUT(!closeReason.isEmpty() && !member.isInRoom(), 3000);
        QVERIFY(closeReason.contains(QStringLiteral("房主已离开")));
    }

    void togetherLanDirectHostMemberSync() {
        // preferredLanAddress prefers Tailscale 100.64.0.0/10, then first RFC1918
        QCOMPARE(TogetherClient::preferredLanAddress({
                     QStringLiteral("192.168.1.5"),
                     QStringLiteral("100.80.10.2"),
                     QStringLiteral("10.0.0.8")}),
                 QStringLiteral("100.80.10.2"));
        QCOMPARE(TogetherClient::preferredLanAddress({
                     QStringLiteral("8.8.8.8"),
                     QStringLiteral("169.254.1.2"),
                     QStringLiteral("192.168.31.100"),
                     QStringLiteral("172.16.0.9")}),
                 QStringLiteral("192.168.31.100"));
        QCOMPARE(TogetherClient::preferredLanAddress({
                     QStringLiteral("8.8.8.8"),
                     QStringLiteral("172.16.0.9")}),
                 QStringLiteral("172.16.0.9"));

        TogetherClient host;
        TogetherClient member;
        const QString addr = host.createLanRoom(QStringLiteral("LAN房主"), 0);
        QVERIFY(!addr.isEmpty());
        QVERIFY(host.isInRoom());
        QVERIFY(host.isHost());
        QCOMPARE(host.transportMode(), TogetherTransportMode::Lan);

        const qsizetype colon = addr.lastIndexOf(QLatin1Char(':'));
        QVERIFY(colon > 0);
        const QString loopbackAddr = QStringLiteral("127.0.0.1:") + addr.mid(colon + 1);

        bool hostSawJoin = false;
        QObject::connect(&host, &TogetherClient::memberJoined, this, [&](const QString&) {
            hostSawJoin = true;
        });
        std::optional<TogetherSnapshot> memberSnap;
        QObject::connect(&member, &TogetherClient::snapshotReceived, this, [&](const TogetherSnapshot& s) {
            memberSnap = s;
        });

        QVERIFY(member.joinLanRoom(loopbackAddr, QStringLiteral("LAN成员")));
        QTRY_VERIFY_WITH_TIMEOUT(member.isInRoom() && hostSawJoin, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(member.hasClockOffset(), 4000);

        TogetherSnapshot snap;
        snap.roomId = host.roomId();
        snap.seq = 1;
        snap.currentRoomTrackId = QStringLiteral("rt-lan-1");
        snap.playing = true;
        snap.positionMs = 8888;
        snap.stampedAtMs = QDateTime::currentMSecsSinceEpoch();
        snap.queue.push_back(TogetherTrack{
            QStringLiteral("rt-lan-1"), QStringLiteral("LAN Song"), QStringLiteral("Artist"),
            {}, 200000, QStringLiteral("999"), QStringLiteral("netease"), {}, {}});
        host.sendSnapshot(snap);

        QTRY_VERIFY_WITH_TIMEOUT(memberSnap.has_value(), 3000);
        QCOMPARE(memberSnap->positionMs, int64_t{8888});
        QCOMPARE(memberSnap->playing, true);

        bool closed = false;
        QObject::connect(&member, &TogetherClient::roomClosed, this, [&](const QString&) {
            closed = true;
        });
        host.leaveRoom();
        QTRY_VERIFY_WITH_TIMEOUT(closed && !member.isInRoom(), 3000);
    }
};

QTEST_MAIN(TestBiliTogether)
#include "test_bili_together.moc"
