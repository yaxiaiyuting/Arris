#include "audio/AudioCapture.hpp"

#ifdef Q_OS_WIN
#include "audio/WasapiCapture.hpp"
#include <QCoreApplication>
#include <qt_windows.h>
#endif

#include <QFileInfo>
#include <QStandardPaths>
#include <QStringList>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace arris {

namespace {

constexpr std::array<int, 4> kCheckpointSeconds = {3, 6, 9, 12};
constexpr qint64 kUiEmitIntervalMs = 40; // ~25 Hz
constexpr int kProcessStopWaitMs = 300;

struct ScopedBoolFlag {
    bool& flag;
    bool prev;
    explicit ScopedBoolFlag(bool& f) noexcept : flag(f), prev(f) { flag = true; }
    ~ScopedBoolFlag() { flag = prev; }
    ScopedBoolFlag(const ScopedBoolFlag&) = delete;
    ScopedBoolFlag& operator=(const ScopedBoolFlag&) = delete;
};

#ifndef Q_OS_WIN
constexpr int kPactlTimeoutMs = 2000;

QString runPactlQuery(const QStringList& args) {
    const QString pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
    if (pactl.isEmpty()) {
        return {};
    }
    QProcess proc;
    proc.start(pactl, args);
    if (!proc.waitForStarted(kPactlTimeoutMs)) {
        return {};
    }
    if (!proc.waitForFinished(kPactlTimeoutMs)) {
        proc.kill();
        proc.waitForFinished(kProcessStopWaitMs);
        return {};
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        return {};
    }
    return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
}

QString resolveDefaultSinkName() {
    const QString sink = runPactlQuery({QStringLiteral("get-default-sink")});
    if (sink.isEmpty() || sink == QStringLiteral("@DEFAULT_SINK@") ||
        sink == QStringLiteral("(null)")) {
        return {};
    }
    return sink;
}
#endif

double computeNormalizedRms(const QByteArray& chunk) noexcept {
    const qsizetype sampleCount = chunk.size() / AudioCapture::kBytesPerSample;
    if (sampleCount <= 0) {
        return 0.0;
    }
    const auto* bytes = reinterpret_cast<const uint8_t*>(chunk.constData());
    double sumSq = 0.0;
    qsizetype valid = 0;
    for (qsizetype i = 0; i < sampleCount; ++i) {
        const qsizetype off = i * 4;
        const uint32_t bits = static_cast<uint32_t>(bytes[off]) |
                              (static_cast<uint32_t>(bytes[off + 1]) << 8) |
                              (static_cast<uint32_t>(bytes[off + 2]) << 16) |
                              (static_cast<uint32_t>(bytes[off + 3]) << 24);
        const float sample = std::bit_cast<float>(bits);
        if (std::isfinite(sample)) {
            const double d = static_cast<double>(sample);
            sumSq += d * d;
            ++valid;
        }
    }
    if (valid <= 0) {
        return 0.0;
    }
    const double rms = std::sqrt(sumSq / static_cast<double>(valid));
    // Gentle gain curve so typical music/speech RMS (~0.05..0.35) maps nicely to [0, 1].
    return std::clamp(rms * 2.8, 0.0, 1.0);
}

QByteArray alignedPcmView(const QByteArray& buf) {
    const qsizetype alignedSize = buf.size() - (buf.size() % AudioCapture::kBytesPerSample);
    if (alignedSize == buf.size()) {
        return buf;
    }
    return buf.left(alignedSize);
}

} // namespace

AudioCapture::AudioCapture(QObject* parent) : QObject(parent) {}

AudioCapture::~AudioCapture() {
    stop();
}

#ifndef Q_OS_WIN
QString AudioCapture::resolveDefaultMonitorSource() {
    const QString sink = resolveDefaultSinkName();
    if (!sink.isEmpty()) {
        if (sink.endsWith(QStringLiteral(".monitor"))) {
            return sink;
        }
        return sink + QStringLiteral(".monitor");
    }

    // Fallback: inspect `pactl list short sources` for a `.monitor` source.
    const QString output =
        runPactlQuery({QStringLiteral("list"), QStringLiteral("short"), QStringLiteral("sources")});
    if (output.isEmpty()) {
        return {};
    }

    QString runningMonitor;
    QString idleMonitor;
    QString anyMonitor;
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& rawLine : lines) {
        const QStringList cols = rawLine.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (cols.size() < 2) {
            continue;
        }
        const QString& name = cols.at(1);
        if (!name.endsWith(QStringLiteral(".monitor"))) {
            continue;
        }
        const QString state = cols.size() >= 5 ? cols.last().toUpper() : QString{};
        if (state == QStringLiteral("RUNNING") && runningMonitor.isEmpty()) {
            runningMonitor = name;
        } else if (state == QStringLiteral("IDLE") && idleMonitor.isEmpty()) {
            idleMonitor = name;
        } else if (anyMonitor.isEmpty()) {
            anyMonitor = name;
        }
    }

    if (!runningMonitor.isEmpty()) {
        return runningMonitor;
    }
    if (!idleMonitor.isEmpty()) {
        return idleMonitor;
    }
    return anyMonitor;
}
#endif

bool AudioCapture::startCapture(CaptureSource source, int maxDurationSec, const QString& filePath) {
    stop();

    const int clampedSec = std::clamp(maxDurationSec <= 0 ? 15 : maxDurationSec, 1, 60);
    m_maxDurationSec = clampedSec;
    m_maxBytes = static_cast<qsizetype>(clampedSec) * kBytesPerSecond;
    m_buffer.clear();
    m_buffer.reserve(m_maxBytes);
    m_nextCheckpointIdx = 0;
    m_smoothedRms = 0.0;
    m_lastLevelEmitMs = -1;
    m_lastProgressEmitMs = -1;
    m_emitTimer.restart();

    QString program;
    QStringList args;

    switch (source) {
#ifdef Q_OS_WIN
    case CaptureSource::SystemLoopback:
    case CaptureSource::Microphone: {
        m_wasapi = std::make_unique<WasapiCapture>(source == CaptureSource::SystemLoopback, clampedSec);
        const auto generation = m_generation;
        connect(m_wasapi.get(), &WasapiCapture::pcmReady, this,
                [this, generation](const QByteArray& pcm) {
                    if (m_generation == generation) consumePcm(pcm);
                }, Qt::QueuedConnection);
        connect(m_wasapi.get(), &WasapiCapture::failed, this,
                [this, generation](const QString& message) {
                    if (m_generation != generation) return;
                    stop();
                    emit errorOccurred(message);
                }, Qt::QueuedConnection);
        connect(m_wasapi.get(), &WasapiCapture::completed, this, [this, generation]() {
            if (m_generation != generation) return;
            if (m_buffer.isEmpty()) {
                stop();
                emit errorOccurred(QStringLiteral("未采集到音频，请检查默认音频设备后重试"));
            } else {
                finishCapture();
            }
        }, Qt::QueuedConnection);
        m_capturing = true;
        m_wasapi->start();
        return true;
    }
#else
    case CaptureSource::SystemLoopback: {
        const QString parec = QStandardPaths::findExecutable(QStringLiteral("parec"));
        const QString pwRecord = QStandardPaths::findExecutable(QStringLiteral("pw-record"));
        if (!parec.isEmpty()) {
            QString monitor = resolveDefaultMonitorSource();
            if (monitor.isEmpty()) {
                monitor = QStringLiteral("@DEFAULT_MONITOR@");
            }
            program = parec;
            args = {
                QStringLiteral("--raw"),
                QStringLiteral("--format=float32le"),
                QStringLiteral("--rate=8000"),
                QStringLiteral("--channels=1"),
                QStringLiteral("--device=") + monitor,
                QStringLiteral("--latency-msec=80"),
            };
        } else if (!pwRecord.isEmpty()) {
            const QString sink = resolveDefaultSinkName();
            program = pwRecord;
            if (!sink.isEmpty()) {
                args << (QStringLiteral("--target=") + sink);
            }
            args << QStringLiteral("--raw")
                 << QStringLiteral("-P") << QStringLiteral("stream.capture.sink=true")
                 << QStringLiteral("--format=f32")
                 << QStringLiteral("--rate=8000")
                 << QStringLiteral("--channels=1")
                 << QStringLiteral("-");
        } else {
            emit errorOccurred(QStringLiteral(
                "No audio capture backend found (install pipewire-pulse/parec or pipewire/pw-record)"));
            return false;
        }
        break;
    }

    case CaptureSource::Microphone: {
        const QString parec = QStandardPaths::findExecutable(QStringLiteral("parec"));
        const QString pwRecord = QStandardPaths::findExecutable(QStringLiteral("pw-record"));
        if (!parec.isEmpty()) {
            program = parec;
            args = {
                QStringLiteral("--raw"),
                QStringLiteral("--format=float32le"),
                QStringLiteral("--rate=8000"),
                QStringLiteral("--channels=1"),
                QStringLiteral("--latency-msec=80"),
            };
        } else if (!pwRecord.isEmpty()) {
            program = pwRecord;
            args = {
                QStringLiteral("--raw"),
                QStringLiteral("--format=f32"),
                QStringLiteral("--rate=8000"),
                QStringLiteral("--channels=1"),
                QStringLiteral("-"),
            };
        } else {
            emit errorOccurred(QStringLiteral(
                "No microphone capture backend found (install pipewire-pulse/parec or pipewire/pw-record)"));
            return false;
        }
        break;
    }

#endif
    case CaptureSource::AudioFile: {
        if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
            emit errorOccurred(QStringLiteral("Audio file does not exist: %1").arg(filePath));
            return false;
        }
#ifdef Q_OS_WIN
        // Prefer the packaged binary even when launched from another working directory.
        QString ffmpeg = QCoreApplication::applicationDirPath() + QStringLiteral("/ffmpeg.exe");
        if (!QFileInfo(ffmpeg).isFile()) {
            ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg.exe"));
        }
#else
        const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
#endif
        if (ffmpeg.isEmpty()) {
            emit errorOccurred(QStringLiteral("ffmpeg is required to recognize audio files"));
            return false;
        }
        program = ffmpeg;
        args = {
            QStringLiteral("-nostdin"),
            QStringLiteral("-v"),
            QStringLiteral("error"),
            QStringLiteral("-t"),
            QString::number(clampedSec),
            QStringLiteral("-i"),
            filePath,
            QStringLiteral("-ac"),
            QStringLiteral("1"),
            QStringLiteral("-ar"),
            QStringLiteral("8000"),
            QStringLiteral("-f"),
            QStringLiteral("f32le"),
            QStringLiteral("pipe:1"),
        };
        break;
    }
    }

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_WIN
    m_process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif

    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &AudioCapture::onReadyReadStdout);
    connect(m_process, &QProcess::finished,
            this, &AudioCapture::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred,
            this, &AudioCapture::onProcessError);

    m_capturing = true;
    m_process->start(program, args, QIODevice::ReadOnly);
    if (!m_process) return false; // FailedToStart can be delivered synchronously on Windows.
    if (!m_process->waitForStarted(3000)) {
        if (!m_process) return false;
        const QString errMsg = m_process->errorString();
        m_capturing = false;
        cleanupProcess();
        emit errorOccurred(QStringLiteral("Failed to start %1: %2").arg(program, errMsg));
        return false;
    }

    return true;
}

void AudioCapture::stop() {
    ++m_generation; // Discard queued samples from a previous or cancelled recording.
    m_capturing = false;
#ifdef Q_OS_WIN
    m_wasapi.reset();
#endif
    cleanupProcess();
}

bool AudioCapture::isCapturing() const noexcept {
    return m_capturing;
}

double AudioCapture::capturedSeconds() const noexcept {
    const qsizetype samples = m_buffer.size() / kBytesPerSample;
    return static_cast<double>(samples) / static_cast<double>(kSampleRate);
}

QByteArray AudioCapture::capturedPcm8kF32() const {
    return alignedPcmView(m_buffer);
}

void AudioCapture::cleanupProcess() {
    if (!m_process) {
        return;
    }
    QProcess* proc = m_process;
    m_process = nullptr;
    proc->disconnect(this);

    if (proc->state() != QProcess::NotRunning) {
        proc->terminate();
        if (!proc->waitForFinished(kProcessStopWaitMs)) {
            proc->kill();
            proc->waitForFinished(kProcessStopWaitMs);
        }
    }

    if (m_inProcessCallback) {
        proc->deleteLater();
    } else {
        delete proc;
    }
}

void AudioCapture::updateLevelAndProgress(const QByteArray& chunk, bool forceEmit) {
    const double instant = computeNormalizedRms(chunk);
    m_smoothedRms = (m_lastLevelEmitMs < 0)
                        ? instant
                        : std::clamp(0.65 * m_smoothedRms + 0.35 * instant, 0.0, 1.0);

    const qint64 nowMs = m_emitTimer.elapsed();
    if (forceEmit || m_lastLevelEmitMs < 0 || (nowMs - m_lastLevelEmitMs) >= kUiEmitIntervalMs) {
        m_lastLevelEmitMs = nowMs;
        emit levelChanged(m_smoothedRms);
    }
    if (forceEmit || m_lastProgressEmitMs < 0 ||
        (nowMs - m_lastProgressEmitMs) >= kUiEmitIntervalMs) {
        m_lastProgressEmitMs = nowMs;
        emit progressChanged(capturedSeconds());
    }
}

void AudioCapture::finishCapture() {
    if (!m_capturing) {
        return;
    }
    stop();

    const QByteArray finalPcm = alignedPcmView(m_buffer);
    const double elapsed =
        static_cast<double>(finalPcm.size() / kBytesPerSample) / static_cast<double>(kSampleRate);
    emit progressChanged(elapsed);
    emit captureFinished(finalPcm, elapsed);
}

void AudioCapture::onReadyReadStdout() {
    if (!m_capturing || !m_process) {
        return;
    }
    ScopedBoolFlag guard(m_inProcessCallback);

    consumePcm(m_process->readAllStandardOutput());
}

void AudioCapture::consumePcm(QByteArray chunk) {
    const auto generation = m_generation;
    if (!m_capturing || chunk.isEmpty()) {
        return;
    }

    const qsizetype remaining = m_maxBytes - m_buffer.size();
    if (remaining <= 0) {
        finishCapture();
        return;
    }
    if (chunk.size() > remaining) {
        chunk.truncate(remaining);
    }

    m_buffer.append(chunk);
    const bool reachedMax = (m_buffer.size() >= m_maxBytes);

    updateLevelAndProgress(chunk, reachedMax);
    if (!m_capturing || m_generation != generation) {
        return;
    }

    // Emit progressive checkpoints at 3s, 6s, 9s, 12s (strictly below maxDurationSec).
    while (m_nextCheckpointIdx < kCheckpointSeconds.size()) {
        const int cpSec = kCheckpointSeconds[m_nextCheckpointIdx];
        if (cpSec >= m_maxDurationSec) {
            m_nextCheckpointIdx = kCheckpointSeconds.size();
            break;
        }
        const qsizetype cpBytes = static_cast<qsizetype>(cpSec) * kBytesPerSecond;
        if (m_buffer.size() < cpBytes) {
            break;
        }
        ++m_nextCheckpointIdx;
        emit checkpointReady(m_buffer.left(cpBytes), static_cast<double>(cpSec));
        if (!m_capturing || m_generation != generation) {
            return;
        }
    }

    if (reachedMax) {
        finishCapture();
    }
}

void AudioCapture::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    if (!m_capturing || !m_process) {
        return;
    }
    ScopedBoolFlag guard(m_inProcessCallback);

    const QString stderrText =
        QString::fromUtf8(m_process->readAllStandardError()).trimmed();

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        m_capturing = false;
        cleanupProcess();
        emit errorOccurred(stderrText.isEmpty()
                               ? QStringLiteral("Audio capture process exited with code %1").arg(exitCode)
                               : stderrText);
        return;
    }

    // The last read can cross a checkpoint or complete the capture. Signal
    // handlers may even start another recording before this call returns.
    const auto generation = m_generation;
    consumePcm(m_process->readAllStandardOutput());
    if (m_generation != generation || !m_capturing) return;

    if (m_buffer.size() < kBytesPerSample) {
        m_capturing = false;
        cleanupProcess();
        emit errorOccurred(stderrText.isEmpty()
                               ? QStringLiteral("No audio samples were captured")
                               : stderrText);
        return;
    }

    finishCapture();
}

void AudioCapture::onProcessError(QProcess::ProcessError error) {
    if (!m_capturing || !m_process) {
        return;
    }
    ScopedBoolFlag guard(m_inProcessCallback);

    const QString stderrText =
        QString::fromUtf8(m_process->readAllStandardError()).trimmed();
    const QString errStr = m_process->errorString();
    m_capturing = false;
    cleanupProcess();

    QString msg = QStringLiteral("Audio capture failed (code %1): %2")
                      .arg(static_cast<int>(error))
                      .arg(errStr);
    if (!stderrText.isEmpty()) {
        msg += QStringLiteral(" — ") + stderrText;
    }
    emit errorOccurred(msg);
}

} // namespace arris
