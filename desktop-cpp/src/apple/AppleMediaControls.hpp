#pragma once

#include "audio/MediaControls.hpp"
#include <memory>

namespace arris {

class AppleMediaControls final : public MediaControls {
public:
    explicit AppleMediaControls(QObject* parent = nullptr);
    ~AppleMediaControls() override;
    void updatePlaybackState(PlaybackState) override;
    void updateTrack(const SongItem&, int64_t, const QString&) override;
    void clearTrack() override;
    void updateDurationMs(int64_t) override;
    void updatePositionMs(int64_t) override;
    void notifySeeked(int64_t) override;
    void updateCapabilities(bool, bool, bool, bool, bool) override;
    void updateRate(double) override;
private:
    struct State;
    std::unique_ptr<State> d;
};

} // namespace arris
