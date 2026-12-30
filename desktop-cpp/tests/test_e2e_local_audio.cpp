#include <QtTest/QtTest>

#include "audio/MpvAudioEngine.hpp"
#include "audio/PlaybackController.hpp"
#include "core/EqualizerModel.hpp"
#include "core/LocalScanner.hpp"
#include "core/LocalStore.hpp"
#include "core/SettingsStore.hpp"
#include "core/StatsTracker.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "providers/ProviderManager.hpp"

#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>
#include <clocale>

using namespace arris;

class E2eLocalAudioTest final : public QObject {
    Q_OBJECT
private slots:
    void scanEmbeddedTagsCoverAndPlayWithMpv() {
        const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
        if (ffmpeg.isEmpty()) {
#ifdef Q_OS_WIN
            QFAIL("The Windows runtime requires FFmpeg");
#else
            QSKIP("ffmpeg not available");
#endif
        }

        std::setlocale(LC_NUMERIC, "C");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString musicDir = tmp.path() + QStringLiteral("/我的 音乐");
        const QString coverCache = tmp.path() + QStringLiteral("/封面 缓存");
        QDir().mkpath(musicDir);
        QDir().mkpath(coverCache);

        // Create a valid PNG cover art
        const QString coverPng = tmp.path() + QStringLiteral("/cover.png");
        QImage coverImg(128, 128, QImage::Format_RGB32);
        coverImg.fill(QColor(0x27, 0x4B, 0x36));
        QVERIFY(coverImg.save(coverPng, "PNG"));

        const QString flacPath = musicDir + QStringLiteral("/松风 #1.flac");
        const QString mp3Path = musicDir + QStringLiteral("/晚风 02.mp3");

        // Generate 0.6s FLAC with Vorbis comments + attached picture
        QProcess p1;
        p1.start(ffmpeg, {
            QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
            QStringLiteral("-f"), QStringLiteral("lavfi"),
            QStringLiteral("-i"), QStringLiteral("sine=frequency=440:duration=0.6"),
            QStringLiteral("-i"), coverPng,
            QStringLiteral("-map"), QStringLiteral("0:a"),
            QStringLiteral("-map"), QStringLiteral("1:v"),
            QStringLiteral("-c:a"), QStringLiteral("flac"),
            QStringLiteral("-c:v"), QStringLiteral("png"),
            QStringLiteral("-disposition:v"), QStringLiteral("attached_pic"),
            QStringLiteral("-metadata"), QStringLiteral("title=松风测试"),
            QStringLiteral("-metadata"), QStringLiteral("artist=林屿"),
            QStringLiteral("-metadata"), QStringLiteral("album=桌面验证"),
            flacPath
        });
        QVERIFY2(p1.waitForFinished(15000) && p1.exitCode() == 0, p1.readAllStandardError().constData());

        // Generate 0.6s MP3 with ID3v2 tags + APIC cover
        QProcess p2;
        p2.start(ffmpeg, {
            QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
            QStringLiteral("-f"), QStringLiteral("lavfi"),
            QStringLiteral("-i"), QStringLiteral("sine=frequency=523:duration=0.6"),
            QStringLiteral("-i"), coverPng,
            QStringLiteral("-map"), QStringLiteral("0:a"),
            QStringLiteral("-map"), QStringLiteral("1:v"),
            QStringLiteral("-c:a"), QStringLiteral("libmp3lame"),
            QStringLiteral("-id3v2_version"), QStringLiteral("3"),
            QStringLiteral("-metadata:s:v"), QStringLiteral("comment=Cover (front)"),
            QStringLiteral("-metadata"), QStringLiteral("title=晚风测试"),
            QStringLiteral("-metadata"), QStringLiteral("artist=陈栖"),
            QStringLiteral("-metadata"), QStringLiteral("album=回声"),
            mp3Path
        });
        QVERIFY2(p2.waitForFinished(15000) && p2.exitCode() == 0, p2.readAllStandardError().constData());

        const auto scanned = LocalScanner::scanDirectory(musicDir, coverCache);
        QCOMPARE(scanned.size(), size_t{2});

        bool foundFlac = false;
        bool foundMp3 = false;
        for (const auto& s : scanned) {
            QCOMPARE(s.resolvedSource(), MusicSource::Local);
            QVERIFY(s.durationMs.has_value() && *s.durationMs >= 400);
            if (s.localPath && QString::fromStdString(*s.localPath).endsWith(QStringLiteral(".flac"))) {
                foundFlac = true;
                QCOMPARE(s.nameQ(), QStringLiteral("松风测试"));
                QCOMPARE(s.artistDisplay(), QStringLiteral("林屿"));
                QCOMPARE(s.albumDisplay(), QStringLiteral("桌面验证"));
                QVERIFY(s.coverUrl().startsWith(QStringLiteral("file://")));
                QImage extracted(QUrl(s.coverUrl()).toLocalFile());
                QVERIFY(!extracted.isNull());
            } else if (s.localPath && QString::fromStdString(*s.localPath).endsWith(QStringLiteral(".mp3"))) {
                foundMp3 = true;
                QCOMPARE(s.nameQ(), QStringLiteral("晚风测试"));
                QCOMPARE(s.artistDisplay(), QStringLiteral("陈栖"));
                QVERIFY(s.coverUrl().startsWith(QStringLiteral("file://")));
            }
        }
        QVERIFY(foundFlac && foundMp3);

        // Play through real PlaybackController + MpvAudioEngine (ao=null) with EQ toggled
        SettingsStore settings(tmp.path() + QStringLiteral("/settings.json"));
        StatsTracker stats(tmp.path() + QStringLiteral("/stats.json"));
        SavedSongsStore saved(tmp.path() + QStringLiteral("/saved.json"));
        LocalLibraryStore localLib(tmp.path() + QStringLiteral("/local.json"));
        OfflineAudioCache offline(tmp.path() + QStringLiteral("/offline"), 64);
        ProviderManager providers(nullptr, nullptr, nullptr, &localLib);
        MpvAudioEngine audio(nullptr, true);
        PlaybackController ctrl(&audio, &providers, &offline, &settings, &stats, &saved, nullptr, nullptr, nullptr,
                                tmp.path() + QStringLiteral("/playback_state.json"));

        QSignalSpy posSpy(&ctrl, &PlaybackController::positionChanged);
        QSignalSpy errSpy(&audio, &MpvAudioEngine::errorOccurred);
        ctrl.applyEqualizer(true, QStringLiteral("流行"),
                            EqualizerModel::findBuiltInPreset(QStringLiteral("流行"))->gainsMb);
        ctrl.playList(scanned, 0);

        QTRY_VERIFY_WITH_TIMEOUT(ctrl.durationMs() >= 400, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(posSpy.count() >= 1, 5000);
        QCOMPARE(errSpy.count(), 0);
        ctrl.applyEqualizer(false, QStringLiteral("平直"), EqualizerModel::GainsArray{});
        ctrl.stop();
    }
};

QTEST_GUILESS_MAIN(E2eLocalAudioTest)
#include "test_e2e_local_audio.moc"
