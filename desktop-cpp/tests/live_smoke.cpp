#include "core/AudioFingerprint.hpp"
#include "core/SettingsStore.hpp"
#include "core/CredentialStore.hpp"
#include "providers/BiliClient.hpp"
#include "providers/NeteaseClient.hpp"
#include "providers/ProviderManager.hpp"
#include "providers/QqClient.hpp"
#include "providers/TogetherClient.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QProcess>
#include <QTimer>

#include <cmath>
#include <iostream>
#include <memory>

using namespace arris;

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Arris"));
    app.setApplicationName(QStringLiteral("arris-desktop"));
    const auto args = app.arguments();
    bool useCreds = false;
    bool diagIp = false;
    QString recognizeFile;
    for (qsizetype i = 1; i < args.size(); ++i) {
        const QString arg = args.at(i);
        if (arg == QLatin1String("--with-creds")) useCreds = true;
        else if (arg == QLatin1String("--diag-ip")) diagIp = true;
        else if (arg == QLatin1String("--recognize") && i + 1 < args.size()) {
            recognizeFile = args.at(++i);
        }
    }

    const QString query = QStringLiteral("晴天");
    int passed = 0;
    int total = 0;

    auto waitFor = [](std::function<void(std::function<void()>)> fn, int timeoutMs = 10000) {
        struct WaitState {
            bool done = false;
            QPointer<QEventLoop> loop;
        };
        auto st = std::make_shared<WaitState>();
        QEventLoop loop;
        st->loop = &loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        timer.start(timeoutMs);
        fn([st]() {
            if (!st->done) {
                st->done = true;
                if (st->loop) st->loop->quit();
            }
        });
        if (!st->done) loop.exec();
        return st->done;
    };

    NeteaseClient ncm;
    QqClient qq;
    BiliClient bili;
    LocalLibraryStore localLib;
    ProviderManager pm(&ncm, &qq, &bili, &localLib);
    pm.setDirectCnConnection(true);
    pm.setCrossSourceUnblock(true);

    if (useCreds) {
        const auto obj = CredentialStore::load(CredentialStore::filePath(SettingsStore::configDir()));
        if (!obj.isEmpty()) {
            const QString nc = obj.value(QStringLiteral("neteaseCookie")).toString();
            const QString qc = obj.value(QStringLiteral("qqCookie")).toString();
            const QString bc = obj.value(QStringLiteral("biliCookie")).toString();
            if (!nc.isEmpty()) ncm.setCookie(nc);
            if (!qc.isEmpty()) qq.setCookie(qc);
            if (!bc.isEmpty()) bili.setCookie(bc);
            std::cout << "[Creds] loaded ncmLoggedIn=" << ncm.isLoggedIn()
                      << " qqLoggedIn=" << qq.isLoggedIn() << "\n";
        }
    }

    if (diagIp) {
        const QStringList ips = {
            QStringLiteral(""),
            QStringLiteral("116.25.146.177"),
            QStringLiteral("211.161.244.70"),
            QStringLiteral("118.88.88.88"),
            QStringLiteral("119.29.29.29"),
            QStringLiteral("223.5.5.5"),
        };
        SongItem testSong;
        testSong.id = 3469218224;
        testSong.name = "醉红尘";
        testSong.source = "netease";
        for (const QString& ip : ips) {
            ncm.setRealIp(ip);
            waitFor([&](auto finish) {
                ncm.fetchHomeFeed(ncm.isLoggedIn(), [&, finish](const HomeFeed& feed) {
                    std::cout << "[DiagIP=" << (ip.isEmpty() ? "(none)" : ip.toStdString()) << "] "
                              << "daily=" << feed.dailySongs.size()
                              << " recPl=" << feed.recommendedPlaylists.size()
                              << " fm=" << feed.fmSongs.size()
                              << " degraded=" << feed.degraded
                              << " err=\"" << feed.errorMessage.toStdString() << "\"\n";
                    finish();
                });
            }, 8000);
            waitFor([&](auto finish) {
                ncm.resolvePlayUrl(testSong, QStringLiteral("jymaster"), ncm.isLoggedIn(), [&, finish](const SongUrlResult& res) {
                    std::cout << "  [DiagURL] ok=" << res.ok << " actual=" << res.actualLevel
                              << " br=" << res.br << " type=" << res.type
                              << " isTrial=" << res.isTrial << " err=\"" << res.errorMessage << "\"\n";
                    finish();
                });
            }, 8000);
        }
        return 0;
    }

    // 1. Account profiles & NetEase HomeFeed (verify recommendedPlaylists non-empty & !degraded)
    if (ncm.isLoggedIn()) {
        waitFor([&](auto finish) {
            ncm.fetchAccountProfile([&, finish](const AccountProfile& prof) {
                std::cout << "[NCM Account] loggedIn=" << prof.loggedIn
                          << " isVip=" << prof.isVip
                          << " vipLabel=\"" << prof.vipLabel.toStdString() << "\"\n";
                finish();
            });
        }, 10000);
    }
    if (qq.isLoggedIn()) {
        waitFor([&](auto finish) {
            qq.fetchAccountProfile([&, finish](const AccountProfile& prof) {
                std::cout << "[QQ Account] loggedIn=" << prof.loggedIn
                          << " isVip=" << prof.isVip
                          << " vipLabel=\"" << prof.vipLabel.toStdString() << "\"\n";
                finish();
            });
        }, 10000);
    }

    std::vector<SongItem> sampleSongs;
    ++total;
    {
        QElapsedTimer et;
        et.start();
        bool ok = waitFor([&](auto finish) {
            ncm.fetchHomeFeed(ncm.isLoggedIn(), [&, finish](const HomeFeed& feed) {
                std::cout << "[NCM HomeFeed] " << et.elapsed() << "ms"
                          << " recommendedPlaylists=" << feed.recommendedPlaylists.size()
                          << " toplists=" << feed.toplists.size()
                          << " newSongs=" << feed.newSongs.size()
                          << " dailySongs=" << feed.dailySongs.size()
                          << " fmSongs=" << feed.fmSongs.size()
                          << " degraded=" << feed.degraded
                          << " err=\"" << feed.errorMessage.toStdString() << "\"\n";
                for (size_t i = 0; i < feed.dailySongs.size() && sampleSongs.size() < 3; ++i) {
                    sampleSongs.push_back(feed.dailySongs[i]);
                }
                for (size_t i = 0; i < feed.newSongs.size() && sampleSongs.size() < 5; ++i) {
                    sampleSongs.push_back(feed.newSongs[i]);
                }
                if (!feed.recommendedPlaylists.empty() && !feed.toplists.empty() && !feed.degraded) {
                    ++passed;
                }
                finish();
            });
        }, 12000);
        if (!ok) std::cout << "[NCM HomeFeed] TIMEOUT\n";
    }

    // 2. Real-time Search Suggest
    ++total;
    {
        QElapsedTimer et;
        et.start();
        bool ok = waitFor([&](auto finish) {
            pm.fetchSearchSuggest(QStringLiteral("周杰伦"), [&, finish](const SearchSuggestResult& sug, const QString& err) {
                std::cout << "[SearchSuggest] " << et.elapsed() << "ms"
                          << " keywords=" << sug.keywords.size()
                          << " songs=" << sug.songs.size()
                          << " artists=" << sug.artists.size()
                          << " albums=" << sug.albums.size()
                          << " err=\"" << err.toStdString() << "\"\n";
                if (!sug.keywords.isEmpty() || !sug.songs.empty() || !sug.artists.empty()) {
                    ++passed;
                }
                finish();
            });
        }, 6000);
        if (!ok) std::cout << "[SearchSuggest] TIMEOUT\n";
    }

    // 3. Progressive multi-source search latency
    SongItem firstNcmSong;
    SongItem firstQqSong;
    ++total;
    {
        QElapsedTimer et;
        et.start();
        int updateCount = 0;
        bool ok = waitFor([&](auto finish) {
            pm.searchAllProgressive(query, SearchType::Songs, 1, 10, [&, finish](const SearchResult& res) {
                ++updateCount;
                bool anyPending = false;
                for (const auto& st : res.statuses) {
                    if (st.pending) anyPending = true;
                }
                if (updateCount == 1) {
                    std::cout << "[ProgressiveSearch] first update at " << et.elapsed()
                              << "ms songs=" << res.songs.size() << "\n";
                }
                if (!anyPending) {
                    std::cout << "[ProgressiveSearch] final at " << et.elapsed()
                              << "ms songs=" << res.songs.size() << " updates=" << updateCount;
                    for (const auto& st : res.statuses) {
                        const char* srcName = st.source == MusicSource::Netease ? "ncm"
                                            : st.source == MusicSource::QqMusic ? "qq"
                                            : st.source == MusicSource::Bilibili ? "bili" : "local";
                        std::cout << " [" << srcName
                                  << ":ok=" << st.ok << ",total=" << st.totalCount
                                  << ",err=\"" << st.errorMessage.toStdString() << "\"]";
                    }
                    std::cout << "\n";
                    for (const auto& s : res.songs) {
                        if (s.resolvedSource() == MusicSource::Netease && firstNcmSong.id == 0) {
                            firstNcmSong = s;
                        } else if (s.resolvedSource() == MusicSource::QqMusic && firstQqSong.id == 0) {
                            firstQqSong = s;
                        }
                    }
                    if (!res.songs.empty()) ++passed;
                    finish();
                }
            });
        }, 12000);
        if (!ok) std::cout << "[ProgressiveSearch] TIMEOUT\n";
    }

    // 4. NetEase & QQ URL resolution (>320K lossless/hires/jymaster, RegionLocked & cross-source unblock)
    std::string playableUrlForRecognize;
    std::string playableNameForRecognize;
    std::string hiresFlacUrl;
    std::string hiresFlacName;
    {
        // Add well-known NetEase VIP/Hi-Res catalog tracks WITH artist+duration for cross-source matching
        SongItem gyg;
        gyg.id = 1901371647;
        gyg.name = "孤勇者";
        gyg.source = "netease";
        gyg.artists.push_back(ArtistItem{std::nullopt, "陈奕迅", std::nullopt});
        gyg.durationMs = 256000;
        sampleSongs.push_back(gyg);

        SongItem yanyuan;
        yanyuan.id = 32507038;
        yanyuan.name = "演员";
        yanyuan.source = "netease";
        yanyuan.artists.push_back(ArtistItem{std::nullopt, "薛之谦", std::nullopt});
        yanyuan.durationMs = 261000;
        sampleSongs.push_back(yanyuan);

        if (firstNcmSong.id > 0) sampleSongs.push_back(firstNcmSong);
        if (firstQqSong.id > 0) sampleSongs.push_back(firstQqSong);

        ++total;
        pm.setNeteaseSessionValid(ncm.isLoggedIn());
        int okCount = 0;
        int regionLockedCount = 0;
        int highResCount = 0;
        for (const auto& s : sampleSongs) {
            waitFor([&](auto finish) {
                pm.resolvePlayUrl(s, QStringLiteral("jymaster"), [&, finish](const SongUrlResult& res) {
                    std::cout << "[URL Resolve] id=" << s.id << " song=\"" << s.name
                              << "\" ok=" << res.ok
                              << " actual=" << res.actualLevel << " br=" << res.br
                              << " type=" << res.type << " isTrial=" << res.isTrial
                              << " unblocked=" << res.unblockedFrom.has_value()
                              << " err=\"" << res.errorMessage << "\"\n";
                    if (res.ok) {
                        ++okCount;
                        if (res.br >= 500000 || res.type == "flac") {
                            ++highResCount;
                            if (hiresFlacUrl.empty() && !res.isTrial && !res.url.empty()) {
                                hiresFlacUrl = res.url;
                                hiresFlacName = s.name;
                            }
                        }
                        if (playableUrlForRecognize.empty() && !res.isTrial && !res.url.empty()) {
                            playableUrlForRecognize = res.url;
                            playableNameForRecognize = s.name;
                        }
                    } else if (res.failure == ResolveFailureKind::RegionLocked) {
                        ++regionLockedCount;
                    }
                    finish();
                });
            }, 12000);
        }
        std::cout << "[URL Summary] resolved=" << okCount << "/" << sampleSongs.size()
                  << " >320K/FLAC=" << highResCount
                  << " regionLocked=" << regionLockedCount << "\n";
        if (!hiresFlacUrl.empty()) {
            QProcess probe;
            probe.start(QStringLiteral("ffprobe"), {
                QStringLiteral("-v"), QStringLiteral("error"),
                QStringLiteral("-select_streams"), QStringLiteral("a:0"),
                QStringLiteral("-show_entries"), QStringLiteral("stream=codec_name,sample_rate,bits_per_raw_sample,bit_rate:format=bit_rate,duration"),
                QStringLiteral("-of"), QStringLiteral("compact=p=0"),
                QString::fromStdString(hiresFlacUrl)
            });
            if (probe.waitForFinished(12000) && probe.exitCode() == 0) {
                std::cout << "[HiRes Probe] song=\"" << hiresFlacName << "\" "
                          << probe.readAllStandardOutput().trimmed().toStdString() << "\n";
            } else {
                std::cout << "[HiRes Probe] failed exit=" << probe.exitCode() << "\n";
            }
        }
        if (okCount > 0 && regionLockedCount == 0 && highResCount > 0) ++passed;
    }

    // 5. NetEase lyrics
    if (firstNcmSong.id > 0) {
        ++total;
        bool ok = waitFor([&](auto finish) {
            ncm.fetchLyrics(firstNcmSong.id, false, false, [&, finish](const LyricBundle& b, const QString&, bool, const QString& err) {
                std::cout << "[NCM lyrics] lines=" << b.lines.size() << " trans=" << b.translations.size()
                          << " words=" << b.hasWordTiming() << " err=\"" << err.toStdString() << "\"\n";
                if (!b.lines.empty()) ++passed;
                finish();
            });
        }, 10000);
        if (!ok) std::cout << "[NCM lyrics] TIMEOUT\n";
    }

    // 6. AudioFingerprint + NetEase audio/match endpoint connectivity + real-clip match test
    ++total;
    {
        QByteArray pcmBytes;
        double durSec = 3.0;
        bool usedRealClip = false;
        const QString sourceInput = !recognizeFile.isEmpty()
                                        ? recognizeFile
                                        : QString::fromStdString(playableUrlForRecognize);
        if (!sourceInput.isEmpty()) {
            QProcess ff;
            ff.start(QStringLiteral("ffmpeg"), {
                QStringLiteral("-nostdin"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                QStringLiteral("-ss"), QStringLiteral("35"), QStringLiteral("-t"), QStringLiteral("6"),
                QStringLiteral("-i"), sourceInput,
                QStringLiteral("-ac"), QStringLiteral("1"), QStringLiteral("-ar"), QStringLiteral("8000"),
                QStringLiteral("-f"), QStringLiteral("f32le"), QStringLiteral("pipe:1")
            });
            if (ff.waitForFinished(15000) && ff.exitCode() == 0) {
                pcmBytes = ff.readAllStandardOutput();
                if (pcmBytes.size() >= 8000 * 3 * 4) {
                    durSec = static_cast<double>(pcmBytes.size() / 4) / 8000.0;
                    usedRealClip = true;
                }
            }
        }

        auto makeFallbackPcm = []() {
            std::vector<float> pcm(8000 * 3, 0.0f);
            for (size_t i = 0; i < pcm.size(); ++i) {
                const double t = static_cast<double>(i) / 8000.0;
                pcm[i] = static_cast<float>(0.4 * std::sin(2.0 * 3.1415926535 * 440.0 * t)
                                            + 0.25 * std::sin(2.0 * 3.1415926535 * 880.0 * t));
            }
            return pcm;
        };
        const auto fp = usedRealClip
                            ? AudioFingerprint::generateFrom8kF32Bytes(pcmBytes, durSec)
                            : AudioFingerprint::generateFrom8kMono(makeFallbackPcm(), 3.0);
        std::cout << "[Recognize] realClip=" << usedRealClip
                  << " sourceSong=\"" << playableNameForRecognize << "\""
                  << " fp.ok=" << fp.ok << " len=" << fp.audioFP.size()
                  << " dur=" << fp.durationSec << "\n";
        if (fp.ok) {
            bool ok = waitFor([&](auto finish) {
                ncm.recognizeAudio(fp.audioFP, fp.durationSec, [&, finish](const std::vector<RecognizeMatch>& matches, const QString& err) {
                    std::cout << "[Recognize API] matches=" << matches.size()
                              << " err=\"" << err.toStdString() << "\"\n";
                    for (size_t i = 0; i < std::min<size_t>(matches.size(), 3); ++i) {
                        const std::string artist = matches[i].song.artists.empty()
                                                       ? std::string{}
                                                       : matches[i].song.artists.front().name;
                        std::cout << "  match[" << i << "] id=" << matches[i].song.id
                                  << " name=\"" << matches[i].song.name
                                  << "\" artist=\"" << artist
                                  << "\" score=" << matches[i].score << "\n";
                    }
                    if (err.isEmpty() && (!usedRealClip || !matches.empty())) ++passed;
                    finish();
                });
            }, 10000);
            if (!ok) std::cout << "[Recognize API] TIMEOUT\n";
        }
    }

    std::cout << "LIVE SMOKE SUMMARY: " << passed << "/" << total << " passed\n";
    return passed == total ? 0 : 1;
}
