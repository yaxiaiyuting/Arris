#pragma once

#include "audio/IAudioEngine.hpp"
#include <memory>

namespace arris {

// All notifications are forwarded to the Qt event loop. The player and its
// observer tokens live in the Objective-C++ implementation, never in a widget.
class AppleAudioEngine final : public IAudioEngine {
public:
    explicit AppleAudioEngine(QObject* parent = nullptr);
    ~AppleAudioEngine() override;
    void playMedia(const QString&, const HttpHeaders& = {}, int64_t = 0) override;
    void setNextMedia(const QString&, const HttpHeaders& = {}) override;
    void clearNextMedia() override;
    void pause() override;
    void resume() override;
    void stop() override;
    void seekMs(int64_t) override;
    void setVolume(int) override;
    int volume() const override;
    void setSpeed(double) override;
    double speed() const override;
    void setEqualizer(bool, const std::array<int, 10>&) override;
    PlaybackState state() const override;
    int64_t positionMs() const override;
    int64_t durationMs() const override;
    void setGaplessEnabled(bool) override;
    void setDirectCnConnection(bool) override;
    void shutdown() override;
private:
    struct State;
    std::unique_ptr<State> d;
};

} // namespace arris
