#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QString>

#include <cstdint>
#include <memory>

namespace arris {

#ifdef Q_OS_WIN
class WasapiCapture;
#endif

enum class CaptureSource : uint8_t {
    SystemLoopback = 0, // Default audio output (WASAPI loopback or monitor source)
    Microphone = 1,     // Default microphone input
    AudioFile = 2,      // Local audio file via ffmpeg
};

class AudioCapture : public QObject {
    Q_OBJECT
public:
    static constexpr int kSampleRate = 8000;
    static constexpr int kBytesPerSample = 4; // float32le
    static constexpr int kBytesPerSecond = kSampleRate * kBytesPerSample;

    explicit AudioCapture(QObject* parent = nullptr);
    ~AudioCapture() override;

    bool startCapture(CaptureSource source, int maxDurationSec = 15, const QString& filePath = {});
    void stop();
    bool isCapturing() const noexcept;
    double capturedSeconds() const noexcept;
    QByteArray capturedPcm8kF32() const;

#ifndef Q_OS_WIN
    static QString resolveDefaultMonitorSource(); // runs `pactl get-default-sink` -> `<sink>.monitor`
#endif

signals:
    void levelChanged(double rms01);               // ~25 Hz normalized RMS for waveform UI
    void progressChanged(double elapsedSec);
    void checkpointReady(const QByteArray& pcm8kF32, double elapsedSec); // emitted at 3s, 6s, 9s, 12s
    void captureFinished(const QByteArray& pcm8kF32, double elapsedSec);
    void errorOccurred(const QString& message);

private:
    void consumePcm(QByteArray chunk);
    void onReadyReadStdout();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);
    void cleanupProcess();
    void finishCapture();
    void updateLevelAndProgress(const QByteArray& chunk, bool forceEmit);

#ifdef Q_OS_WIN
    std::unique_ptr<WasapiCapture> m_wasapi;
#endif
    QProcess* m_process = nullptr;
    QByteArray m_buffer;
    uint64_t m_generation = 0;
    int m_maxDurationSec = 15;
    qsizetype m_maxBytes = 15 * kBytesPerSecond;
    size_t m_nextCheckpointIdx = 0;
    double m_smoothedRms = 0.0;
    QElapsedTimer m_emitTimer;
    qint64 m_lastLevelEmitMs = -1;
    qint64 m_lastProgressEmitMs = -1;
    bool m_capturing = false;
    bool m_inProcessCallback = false;
};

} // namespace arris
