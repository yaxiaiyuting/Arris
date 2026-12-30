#include <QtTest>

#include "providers/CryptoUtils.hpp"
#include "providers/NeteaseClient.hpp"
#include "providers/QqClient.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <zlib.h>

using namespace arris;

namespace {

QByteArray gzipCompressHelper(const QByteArray& input) {
    z_stream strm{};
    if (deflateInit2(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        return {};
    }
    QByteArray out(static_cast<qsizetype>(deflateBound(&strm, static_cast<uLong>(input.size()))), Qt::Uninitialized);
    strm.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.data()));
    strm.avail_in = static_cast<uInt>(input.size());
    strm.next_out = reinterpret_cast<Bytef*>(out.data());
    strm.avail_out = static_cast<uInt>(out.size());
    const int ret = deflate(&strm, Z_FINISH);
    const uLong produced = strm.total_out;
    deflateEnd(&strm);
    if (ret != Z_STREAM_END) return {};
    out.resize(static_cast<qsizetype>(produced));
    return out;
}

QJsonObject parseObj(const char* json) {
    return QJsonDocument::fromJson(QByteArray(json)).object();
}

} // namespace

class TestProvidersCrypto : public QObject {
    Q_OBJECT

private slots:
    // ------------------- CryptoUtils -------------------
    void testHashesAndHmac() {
        QCOMPARE(CryptoUtils::md5Hex(""), QByteArray("d41d8cd98f00b204e9800998ecf8427e"));
        QCOMPARE(CryptoUtils::md5Hex("abc"), QByteArray("900150983cd24fb0d6963f7d28e17f72"));

        QCOMPARE(CryptoUtils::sha256Hex(""),
                 QByteArray("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
        QCOMPARE(CryptoUtils::sha256Hex("abc"),
                 QByteArray("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        QCOMPARE(CryptoUtils::sha256Bytes("abc").size(), 32);

        // RFC 4231 Test Case 2
        const QByteArray mac = CryptoUtils::hmacSha256("Jefe", "what do ya want for nothing?");
        QCOMPARE(mac.toHex(),
                 QByteArray("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
    }

    void testAesRoundtrips() {
        const QByteArray key("0123456789abcdef");
        const QByteArray iv("fedcba9876543210");
        const QByteArray plain("Arris desktop-cpp AES test payload! 你好世界");

        const QByteArray ecbCt = CryptoUtils::aes128EcbEncrypt(plain, key);
        QVERIFY(!ecbCt.isEmpty());
        QVERIFY(ecbCt != plain);
        QCOMPARE(CryptoUtils::aes128EcbDecrypt(ecbCt, key), plain);
        QVERIFY(CryptoUtils::aes128EcbEncrypt(plain, "short").isEmpty());

        const QByteArray cbcCt = CryptoUtils::aes128CbcEncrypt(plain, key, iv);
        QVERIFY(!cbcCt.isEmpty());
        QVERIFY(cbcCt != plain);
        QCOMPARE(CryptoUtils::aes128CbcDecrypt(cbcCt, key, iv), plain);
        QVERIFY(CryptoUtils::aes128CbcEncrypt(plain, key, "short").isEmpty());
    }

    void testEapiEncryptAndDecrypt() {
        const QByteArray json("{\"ids\":\"[12345]\",\"level\":\"hires\",\"encodeType\":\"flac\"}");
        const QByteArray hex = CryptoUtils::eapiEncrypt("/eapi/song/enhance/player/url/v1", json);
        QVERIFY(!hex.isEmpty());
        QVERIFY(hex.size() % 32 == 0);
        QCOMPARE(hex, hex.toLower());

        const QByteArray cipher = QByteArray::fromHex(hex);
        const QByteArray plain = CryptoUtils::eapiDecrypt(cipher);
        const QByteArray expectedDigest = CryptoUtils::md5Hex(
            "nobody/api/song/enhance/player/url/v1use" + json + "md5forencrypt");
        const QByteArray expectedPlain =
            "/api/song/enhance/player/url/v1-36cd479b6b5-" + json + "-36cd479b6b5-" + expectedDigest;
        QCOMPARE(plain, expectedPlain);

        // Also test gzip-wrapped EAPI response decryption
        const QByteArray respJson("{\"code\":200,\"data\":[]}");
        const QByteArray gz = gzipCompressHelper(respJson);
        QVERIFY(!gz.isEmpty());
        QCOMPARE(CryptoUtils::gunzip(gz), respJson);
        QCOMPARE(CryptoUtils::eapiDecrypt(gz), respJson);

        const QByteArray encGz = CryptoUtils::aes128EcbEncrypt(gz, "e82ckenh8dichen8");
        QCOMPARE(CryptoUtils::eapiDecrypt(encGz), respJson);
    }

    void testWeapiEncrypt() {
        const QByteArray json("{\"type\":3}");
        const auto [params, encSecKey] = CryptoUtils::weapiEncrypt(json);
        QVERIFY(!params.isEmpty());
        QVERIFY(!QByteArray::fromBase64(params).isEmpty());
        QCOMPARE(encSecKey.size(), 256);
        QCOMPARE(encSecKey, encSecKey.toLower());

        // Deterministic roundtrip with explicit secKey
        const QByteArray secKey("AbCdEfGh12345678");
        const auto [detParams, detKey] = CryptoUtils::weapiEncryptWithKey(json, secKey);
        QCOMPARE(detKey.size(), 256);
        const QByteArray iv("0102030405060708");
        const QByteArray preset("0CoJUm6Qyw8W8jud");
        const QByteArray layer1B64 = CryptoUtils::aes128CbcDecrypt(QByteArray::fromBase64(detParams), secKey, iv);
        const QByteArray recovered = CryptoUtils::aes128CbcDecrypt(QByteArray::fromBase64(layer1B64), preset, iv);
        QCOMPARE(recovered, json);

        // csrfToken injection
        const auto [csrfParams, csrfKey] = CryptoUtils::weapiEncrypt(json, "tok123");
        QVERIFY(!csrfParams.isEmpty());
        QCOMPARE(csrfKey.size(), 256);
    }

    void testRandomAndUrlEncode() {
        const QByteArray h1 = CryptoUtils::randomHex(16);
        const QByteArray h2 = CryptoUtils::randomHex(16);
        QCOMPARE(h1.size(), 32);
        QCOMPARE(h2.size(), 32);
        QVERIFY(h1 != h2);

        QCOMPARE(CryptoUtils::urlEncodeComponent("hello world*!"), QByteArray("hello%20world*!"));
        const QByteArray form = CryptoUtils::urlEncodeForm({{"s", "周杰伦 晴天"}, {"type", "1"}});
        QVERIFY(form.contains("type=1"));
        QVERIFY(form.contains("s=%E5%91%A8"));
    }

    // ------------------- NeteaseClient -------------------
    void testNeteaseHostAndCookieRules() {
        QVERIFY(NeteaseClient::isMusic163Host(QUrl(QStringLiteral("https://music.163.com/api/song/lyric"))));
        QVERIFY(NeteaseClient::isMusic163Host(QUrl(QStringLiteral("https://interface3.music.163.com/eapi/x"))));
        QVERIFY(!NeteaseClient::isMusic163Host(QUrl(QStringLiteral("https://amlldb.bikonoo.com/ncm-lyrics/1.ttml"))));
        QVERIFY(!NeteaseClient::isMusic163Host(QUrl(QStringLiteral("https://evilmusic.163.com/"))));
        QVERIFY(!NeteaseClient::isMusic163Host(QUrl(QStringLiteral("https://music.163.com.evil.com/"))));

        const QString builtNoNmtid = NeteaseClient::buildCookieHeader(
            QStringLiteral("MUSIC_U=abc; __csrf=xyz; NMTID=dropme; appver=; deviceId=keepme"),
            QStringLiteral("00112233445566778899aabbccddeeff"),
            false);
        QVERIFY(builtNoNmtid.contains(QStringLiteral("MUSIC_U=abc")));
        QVERIFY(builtNoNmtid.contains(QStringLiteral("__csrf=xyz")));
        QVERIFY(!builtNoNmtid.contains(QStringLiteral("NMTID=")));
        QVERIFY(builtNoNmtid.contains(QStringLiteral("appver=9.1.70")));
        QVERIFY(builtNoNmtid.contains(QStringLiteral("os=android")));
        QVERIFY(builtNoNmtid.contains(QStringLiteral("osver=14")));
        QVERIFY(builtNoNmtid.contains(QStringLiteral("deviceId=keepme")));

        const QString builtWithNmtid = NeteaseClient::buildCookieHeader(
            QStringLiteral("MUSIC_U=abc; NMTID=keepnmtid"),
            QStringLiteral("00112233445566778899aabbccddeeff"),
            true);
        QVERIFY(builtWithNmtid.contains(QStringLiteral("NMTID=keepnmtid")));

        const QList<QByteArray> setCookies = {
            "MUSIC_U=; Path=/; Max-Age=0",
            "MUSIC_U=real_token==; Path=/; HttpOnly",
            "__csrf=csrf_val; Path=/",
            "NMTID=nmt_val; Path=/",
        };
        const QString sess = NeteaseClient::extractSessionCookieFromSetCookies(setCookies);
        QVERIFY(sess.contains("MUSIC_U=real_token=="));
        QVERIFY(sess.contains("__csrf=csrf_val"));
        QCOMPARE(NeteaseClient::extractNmtid(setCookies), QStringLiteral("nmt_val"));

        // Empty MUSIC_U only must fail
        QVERIFY(NeteaseClient::extractSessionCookieFromSetCookies({"MUSIC_U=; Path=/", "__csrf=x"}).isEmpty());
    }

    void testNeteaseMappersAndUrlClassification() {
        const QJsonObject songJson = parseObj(
            "{"
            "\"id\":186016,"
            "\"name\":\"晴天\","
            "\"ar\":[{\"id\":6452,\"name\":\"周杰伦\"}],"
            "\"al\":{\"id\":18905,\"name\":\"叶惠美\",\"picUrl\":\"http://p1.music.126.net/abc.jpg\"},"
            "\"dt\":269000,"
            "\"fee\":8,"
            "\"privilege\":{\"st\":0,\"pl\":320000,\"fee\":8,\"maxBrLevel\":\"hires\"}"
            "}");

        const auto song = NeteaseClient::parseSongJson(songJson);
        QVERIFY(song.has_value());
        QCOMPARE(song->id, int64_t(186016));
        QCOMPARE(song->nameQ(), QStringLiteral("晴天"));
        QCOMPARE(song->artists.size(), size_t(1));
        QCOMPARE(song->artists[0].nameQ(), QStringLiteral("周杰伦"));
        QCOMPARE(song->coverUrl(), QStringLiteral("https://p1.music.126.net/abc.jpg"));
        QCOMPARE(song->durationMs.value_or(0), int64_t(269000));
        QCOMPARE(song->privilege->maxBrLevel.value_or(""), std::string("hires"));

        // Trial detection + measured hires level
        const QJsonObject trialEntry = parseObj(
            "{"
            "\"id\":186016,"
            "\"code\":200,"
            "\"url\":\"http://m8.music.126.net/test.flac\","
            "\"br\":1520000,"
            "\"type\":\"flac\","
            "\"level\":\"hires\","
            "\"expi\":1200,"
            "\"fee\":1,"
            "\"freeTrialInfo\":{\"start\":15,\"end\":45}"
            "}");
        const SongUrlResult trialRes = NeteaseClient::parseSongUrlEntry(trialEntry, *song, QStringLiteral("hires"), true);
        QVERIFY(trialRes.ok);
        QVERIFY(trialRes.isTrial);
        QCOMPARE(trialRes.trialStartMs, int64_t(15000));
        QCOMPARE(trialRes.trialEndMs, int64_t(45000));
        QCOMPARE(trialRes.trialReason, std::string("vip"));
        QCOMPARE(trialRes.actualLevel, std::string("hires"));
        QVERIFY(trialRes.levelFromFile);
        QVERIFY(QString::fromStdString(trialRes.url).startsWith(QStringLiteral("https://")));

        // Failure classification
        SongItem vipSong = *song;
        vipSong.fee = 1;
        QCOMPARE(NeteaseClient::classifyUrlFailure(404, 200, false, vipSong), ResolveFailureKind::NeedLogin);
        QCOMPARE(NeteaseClient::classifyUrlFailure(404, 200, true, vipSong), ResolveFailureKind::NeedVip);
        vipSong.fee = 4;
        QCOMPARE(NeteaseClient::classifyUrlFailure(404, 200, true, vipSong), ResolveFailureKind::NeedPurchase);
        vipSong.hasNoCopyrightRcmd = true;
        QCOMPARE(NeteaseClient::classifyUrlFailure(404, 200, true, vipSong), ResolveFailureKind::CopyrightGone);
        QCOMPARE(NeteaseClient::classifyUrlFailure(-110, 200, true, *song), ResolveFailureKind::RegionLocked);
        QCOMPARE(NeteaseClient::classifyUrlFailure(0, 401, true, *song), ResolveFailureKind::AuthExpired);

        // Playlist / Album / Artist
        const auto pl = NeteaseClient::parsePlaylistJson(
            parseObj("{\"id\":999,\"name\":\"我喜欢的音乐\",\"trackCount\":42,\"specialType\":5,"
                     "\"coverImgUrl\":\"http://p1.music.126.net/p.jpg\",\"creator\":{\"userId\":123}}"),
            QStringLiteral("123"));
        QVERIFY(pl.has_value());
        QVERIFY(pl->isOwned);
        QVERIFY(pl->isFavorite);
        QCOMPARE(pl->trackCount, 42);

        const auto al = NeteaseClient::parseAlbumJson(
            parseObj("{\"id\":18905,\"name\":\"叶惠美\",\"size\":11,\"picUrl\":\"http://p1.music.126.net/a.jpg\","
                     "\"artist\":{\"id\":6452,\"name\":\"周杰伦\"}}"));
        QVERIFY(al.has_value());
        QCOMPARE(al->size.value_or(0), 11);

        const auto ar = NeteaseClient::parseArtistJson(
            parseObj("{\"id\":6452,\"name\":\"周杰伦\",\"albumSize\":40,\"musicSize\":300}"));
        QVERIFY(ar.has_value());
        QCOMPARE(ar->albumSize.value_or(0), 40);
    }

    // ------------------- QqClient -------------------
    void testQqCookieParsingAndMerge() {
        const auto c1 = QqClient::parseCookieHeader(QStringLiteral("uin=o1234567890; qqmusic_key=Q_H_L_abc==; extra=1"));
        QVERIFY(c1.isLoggedIn());
        QCOMPARE(c1.uin, int64_t(1234567890));
        QCOMPARE(c1.musicKey, QStringLiteral("Q_H_L_abc=="));

        const auto c2 = QqClient::parseCookieHeader(QStringLiteral("wxuin=987654; qm_keyst=altkey"));
        QVERIFY(c2.isLoggedIn());
        QCOMPARE(c2.uin, int64_t(987654));
        QCOMPARE(c2.musicKey, QStringLiteral("altkey"));

        // Non-digit after leading 'o' must NOT parse
        const auto bad = QqClient::parseCookieHeader(QStringLiteral("uin=oabc123; qqmusic_key=k"));
        QCOMPARE(bad.uin, int64_t(0));
        QVERIFY(!bad.isLoggedIn());

        // Missing key -> not logged in
        const auto half = QqClient::parseCookieHeader(QStringLiteral("uin=12345"));
        QVERIFY(!half.isLoggedIn());

        const QString merged = QqClient::mergeCookies(QStringLiteral("uin=1; RK=x; qqmusic_key=old"),
                                                      QStringLiteral("qqmusic_key=new; euin=ENC"));
        QVERIFY(merged.contains(QStringLiteral("uin=1")));
        QVERIFY(merged.contains(QStringLiteral("qqmusic_key=new")));
        QVERIFY(merged.contains(QStringLiteral("euin=ENC")));

        const QString filtered = QqClient::filterRequestCookie(merged);
        QVERIFY(filtered.contains(QStringLiteral("uin=1")));
        QVERIFY(!filtered.contains(QStringLiteral("RK=x")));
    }

    void testQqHash33AndPtuiCb() {
        // Compute reference hash33 with seed 0
        const QString qrsig = QStringLiteral("abcDEF123_-");
        int64_t ref = 0;
        for (QChar ch : qrsig) {
            ref = ((ref << 5) + ref + ch.unicode()) & 0xFFFFFFFFLL;
        }
        ref &= 0x7FFFFFFFLL;
        QCOMPARE(QqClient::ptqrHash33(qrsig), ref);
        QVERIFY(QqClient::ptqrHash33(qrsig) >= 0);

        const auto waiting = QqClient::parsePtuiCb(QStringLiteral("ptuiCB('66','0','','0','二维码未失效。', '')"));
        QVERIFY(waiting.has_value());
        QCOMPARE(waiting->code, 66);
        QCOMPARE(waiting->state, QrLoginState::Waiting);

        const auto scanned = QqClient::parsePtuiCb(QStringLiteral("ptuiCB('67','0','','0','二维码认证中。', '')"));
        QVERIFY(scanned.has_value());
        QCOMPARE(scanned->state, QrLoginState::Scanned);

        const auto expired = QqClient::parsePtuiCb(QStringLiteral("ptuiCB('65','0','','0','二维码已失效。', '')"));
        QVERIFY(expired.has_value());
        QCOMPARE(expired->state, QrLoginState::Expired);

        const auto ok = QqClient::parsePtuiCb(QStringLiteral("ptuiCB('0','0','https://graph.qq.com/jump?x=1','0','登录成功！', 'nick')"));
        QVERIFY(ok.has_value());
        QCOMPARE(ok->state, QrLoginState::Success);
        QCOMPARE(ok->url, QStringLiteral("https://graph.qq.com/jump?x=1"));
    }

    void testQqVkeyFilenamesAndParsing() {
        const QStringList dolby = QqClient::buildVkeyFilenames(QStringLiteral("003Qui1q2u1Zho"), "dolby");
        QCOMPARE(dolby, QStringList({
            QStringLiteral("Q001003Qui1q2u1Zho.flac"),
            QStringLiteral("Q000003Qui1q2u1Zho.flac"),
            QStringLiteral("AI00003Qui1q2u1Zho.flac"),
            QStringLiteral("RS01003Qui1q2u1Zho.flac"),
            QStringLiteral("F000003Qui1q2u1Zho.flac"),
            QStringLiteral("M800003Qui1q2u1Zho.mp3"),
            QStringLiteral("M500003Qui1q2u1Zho.mp3"),
        }));

        const QStringList exhigh = QqClient::buildVkeyFilenames(QStringLiteral("003Qui1q2u1Zho"), "exhigh");
        QVERIFY(!exhigh.isEmpty() && exhigh.first().startsWith(QStringLiteral("M800")));

        const QStringList stdOnly = QqClient::buildVkeyFilenames(QStringLiteral("003Qui1q2u1Zho"), "standard");
        QCOMPARE(stdOnly, QStringList({QStringLiteral("M500003Qui1q2u1Zho.mp3")}));

        SongItem song;
        song.id = makeQqId(97773, "0039MnYb0qxYhV");
        song.source = "qqmusic";
        song.sourceId = "0039MnYb0qxYhV";
        song.mediaId = "003Qui1q2u1Zho";

        // Response order reversed vs request priority; picks F000 over M500! Empty sip uses fallback CDN.
        const QJsonObject okResp = parseObj(
            "{"
            "\"code\":0,"
            "\"data\":{"
            "\"sip\":[],"
            "\"midurlinfo\":["
            "{\"filename\":\"M500003Qui1q2u1Zho.mp3\",\"purl\":\"M500003Qui1q2u1Zho.mp3?vkey=low\",\"result\":0},"
            "{\"filename\":\"F000003Qui1q2u1Zho.flac\",\"purl\":\"F000003Qui1q2u1Zho.flac?vkey=hi\",\"result\":0},"
            "{\"filename\":\"RS01003Qui1q2u1Zho.flac\",\"purl\":\"\",\"result\":104003}"
            "]}}");
        const SongUrlResult okRes = QqClient::parseVkeyResponse(okResp, song, QStringLiteral("hires"), true);
        QVERIFY(okRes.ok);
        QCOMPARE(okRes.actualLevel, std::string("lossless"));
        QVERIFY(okRes.levelFromFile);
        QCOMPARE(okRes.type, std::string("flac"));
        QVERIFY(QString::fromStdString(okRes.url).startsWith(QStringLiteral("https://ws.stream.qqmusic.qq.com/F000")));

        // 104003 logged out -> NeedLogin; logged in -> NeedVip (never CopyrightGone!)
        const QJsonObject vipResp = parseObj(
            "{\"code\":0,\"data\":{\"sip\":[\"https://ws.stream.qqmusic.qq.com/\"],"
            "\"midurlinfo\":[{\"filename\":\"M500003Qui1q2u1Zho.mp3\",\"purl\":\"\",\"result\":104003,\"tips\":\"vip only\"}]}}");
        QCOMPARE(QqClient::parseVkeyResponse(vipResp, song, QStringLiteral("standard"), false).failure,
                 ResolveFailureKind::NeedLogin);
        QCOMPARE(QqClient::parseVkeyResponse(vipResp, song, QStringLiteral("standard"), true).failure,
                 ResolveFailureKind::NeedVip);

        // Purchase required
        const QJsonObject buyResp = parseObj(
            "{\"code\":0,\"data\":{\"midurlinfo\":[{\"filename\":\"M500003Qui1q2u1Zho.mp3\","
            "\"purl\":\"\",\"result\":104003,\"pneedbuy\":1,\"isbuy\":0}]}}");
        QCOMPARE(QqClient::parseVkeyResponse(buyResp, song, QStringLiteral("standard"), true).failure,
                 ResolveFailureKind::NeedPurchase);
    }

    void testQqSongAndPlaylistMappers() {
        const QJsonObject songJson = parseObj(
            "{"
            "\"id\":97773,"
            "\"mid\":\"0039MnYb0qxYhV\","
            "\"name\":\"晴天\","
            "\"interval\":269,"
            "\"file\":{\"media_mid\":\"003Qui1q2u1Zho\"},"
            "\"singer\":[{\"id\":4558,\"mid\":\"0025NhlN2yWrP4\",\"name\":\"周杰伦\"}],"
            "\"album\":{\"id\":8220,\"mid\":\"000MkMni19ClKG\",\"pmid\":\"000MkMni19ClKG_5\",\"name\":\"叶惠美\"},"
            "\"pay\":{\"pay_play\":1}"
            "}");
        const auto song = QqClient::parseSongJson(songJson);
        QVERIFY(song.has_value());
        QVERIFY(isQqId(song->id));
        QCOMPARE(song->sourceId.value_or(""), std::string("0039MnYb0qxYhV"));
        QCOMPARE(song->mediaId.value_or(""), std::string("003Qui1q2u1Zho"));
        QCOMPARE(song->durationMs.value_or(0), int64_t(269000));
        QCOMPARE(song->memberOnly.value_or(false), true);
        QCOMPARE(song->artists[0].mid.value_or(""), std::string("0025NhlN2yWrP4"));
        // Identity MUST be album.mid (not pmid), cover prefers pmid!
        QCOMPARE(song->album->mid.value_or(""), std::string("000MkMni19ClKG"));
        QVERIFY(song->coverUrl().contains(QStringLiteral("000MkMni19ClKG_5")));

        const auto pl = QqClient::parsePlaylistJson(
            parseObj("{\"tid\":777888,\"dirId\":201,\"dirName\":\"我喜欢\",\"songNum\":55,"
                     "\"picUrl\":\"http://y.gtimg.cn/music/photo_new/cover.jpg\"}"),
            QStringLiteral("12345"), true);
        QVERIFY(pl.has_value());
        QCOMPARE(pl->key.id, std::string("777888"));
        QVERIFY(pl->isOwned);
        QVERIFY(pl->isFavorite);
        QCOMPARE(pl->trackCount, 55);
        QCOMPARE(pl->coverUrlQ(), QStringLiteral("https://y.gtimg.cn/music/photo_new/cover.jpg"));
    }
};

QTEST_GUILESS_MAIN(TestProvidersCrypto)
#include "test_providers_crypto.moc"
