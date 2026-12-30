#pragma once

#include "audio/MediaControls.hpp"

#include <memory>

namespace arris {

class WindowsMediaControls final : public MediaControls {
public:
    WindowsMediaControls();
    ~WindowsMediaControls() override;

    bool attachToWindow(quintptr windowId);
    void updatePlaybackState(PlaybackState state) override;
    void updateTrack(const SongItem& song, int64_t durationMs, const QString& artUrl) override;
    void clearTrack() override;
    void updateDurationMs(int64_t durationMs) override;
    void updatePositionMs(int64_t positionMs) override;
    void notifySeeked(int64_t positionMs) override;
    void updateCapabilities(bool next, bool previous, bool play, bool pause, bool seek) override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace arris
