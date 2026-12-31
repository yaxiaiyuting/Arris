#pragma once

#include <QObject>
#include <QString>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace arris {

enum class PlaybackState : uint8_t {
    Stopped = 0,
    Loading,
    Playing,
    Paused,
    Error,
};

using HttpHeaders = std::vector<std::pair<std::string, std::string>>;

class IAudioEngine : public QObject {
    Q_OBJECT
public:
    explicit IAudioEngine(QObject* parent = nullptr) : QObject(parent) {}
    ~IAudioEngine() override = default;

    virtual void playMedia(const QString& uri, const HttpHeaders& headers = {}, int64_t startPosMs = 0) = 0;
    virtual void setNextMedia(const QString& uri, const HttpHeaders& headers = {}) = 0;
    virtual void clearNextMedia() = 0;

    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop() = 0;
    virtual void seekMs(int64_t positionMs) = 0;

    virtual void setVolume(int percent) = 0; // 0..100
    virtual int volume() const = 0;

    virtual void setSpeed(double speed) = 0; // 0.5..2.0
    virtual double speed() const = 0;

    virtual void setGaplessEnabled(bool) {}
    virtual void setDirectCnConnection(bool) {}
    virtual void shutdown() { stop(); }
    virtual void setEqualizer(bool enabled, const std::array<int, 10>& gainsMb) = 0;

    virtual PlaybackState state() const = 0;
    virtual int64_t positionMs() const = 0;
    virtual int64_t durationMs() const = 0;

signals:
    void stateChanged(arris::PlaybackState state);
    void positionChanged(qint64 positionMs);
    void durationChanged(qint64 durationMs);
    void bufferingChanged(bool buffering);
    void trackFinished();
    void nextTrackStarted();
    void errorOccurred(const QString& message);
};

} // namespace arris
