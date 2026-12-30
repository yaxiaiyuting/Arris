#include <QtTest/QtTest>

#include "core/LyricsEngine.hpp"
#include "core/QqDes.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <zlib.h>

#include <array>
#include <cstring>

using namespace arris;

namespace {

std::array<uint8_t, 8> bytes8FromHex(const char* hex) {
    const QByteArray raw = QByteArray::fromHex(hex);
    Q_ASSERT(raw.size() == 8);
    std::array<uint8_t, 8> out{};
    std::memcpy(out.data(), raw.constData(), 8);
    return out;
}

QByteArray zlibCompress(const QByteArray& input) {
    uLongf destLen = compressBound(static_cast<uLong>(input.size()));
    QByteArray out(static_cast<qsizetype>(destLen), '\0');
    const int ret = compress2(reinterpret_cast<Bytef*>(out.data()),
                              &destLen,
                              reinterpret_cast<const Bytef*>(input.constData()),
                              static_cast<uLong>(input.size()),
                              Z_DEFAULT_COMPRESSION);
    Q_ASSERT(ret == Z_OK);
    out.resize(static_cast<qsizetype>(destLen));
    return out;
}

void verifyWordSliceInvariant(const LrcLine& line) {
    const QString text = QString::fromStdString(line.text);
    int32_t prevEnd = 0;
    for (const auto& w : line.words) {
        QVERIFY2(w.charStart >= 0 && w.charEndExclusive <= text.size(),
                 "word UTF-16 range out of bounds");
        QVERIFY2(w.charStart < w.charEndExclusive, "word UTF-16 range empty or inverted");
        QVERIFY2(w.charStart >= prevEnd, "word UTF-16 ranges overlap or out of order");
        QCOMPARE(text.mid(w.charStart, w.charEndExclusive - w.charStart),
                 QString::fromStdString(w.text));
        prevEnd = w.charEndExclusive;
    }
}

} // namespace

class TestLyrics : public QObject {
    Q_OBJECT

private slots:
    void qqDesSingleDesVector() {
        const auto key = bytes8FromHex("0123456789ABCDEF");
        const auto pt = bytes8FromHex("4E6F772069732074");
        const auto expected = bytes8FromHex("FE6782F11080C6E6");

        const auto ct = qqdes::desEncryptBlock(key, pt);
        QCOMPARE(ct, expected);

        const auto dec = qqdes::desDecryptBlock(key, ct);
        QCOMPARE(dec, pt);
    }

    void qqDesQrcHexRoundtripWithPadding() {
        const QString xml = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<QrcInfos><LyricInfo LyricCount=\"1\">"
            "<Lyric_1 LyricType=\"1\" LyricContent=\"[0,2000]晴(0,500)天(500,500) "
            "(1000,200)周(1200,400)杰(1600,400)\"/>"
            "</LyricInfo></QrcInfos>\n");

        QByteArray compressed = zlibCompress(xml.toUtf8());
        // Pad to 8-byte block boundary with non-zero trailing garbage after the zlib stream end.
        const qsizetype pad = (8 - (compressed.size() % 8)) % 8;
        compressed.append(QByteArray(pad, static_cast<char>(0xAB)));
        // Add an extra full block of trailing junk to prove inflate stops cleanly at Z_STREAM_END.
        compressed.append(QByteArray(8, static_cast<char>(0xCD)));

        // Encrypt block-by-block with manual E(K1) -> D(K2) -> E(K3) to verify decryptQrcBytes order.
        std::array<uint8_t, 8> k1{}, k2{}, k3{};
        std::memcpy(k1.data(), qqdes::kQrcKey, 8);
        std::memcpy(k2.data(), qqdes::kQrcKey + 8, 8);
        std::memcpy(k3.data(), qqdes::kQrcKey + 16, 8);

        QByteArray cipher(compressed.size(), '\0');
        for (qsizetype off = 0; off < compressed.size(); off += 8) {
            std::array<uint8_t, 8> blk{};
            std::memcpy(blk.data(), compressed.constData() + off, 8);
            blk = qqdes::desEncryptBlock(k1, blk);
            blk = qqdes::desDecryptBlock(k2, blk);
            blk = qqdes::desEncryptBlock(k3, blk);
            std::memcpy(cipher.data() + off, blk.data(), 8);
        }

        const QString hex = QString::fromLatin1(cipher.toHex().toUpper());
        const auto decrypted = qqdes::decryptQrcHex(hex);
        QVERIFY(decrypted.has_value());
        QCOMPARE(*decrypted, xml);

        // Also check tripleDesEncryptEcb matches manual composition.
        const auto ecbEnc = qqdes::tripleDesEncryptEcb(compressed);
        QVERIFY(ecbEnc.has_value());
        QCOMPARE(*ecbEnc, cipher);

        // Error cases.
        QVERIFY(!qqdes::decryptQrcHex(QString()));
        QVERIFY(!qqdes::decryptQrcHex(QStringLiteral("ABC")));      // odd length
        QVERIFY(!qqdes::decryptQrcHex(QStringLiteral("ZZZZZZZZ"))); // non-hex
        QVERIFY(!qqdes::decryptQrcBytes(QByteArray(7, 0)));         // unaligned
        QVERIFY(!qqdes::decryptQrcBytes(QByteArray()));             // empty
    }

    void lrcParserBasicsAndSorting() {
        const QString lrc = QStringLiteral(
            "[ti:Test Song]\n"
            "[ar:Artist]\n"
            "[offset:0]\n"
            "[00:20.05]   second line [chorus]  \n"
            "[00:10.50][00:30.123]repeated line\n"
            "[00:10.50]tie order B\n"
            "[00:05.00]   \n"
            "[102:01.25]long track line\n"
            "not a lyric line\n");

        const auto lines = LrcParser::parse(lrc);
        QCOMPARE(lines.size(), size_t{5});

        QCOMPARE(lines[0].timeMs, 10500);
        QCOMPARE(QString::fromStdString(lines[0].text), QStringLiteral("repeated line"));
        // Stable sort keeps original order on timestamp tie.
        QCOMPARE(lines[1].timeMs, 10500);
        QCOMPARE(QString::fromStdString(lines[1].text), QStringLiteral("tie order B"));

        QCOMPARE(lines[2].timeMs, 20050);
        QCOMPARE(QString::fromStdString(lines[2].text), QStringLiteral("second line [chorus]"));

        QCOMPARE(lines[3].timeMs, 30123);
        QCOMPARE(QString::fromStdString(lines[3].text), QStringLiteral("repeated line"));

        QCOMPARE(lines[4].timeMs, int64_t{102} * 60000 + 1250);
        QCOMPARE(QString::fromStdString(lines[4].text), QStringLiteral("long track line"));
    }

    void yrcParserAndAligner() {
        const QString yrc = QStringLiteral(
            "[1000,1500](1000,300,0)听(1300,300,0)见(1600,400,0)冬(2000,500,0)天\n"
            "[3000,1000](3000,500,0)🎵 (3500,500,0)(oh)\n");
        const auto parsed = YrcParser::parse(yrc);
        QCOMPARE(parsed.size(), size_t{2});
        QCOMPARE(parsed[0].timeMs, 1000);
        QCOMPARE(parsed[0].endMs.value_or(-1), 2500);
        QCOMPARE(parsed[0].words.size(), size_t{4});
        verifyWordSliceInvariant(parsed[0]);

        // Surrogate pair (🎵 = 2 UTF-16 code units) + literal '(' truncation inside word text.
        QCOMPARE(QString::fromStdString(parsed[1].text), QStringLiteral("🎵"));
        verifyWordSliceInvariant(parsed[1]);
        QCOMPARE(parsed[1].words[0].charStart, 0);
        QCOMPARE(parsed[1].words[0].charEndExclusive, 2);

        // Index alignment: same line count, spaced LRC text, slight drift within 2000ms.
        const std::vector<LrcLine> lrcSameCount = {
            LrcLine{1100, "听见 冬天", {}, std::nullopt},
            LrcLine{3200, "🎵", {}, std::nullopt},
        };
        const auto attachedIdx = YrcAligner::attachWords(lrcSameCount, parsed);
        QCOMPARE(attachedIdx.size(), lrcSameCount.size());
        QCOMPARE(attachedIdx[0].timeMs, 1100);
        QCOMPARE(QString::fromStdString(attachedIdx[0].text), QStringLiteral("听见 冬天"));
        QCOMPARE(attachedIdx[0].words.size(), size_t{4});
        verifyWordSliceInvariant(attachedIdx[0]);
        QCOMPARE(attachedIdx[1].words.size(), size_t{1});

        // LCS alignment: extra LRC line (interlude) + different line counts.
        const std::vector<LrcLine> lrcWithExtra = {
            LrcLine{0, "作曲 : 某人", {}, std::nullopt},
            LrcLine{1200, "听见 冬天", {}, std::nullopt},
            LrcLine{3100, "🎵", {}, std::nullopt},
        };
        const auto attachedLcs = YrcAligner::attachWords(lrcWithExtra, parsed);
        QCOMPARE(attachedLcs.size(), size_t{3});
        QVERIFY(attachedLcs[0].words.empty());
        QCOMPARE(attachedLcs[1].words.size(), size_t{4});
        QCOMPARE(attachedLcs[2].words.size(), size_t{1});

        // Drift > 2000ms prevents attachment.
        const std::vector<LrcLine> lrcDrifted = {
            LrcLine{5000, "听见 冬天", {}, std::nullopt},
        };
        const auto attachedDrift = YrcAligner::attachWords(lrcDrifted, parsed);
        QVERIFY(attachedDrift[0].words.empty());
        QCOMPARE(attachedDrift[0].timeMs, 5000);

        // Word mismatch inside matched line aborts word timing for that line only.
        const std::vector<LrcLine> badWordsLrc = {
            LrcLine{1000, "听见 冬天", {}, std::nullopt},
        };
        const std::vector<LrcLine> badWordsYrc = {
            LrcLine{1000, "听见 冬天", {
                LrcWord{1000, 300, "听见", 0, 2},
                LrcWord{1300, 300, "夏天", 2, 4},
            }, 2000},
        };
        const auto attachedBad = YrcAligner::attachWords(badWordsLrc, badWordsYrc);
        QVERIFY(attachedBad[0].words.empty());
        QCOMPARE(QString::fromStdString(attachedBad[0].text), QStringLiteral("听见 冬天"));
    }

    void qrcParserAndAlignment() {
        const QString xml = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<QrcInfos><LyricInfo LyricCount=\"1\">"
            "<Lyric_1 LyricType=\"1\" LyricContent=\"[ti:晴天]\n"
            "[0,2000]  (0,50)晴(50,300)天(350,300) &amp;lt;ok&amp;gt; &#x4F60;&#22909;(650,500)  (1150,50)\n"
            "[2500,1000]La (2500,200)la(2700,300)\"/>"
            "</LyricInfo></QrcInfos>");

        const auto lines = QrcParser::parse(xml);
        QCOMPARE(lines.size(), size_t{2});
        // Check XML unescape without double-decoding (&amp;lt; -> &lt;).
        QCOMPARE(QString::fromStdString(lines[0].text), QStringLiteral("晴天 &lt;ok&gt; 你好"));
        QCOMPARE(lines[0].endMs.value_or(-1), 2000);
        // Word text precedes tuple, and trimmed outer spaces shift UTF-16 offsets cleanly.
        QCOMPARE(lines[0].words.size(), size_t{3});
        QCOMPARE(lines[0].words[0].startMs, 50);
        QCOMPARE(lines[0].words[1].startMs, 350);
        QCOMPARE(lines[0].words[2].startMs, 650);
        verifyWordSliceInvariant(lines[0]);
        verifyWordSliceInvariant(lines[1]);

        // Unescape direct check.
        QCOMPARE(QrcParser::unescapeXml(QStringLiteral("&lt;&gt;&quot;&apos;&amp;&amp;lt;")),
                 QStringLiteral("<>\"'&&lt;"));

        // QQ translation slash filtering.
        const std::vector<LrcLine> rawTrans = {
            LrcLine{1000, "  //  ", {}, std::nullopt},
            LrcLine{1200, "你好", {}, std::nullopt},
            LrcLine{2000, "/", {}, std::nullopt},
            LrcLine{2600, "拉拉", {}, std::nullopt},
            LrcLine{9000, "太远", {}, std::nullopt},
        };
        const auto filtered = QqLyricAlignment::filterQqTransLines(rawTrans);
        QCOMPARE(filtered.size(), size_t{3});

        // Align with 1500ms tolerance; ties favor earlier main line; keep smallest |delta|.
        const std::vector<LrcLine> mainLines = {
            LrcLine{1000, "A", {}, std::nullopt},
            LrcLine{2000, "B", {}, std::nullopt},
            LrcLine{5000, "C", {}, std::nullopt},
        };
        const std::vector<LrcLine> subs = {
            LrcLine{1500, "tie-earlier", {}, std::nullopt},  // equidistant 1000 vs 2000 -> 1000
            LrcLine{1050, "closer", {}, std::nullopt},       // closer to 1000 -> replaces tie-earlier
            LrcLine{6501, "out-of-tol", {}, std::nullopt},   // 1501ms > 1500ms -> dropped
            LrcLine{3500, "exactly-1500", {}, std::nullopt}, // 1500ms == tol -> 2000
        };
        const auto aligned = QqLyricAlignment::alignToMain(mainLines, subs, 1500);
        QCOMPARE(aligned.size(), size_t{2});
        QCOMPARE(aligned[0].timeMs, 1000);
        QCOMPARE(QString::fromStdString(aligned[0].text), QStringLiteral("closer"));
        QCOMPARE(aligned[1].timeMs, 2000);
        QCOMPARE(QString::fromStdString(aligned[1].text), QStringLiteral("exactly-1500"));
    }

    void ttmlParserAndMerge() {
        // Intentionally omit xmlns:amll / xmlns:ttm to verify prefix-tolerant parsing.
        const QString ttml = QStringLiteral(
            "<tt frameRate=\"30\">"
            "<head><metadata>"
            "<amll:meta key=\"ncmMusicId\" value=\"12345\"/>"
            "<amll:meta key=\"musicName\" value=\"Demo Track\"/>"
            "<amll:meta key=\"artists\" value=\"Tester\"/>"
            "<amll:meta key=\"album\" value=\"Suite\"/>"
            "<amll:meta key=\"ttmlAuthorGithubLogin\" value=\"dev\"/>"
            "</metadata></head>"
            "<body><div>"
            "<p begin=\"00:01.000\" end=\"00:03.500\">"
            "<span begin=\"00:01.000\" end=\"00:01.500\">Hel</span>"
            "<span begin=\"00:01.500\" end=\"00:02.000\">lo</span>"
            " <span begin=\"2s\" end=\"3000ms\">world</span>"
            "<span ttm:role=\"x-bg\"><span ttm:role=\"x-roman\">ha lo</span></span>"
            "<span ttm:role=\"x-translation\">你好世界</span>"
            "</p>"
            "<p begin=\"00:01:02.250\" end=\"65s\">"
            "<span begin=\"1867.5f\">late</span>"
            "</p>"
            "</div></body></tt>");

        const auto doc = TtmlParser::parse(ttml);
        QVERIFY(doc.has_value());
        QVERIFY(TtmlParser::hasWordLevel(*doc));
        QCOMPARE(doc->meta.ncmMusicId.value_or(""), std::string("12345"));
        QCOMPARE(doc->meta.musicName.value_or(""), std::string("Demo Track"));
        QCOMPARE(doc->meta.artists.value_or(""), std::string("Tester"));
        QCOMPARE(doc->meta.album.value_or(""), std::string("Suite"));
        QCOMPARE(doc->meta.author.value_or(""), std::string("dev"));

        QCOMPARE(doc->lines.size(), size_t{2});
        QCOMPARE(doc->lines[0].timeMs, 1000);
        QCOMPARE(QString::fromStdString(doc->lines[0].text), QStringLiteral("Hello world"));
        QCOMPARE(doc->lines[0].words.size(), size_t{3});
        verifyWordSliceInvariant(doc->lines[0]);
        QCOMPARE(doc->lines[0].words[2].startMs, 2000);
        QCOMPARE(doc->lines[0].words[2].durationMs, 1000);

        // 00:01:02.250 = 62250ms, 1867.5f at 30fps = 62250ms
        QCOMPARE(doc->lines[1].timeMs, 62250);
        QCOMPARE(doc->lines[1].words[0].startMs, 62250);
        QCOMPARE(doc->lines[1].words[0].durationMs, 2750);

        QCOMPARE(doc->translations.size(), size_t{1});
        QCOMPARE(QString::fromStdString(doc->translations[0].text), QStringLiteral("你好世界"));
        QCOMPARE(doc->romans.size(), size_t{1});
        QCOMPARE(QString::fromStdString(doc->romans[0].text), QStringLiteral("ha lo"));

        // Truncated / unclosed XML must be rejected.
        QVERIFY(!TtmlParser::parse(QStringLiteral("<tt><body><p begin=\"0s\">unclosed")));
        QVERIFY(!TtmlParser::parse(QString()));
        QVERIFY(!TtmlParser::parse(QStringLiteral("<tt><body></body></tt>")));

        // Track merge: primary covers line 0, fallback fills line 1 via LCS.
        const std::vector<LrcLine> main = {
            LrcLine{1000, "Hello world", {}, std::nullopt},
            LrcLine{5000, "Second line", {}, std::nullopt},
        };
        const std::vector<LrcLine> primarySubs = {
            LrcLine{1000, "第一句", {}, std::nullopt},
        };
        const std::vector<LrcLine> fbMain = {
            LrcLine{1100, "Hello  world", {}, std::nullopt},
            LrcLine{5200, "Secondline", {}, std::nullopt},
        };
        const std::vector<LrcLine> fbSubs = {
            LrcLine{1100, "旧第一句", {}, std::nullopt},
            LrcLine{5200, "第二句", {}, std::nullopt},
        };
        const auto merged = LyricTrackMerge::mergeSubtitles(main, primarySubs, fbMain, fbSubs);
        QCOMPARE(merged.source, LyricTrackMerge::TrackSource::Mixed);
        QCOMPARE(merged.lines.size(), size_t{2});
        QCOMPARE(QString::fromStdString(merged.lines[0].text), QStringLiteral("第一句"));
        QCOMPARE(merged.lines[1].timeMs, 5000);
        QCOMPARE(QString::fromStdString(merged.lines[1].text), QStringLiteral("第二句"));
    }

    void clockAndKaraokeTimeline() {
        const std::vector<LrcLine> lines = {
            LrcLine{5000, "First", {LrcWord{4200, 800, "First", 0, 5}}, 7000},
            LrcLine{13000, "Second", {}, 15000},
            LrcLine{18000, "Third", {}, 20000},
        };

        const auto starts = LyricClock::lineStarts(lines, /*useWordTiming=*/true);
        QCOMPARE(starts.size(), size_t{3});
        QCOMPARE(starts[0], 4200); // word lead 800ms <= 2000ms
        QCOMPARE(starts[1], 13000);
        QCOMPARE(starts[2], 18000);

        QCOMPARE(LyricClock::currentLineIndex(4199, starts), -1);
        QCOMPARE(LyricClock::currentLineIndex(4200, starts), 0);
        QCOMPARE(LyricClock::currentLineIndex(12999, starts), 0);
        QCOMPARE(LyricClock::currentLineIndex(13000, starts), 1);
        QCOMPARE(LyricClock::currentLineIndex(99999, starts), 2);

        // Extrapolate clamps elapsedMs to [0, 750].
        QCOMPARE(LyricClock::extrapolate(1000, -50, 1.0), 1000);
        QCOMPARE(LyricClock::extrapolate(1000, 200, 1.5), 1300);
        QCOMPARE(LyricClock::extrapolate(1000, 5000, 1.0), 1750);

        // Karaoke breaks: intro (0..4200 >= 3000) and inter-line gap (7000..13000 = 6000 >= 5000).
        const auto breaks = KaraokeTimeline::findBreaks(lines);
        QCOMPARE(breaks.size(), size_t{2});
        QVERIFY(breaks[0].isIntro);
        QCOMPARE(breaks[0].nextLineIndex, 0);
        QCOMPARE(breaks[0].endMs, 4200);
        QVERIFY(!breaks[1].isIntro);
        QCOMPARE(breaks[1].nextLineIndex, 1);
        QCOMPARE(breaks[1].startMs, 7000);
        QCOMPARE(breaks[1].endMs, 13000);

        // 3-2-1 countdown in final 3000ms.
        QCOMPARE(KaraokeTimeline::countdownAt(9999, 13000), 0);
        QCOMPARE(KaraokeTimeline::countdownAt(10000, 13000), 3);
        QCOMPARE(KaraokeTimeline::countdownAt(10999, 13000), 3);
        QCOMPARE(KaraokeTimeline::countdownAt(11000, 13000), 2);
        QCOMPARE(KaraokeTimeline::countdownAt(12000, 13000), 1);
        QCOMPARE(KaraokeTimeline::countdownAt(12999, 13000), 1);
        QCOMPARE(KaraokeTimeline::countdownAt(13000, 13000), 0);
    }

    void cacheLruPersistenceAndTtmlTtl() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/lyrics_cache.json");

        LyricsCache cache(path);
        const int64_t baseMs = 1'700'000'000'000LL;

        // Fill 200 entries (0..199).
        for (int i = 0; i < 200; ++i) {
            LyricsCache::Entry e;
            e.lrc = QStringLiteral("[00:01.00]line %1").arg(i);
            e.tlyric = QStringLiteral("[00:01.00]trans %1").arg(i);
            e.romalrc = QStringLiteral("[00:01.00]roma %1").arg(i);
            e.yrc = QStringLiteral("[1000,500](1000,500,0)line %1").arg(i);
            e.timestampMs = baseMs + i;
            cache.put(QString::number(i), e);
        }
        QCOMPARE(cache.size(), size_t{200});

        // Touch entry "0" so entry "1" becomes least-recently-used.
        const auto touched = cache.get(QStringLiteral("0"));
        QVERIFY(touched.has_value());

        LyricsCache::Entry newest;
        newest.lrc = QStringLiteral("[00:02.00]newest");
        newest.timestampMs = baseMs + 500;
        cache.put(QStringLiteral("200"), newest);

        QCOMPARE(cache.size(), size_t{200});
        QVERIFY(cache.get(QStringLiteral("0")).has_value());
        QVERIFY(!cache.get(QStringLiteral("1")).has_value());
        QVERIFY(cache.get(QStringLiteral("200")).has_value());

        // TTML 7-day TTL.
        const QString ttmlSample = QStringLiteral("<tt><body><p begin=\"0s\">ok</p></body></tt>");
        cache.putTtml(QStringLiteral("200"), ttmlSample, baseMs);
        QVERIFY(cache.getTtml(QStringLiteral("200"), baseMs + LyricsCache::TTML_TTL_MS - 1).has_value());
        QVERIFY(!cache.getTtml(QStringLiteral("200"), baseMs + LyricsCache::TTML_TTL_MS).has_value());
        QVERIFY(cache.getTtmlStale(QStringLiteral("200")).has_value());

        // Atomic save and reload roundtrip.
        QVERIFY(cache.save());
        QVERIFY(QFile::exists(path));

        LyricsCache reloaded(path);
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.size(), size_t{200});
        const auto loaded0 = reloaded.get(QStringLiteral("0"));
        QVERIFY(loaded0.has_value());
        QCOMPARE(loaded0->lrc, QStringLiteral("[00:01.00]line 0"));
        QCOMPARE(loaded0->romalrc, QStringLiteral("[00:01.00]roma 0"));
        QCOMPARE(loaded0->yrc, QStringLiteral("[1000,500](1000,500,0)line 0"));
        QCOMPARE(reloaded.getTtml(QStringLiteral("200"), baseMs + 1000).value_or(QString()), ttmlSample);
    }

    void buildBundleSelection() {
        const QString lrc = QStringLiteral("[00:01.00]Hello world");
        const QString tlyric = QStringLiteral("[00:01.00]你好");
        const QString ttml = QStringLiteral(
            "<tt><body><p begin=\"00:01.000\" end=\"00:02.000\">"
            "<span begin=\"00:01.000\" end=\"00:01.500\">Hello</span> "
            "<span begin=\"00:01.500\" end=\"00:02.000\">world</span>"
            "</p></body></tt>");

        const auto bTtml = buildBundle(lrc, tlyric, {}, {}, ttml, true);
        QCOMPARE(bTtml.kind, LyricSourceKind::Ttml);
        QVERIFY(bTtml.hasWordTiming());
        QCOMPARE(bTtml.translations.size(), size_t{1});

        const auto bLrc = buildBundle(lrc, tlyric, {}, {}, ttml, false);
        QCOMPARE(bLrc.kind, LyricSourceKind::Lrc);
        QVERIFY(!bLrc.hasWordTiming());
        QCOMPARE(bLrc.translations.size(), size_t{1});
    }
};

QTEST_MAIN(TestLyrics)
#include "test_lyrics.moc"
