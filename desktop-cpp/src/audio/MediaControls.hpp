#pragma once

#include "audio/IAudioEngine.hpp"
#include "core/Models.hpp"
#include "core/QueueEngine.hpp"

namespace arris {

// PlaybackController publishes player state here. Platform backends deliver
// requests on the Qt thread, including callbacks originating in Windows Runtime.
class MediaControls : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void updatePlaybackState(PlaybackState state) = 0;
    virtual void updateTrack(const SongItem& song, int64_t durationMs, const QString& artUrl) = 0;
    virtual void clearTrack() = 0;
    virtual void updateDurationMs(int64_t durationMs) = 0;
    virtual void updatePositionMs(int64_t positionMs) = 0;
    virtual void notifySeeked(int64_t positionMs) = 0;
    virtual void updateCapabilities(bool next, bool previous, bool play, bool pause, bool seek) = 0;
    virtual void updateVolume(int /*percent*/) {}
    virtual void updateRate(double /*rate*/) {}
    virtual void updateQueueMode(QueueMode /*mode*/) {}

signals:
    void playRequested();
    void pauseRequested();
    void playPauseRequested();
    void stopRequested();
    void nextRequested();
    void previousRequested();
    void seekOffsetUsRequested(qlonglong offsetUs);
    void setPositionUsRequested(qlonglong posUs);
    void volumeRequested(double volume01);
    void rateRequested(double rate);
    void shuffleRequested(bool shuffle);
    void loopStatusRequested(const QString& loopStatus);
    void raiseRequested();
    void quitRequested();
};

} // namespace arris
