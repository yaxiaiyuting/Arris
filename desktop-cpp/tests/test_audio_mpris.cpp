#include <QtTest>

#if defined(Q_OS_WIN) && !defined(ARRIS_LEGACY_WIN7)
#include "audio/WindowsMediaControls.hpp"
#elif !defined(Q_OS_WIN)
#include "audio/Mpris2Service.hpp"
#include <QDBusObjectPath>
#endif
#include "audio/AudioCapture.hpp"
#include "audio/MpvAudioEngine.hpp"
#include "core/AudioFingerprint.hpp"
#include "core/EqualizerModel.hpp"

#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <cmath>
#include <cstdint>
#include <numbers>

using namespace arris;

namespace {

void writeLe16(QByteArray& buf, uint16_t v) {
    buf.append(static_cast<char>(v & 0xFF));
    buf.append(static_cast<char>((v >> 8) & 0xFF));
}

void writeLe32(QByteArray& buf, uint32_t v) {
    buf.append(static_cast<char>(v & 0xFF));
    buf.append(static_cast<char>((v >> 8) & 0xFF));
    buf.append(static_cast<char>((v >> 16) & 0xFF));
    buf.append(static_cast<char>((v >> 24) & 0xFF));
}

/// Generates a 440 Hz PCM16 mono WAV file directly in memory (no external tools).
QString writeSineWav(const QString& path, double durationSec = 0.5, int sampleRate = 44100) {
    const uint32_t numSamples = static_cast<uint32_t>(std::llround(durationSec * sampleRate));
    const uint16_t numChannels = 1;
    const uint16_t bitsPerSample = 16;
    const uint16_t blockAlign = static_cast<uint16_t>(numChannels * (bitsPerSample / 8));
    const uint32_t byteRate = static_cast<uint32_t>(sampleRate) * blockAlign;
    const uint32_t dataSize = numSamples * blockAlign;

    QByteArray wav;
    wav.reserve(static_cast<qsizetype>(44 + dataSize));

    wav.append("RIFF", 4);
    writeLe32(wav, 36 + dataSize);
    wav.append("WAVE", 4);

    wav.append("fmt ", 4);
    writeLe32(wav, 16);
    writeLe16(wav, 1); // PCM
    writeLe16(wav, numChannels);
    writeLe32(wav, static_cast<uint32_t>(sampleRate));
    writeLe32(wav, byteRate);
    writeLe16(wav, blockAlign);
    writeLe16(wav, bitsPerSample);

    wav.append("data", 4);
    writeLe32(wav, dataSize);

    const double freq = 440.0;
    const double twoPi = 2.0 * std::numbers::pi;
    for (uint32_t i = 0; i < numSamples; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(sampleRate);
        const double s = 0.25 * std::sin(twoPi * freq * t);
        const int16_t sample = static_cast<int16_t>(std::llround(s * 32767.0));
        writeLe16(wav, static_cast<uint16_t>(sample));
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return {};
    }
    f.write(wav);
    f.close();
    return path;
}

#ifndef ARRIS_LEGACY_WIN7
SongItem makeSampleSong() {
    SongItem s;
    s.id = 123456;
    s.name = "夜曲";
    s.source = "netease";
    ArtistItem a;
    a.id = 6452;
    a.name = "周杰伦";
    s.artists.push_back(a);
    AlbumItem al;
    al.id = 18905;
    al.name = "十一月的萧邦";
    al.picUrl = "https://example.com/cover.jpg";
    s.album = al;
    s.durationMs = 226000;
    return s;
}
#endif

} // namespace

class AudioMprisTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        qputenv("ARRIS_AUDIO_NULL", "1");
        qRegisterMetaType<arris::PlaybackState>("arris::PlaybackState");
    }

    void testMpvInitAndControls() {
        MpvAudioEngine engine;
        QVERIFY(engine.isValid());
        QVERIFY(engine.isNullAudioOutput());
        QCOMPARE(engine.state(), PlaybackState::Stopped);

        engine.setVolume(150);
        QCOMPARE(engine.volume(), 100);
        engine.setVolume(-10);
        QCOMPARE(engine.volume(), 0);
        engine.setVolume(65);
        QCOMPARE(engine.volume(), 65);

        engine.setSpeed(5.0);
        QCOMPARE(engine.speed(), 2.0);
        engine.setSpeed(0.1);
        QCOMPARE(engine.speed(), 0.5);
        engine.setSpeed(1.25);
        QCOMPARE(engine.speed(), 1.25);

        const std::array<int, 10> gains = {300, 200, 0, -100, 0, 100, 200, 300, 400, 500};
        engine.setEqualizer(true, gains);
        QCOMPARE(engine.activeAudioFilter(), EqualizerModel::buildMpvLavfiFilterQ(gains));

        engine.setEqualizer(false, gains);
        QVERIFY(engine.activeAudioFilter().isEmpty());

        // All-zero gains should produce empty filter even when enabled.
        engine.setEqualizer(true, {});
        QVERIFY(engine.activeAudioFilter().isEmpty());
    }

    void testMpvHeaderAndUriHelpers() {
        QVERIFY(MpvAudioEngine::isLocalUri(QStringLiteral("/tmp/test.wav")));
        QVERIFY(MpvAudioEngine::isLocalUri(QStringLiteral("C:/Music/本地 歌曲.flac")));
        QVERIFY(MpvAudioEngine::isLocalUri(QStringLiteral(R"(D:\Music\本地 歌曲.flac)")));
        QVERIFY(MpvAudioEngine::isLocalUri(QStringLiteral("file:///C:/Music/test.wav")));
        QVERIFY(MpvAudioEngine::isLocalUri(QStringLiteral("file:///tmp/test.wav")));
        QVERIFY(!MpvAudioEngine::isLocalUri(QStringLiteral("https://example.com/a.mp3")));
        QVERIFY(!MpvAudioEngine::isLocalUri(QStringLiteral("http://example.com/a.mp3")));

        const HttpHeaders raw = {
            {"Referer", "https://www.bilibili.com/\r\n"},
            {"User-Agent", "Arris/1.0\n"},
            {"X-Custom", "a, b"},
        };
        const HttpHeaders norm = MpvAudioEngine::normalizeHeaders(raw);
        QCOMPARE(norm.size(), size_t{3});
        QCOMPARE(norm[0].first, std::string("referer"));
        QCOMPARE(norm[0].second, std::string("https://www.bilibili.com/"));
        QCOMPARE(norm[1].first, std::string("user-agent"));
        QCOMPARE(norm[1].second, std::string("Arris/1.0"));
        QCOMPARE(norm[2].first, std::string("x-custom"));
        QCOMPARE(norm[2].second, std::string("a, b"));

        const HttpHeaders other = {
            {"referer", "https://y.qq.com/"},
        };
        QVERIFY(!MpvAudioEngine::headersEqual(norm, MpvAudioEngine::normalizeHeaders(other)));
        QVERIFY(MpvAudioEngine::headersEqual(norm, MpvAudioEngine::normalizeHeaders(raw)));
    }

    void testRecognitionFileCapture() {
        if (QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty()) {
#ifdef Q_OS_WIN
            QFAIL("The Windows runtime requires FFmpeg");
#else
            QSKIP("ffmpeg not available");
#endif
        }
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto wav = writeSineWav(tmp.filePath(QStringLiteral("识曲 片段.wav")), 5.0);
        QVERIFY(!wav.isEmpty());
        AudioCapture capture;
        QSignalSpy error(&capture, &AudioCapture::errorOccurred);
        QSignalSpy finished(&capture, &AudioCapture::captureFinished);
        QSignalSpy checkpoints(&capture, &AudioCapture::checkpointReady);
        QVERIFY(!capture.startCapture(CaptureSource::AudioFile, 4, wav + QStringLiteral(".missing")));
        QCOMPARE(error.count(), 1);
        error.clear();
        QVERIFY(capture.startCapture(CaptureSource::AudioFile, 4, wav));
        capture.stop();
        QVERIFY(!capture.isCapturing());
        QVERIFY(capture.startCapture(CaptureSource::AudioFile, 4, wav));
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() || !error.isEmpty(), 10000);
        QVERIFY2(error.isEmpty(), qPrintable(error.isEmpty() ? QString{} : error.first().first().toString()));
        QCOMPARE(finished.count(), 1);
        QCOMPARE(checkpoints.count(), 1);
        QCOMPARE(checkpoints.first().at(0).toByteArray().size(), 3 * AudioCapture::kBytesPerSecond);
        QCOMPARE(checkpoints.first().at(1).toDouble(), 3.0);
        QCOMPARE(capture.capturedSeconds(), 4.0);
        QCOMPARE(capture.capturedPcm8kF32(), finished.first().first().toByteArray());
        QVERIFY(AudioFingerprint::generateFrom8kF32Bytes(capture.capturedPcm8kF32()).ok);
        QVERIFY(!capture.isCapturing());
    }

    void testMpvMissingFileError() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MpvAudioEngine engine;
        QVERIFY(engine.isValid());

        QSignalSpy errorSpy(&engine, &IAudioEngine::errorOccurred);
        QSignalSpy stateSpy(&engine, &IAudioEngine::stateChanged);

        engine.playMedia(dir.filePath(QStringLiteral("definitely_missing_arris_audio.wav")));
        QTRY_VERIFY_WITH_TIMEOUT(errorSpy.count() >= 1, 3000);
        QCOMPARE(engine.state(), PlaybackState::Error);
        QVERIFY(stateSpy.count() >= 1);
    }

    void testMpvPlayGeneratedWav() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString wavPath = writeSineWav(dir.filePath(QStringLiteral("sine.wav")), 0.5, 44100);
        QVERIFY(!wavPath.isEmpty());
        QVERIFY(QFile::exists(wavPath));

        MpvAudioEngine engine;
        QVERIFY(engine.isValid());

        QSignalSpy durationSpy(&engine, &IAudioEngine::durationChanged);
        QSignalSpy finishedSpy(&engine, &IAudioEngine::trackFinished);
        QSignalSpy stateSpy(&engine, &IAudioEngine::stateChanged);
        QSignalSpy errorSpy(&engine, &IAudioEngine::errorOccurred);

        qint64 observedDurationMs = 0;
        connect(&engine, &IAudioEngine::durationChanged, &engine,
                [&observedDurationMs](qint64 ms) {
                    if (ms > observedDurationMs) observedDurationMs = ms;
                });

        // Pass bogus HTTP headers with a local file to verify they are ignored safely.
        engine.playMedia(wavPath, {{"Referer", "https://www.bilibili.com/"}});

        QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() >= 1, 5000);
        QCOMPARE(errorSpy.count(), 0);
        QVERIFY2(observedDurationMs >= 400 && observedDurationMs <= 650,
                 qPrintable(QStringLiteral("Unexpected duration: %1 ms").arg(observedDurationMs)));
        QVERIFY(durationSpy.count() >= 1);
        QVERIFY(stateSpy.count() >= 2);
        QCOMPARE(engine.state(), PlaybackState::Stopped);
    }

    void testMpvGaplessAndHeaderTransition() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString wav1 = writeSineWav(dir.filePath(QStringLiteral("one.wav")), 0.35, 44100);
        const QString wav2 = writeSineWav(dir.filePath(QStringLiteral("two.wav")), 0.35, 44100);
        QVERIFY(!wav1.isEmpty() && !wav2.isEmpty());

        MpvAudioEngine engine;
        QVERIFY(engine.isValid());

        QSignalSpy nextSpy(&engine, &IAudioEngine::nextTrackStarted);
        QSignalSpy finishedSpy(&engine, &IAudioEngine::trackFinished);
        QSignalSpy errorSpy(&engine, &IAudioEngine::errorOccurred);

        engine.playMedia(wav1);
        engine.setNextMedia(wav2);

        QTRY_VERIFY_WITH_TIMEOUT(nextSpy.count() >= 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() >= 1, 5000);
        QCOMPARE(errorSpy.count(), 0);
    }

#if defined(Q_OS_WIN) && !defined(ARRIS_LEGACY_WIN7)
    void testWindowsMediaControlsWithoutWindow() {
        WindowsMediaControls controls;
        QVERIFY(!controls.attachToWindow(0));
        controls.updateTrack(makeSampleSong(), 226000, {});
        controls.updatePlaybackState(PlaybackState::Playing);
        controls.updateDurationMs(227000);
        controls.updatePositionMs(12345);
        controls.notifySeeked(25000);
        controls.updateCapabilities(true, true, true, true, true);
        controls.clearTrack();
    }
#elif !defined(Q_OS_WIN)
    void testMpris2HelpersAndStateUpdates() {
        QCOMPARE(Mpris2Service::playbackStatusString(PlaybackState::Playing), QStringLiteral("Playing"));
        QCOMPARE(Mpris2Service::playbackStatusString(PlaybackState::Loading), QStringLiteral("Playing"));
        QCOMPARE(Mpris2Service::playbackStatusString(PlaybackState::Paused), QStringLiteral("Paused"));
        QCOMPARE(Mpris2Service::playbackStatusString(PlaybackState::Stopped), QStringLiteral("Stopped"));
        QCOMPARE(Mpris2Service::playbackStatusString(PlaybackState::Error), QStringLiteral("Stopped"));

        QCOMPARE(Mpris2Service::loopStatusString(QueueMode::Single), QStringLiteral("Track"));
        QCOMPARE(Mpris2Service::loopStatusString(QueueMode::Cycle), QStringLiteral("Playlist"));
        QCOMPARE(Mpris2Service::loopStatusString(QueueMode::Infinity), QStringLiteral("Playlist"));
        QCOMPARE(Mpris2Service::loopStatusString(QueueMode::Line), QStringLiteral("None"));
        QCOMPARE(Mpris2Service::loopStatusString(QueueMode::Shuffle), QStringLiteral("None"));

        QCOMPARE(Mpris2Service::queueModeFromLoopStatus(QStringLiteral("Track"), false), QueueMode::Single);
        QCOMPARE(Mpris2Service::queueModeFromLoopStatus(QStringLiteral("Playlist"), false), QueueMode::Cycle);
        QCOMPARE(Mpris2Service::queueModeFromLoopStatus(QStringLiteral("Playlist"), true), QueueMode::Shuffle);
        QCOMPARE(Mpris2Service::queueModeFromLoopStatus(QStringLiteral("None"), false), QueueMode::Line);

        const SongItem song = makeSampleSong();
        const QVariantMap meta = Mpris2Service::buildMetadataMap(song, 226500, QStringLiteral("https://cdn.example.com/art.png"));
        QVERIFY(meta.contains(QStringLiteral("mpris:trackid")));
        const auto trackId = meta.value(QStringLiteral("mpris:trackid")).value<QDBusObjectPath>();
        QCOMPARE(trackId.path(), QStringLiteral("/org/mpris/MediaPlayer2/arris/track/netease_123456"));
        QCOMPARE(meta.value(QStringLiteral("mpris:length")).toLongLong(), 226500000LL);
        QCOMPARE(meta.value(QStringLiteral("mpris:artUrl")).toString(), QStringLiteral("https://cdn.example.com/art.png"));
        QCOMPARE(meta.value(QStringLiteral("xesam:title")).toString(), QStringLiteral("夜曲"));
        QCOMPARE(meta.value(QStringLiteral("xesam:artist")).toStringList(), QStringList{QStringLiteral("周杰伦")});
        QCOMPARE(meta.value(QStringLiteral("xesam:album")).toString(), QStringLiteral("十一月的萧邦"));

        // Fallback to song.durationMs and song.coverUrl() when overrides omitted
        const QVariantMap fallbackMeta = Mpris2Service::buildMetadataMap(song);
        QCOMPARE(fallbackMeta.value(QStringLiteral("mpris:length")).toLongLong(), 226000000LL);
        QCOMPARE(fallbackMeta.value(QStringLiteral("mpris:artUrl")).toString(), QStringLiteral("https://example.com/cover.jpg"));

        // Must never crash whether or not a D-Bus session bus is present.
        Mpris2Service service(nullptr, true);
        service.updateTrack(song, 226000);
        service.updatePlaybackState(PlaybackState::Playing);
        service.updatePositionMs(12345);
        service.notifySeeked(25000);
        service.updateVolume(42);
        service.updateRate(1.5);
        service.updateQueueMode(QueueMode::Shuffle);
        service.updateCapabilities(true, true, true, true, true);

        QCOMPARE(service.playbackStatus(), QStringLiteral("Playing"));
        QCOMPARE(service.positionUs(), 25000000LL);
        QCOMPARE(service.volume(), 0.42);
        QCOMPARE(service.rate(), 1.5);
        QCOMPARE(service.loopStatus(), QStringLiteral("None"));
        QVERIFY(service.shuffle());
        QVERIFY(service.canGoNext());
        QVERIFY(service.canSeek());

        service.clearTrack();
        QVERIFY(service.metadata().isEmpty());
    }
#endif
};

QTEST_MAIN(AudioMprisTest)
#include "test_audio_mpris.moc"
