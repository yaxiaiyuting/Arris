#include "AppleMediaControls.hpp"
#import <MediaPlayer/MediaPlayer.h>

#include <QCoreApplication>
#include <QPointer>

#include <algorithm>
#include <cmath>
#include <vector>

namespace arris {
namespace {
NSString* text(const QString& s) {
    return [NSString stringWithUTF8String:s.toUtf8().constData()];
}
}

struct AppleMediaControls::State {
    struct Binding {
        MPRemoteCommand* command;
        id token;
    };
    std::vector<Binding> commands;
    MPRemoteCommandCenter* center = [MPRemoteCommandCenter sharedCommandCenter];
    MPNowPlayingInfoCenter* info = [MPNowPlayingInfoCenter defaultCenter];
    NSMutableDictionary* track = nil;
    PlaybackState state = PlaybackState::Stopped;
    int64_t lastPosition = 0;
    int64_t publishedPosition = 0;
    double rate = 1.0;

    explicit State(AppleMediaControls* parent) {
        // MPRemoteCommand handlers need not run on the Qt/GUI thread.
        QPointer<AppleMediaControls> guard(parent);
        auto bind = [&](MPRemoteCommand* command, void (MediaControls::*signal)()) {
            id token = [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent*) {
                auto* app = QCoreApplication::instance();
                if (!app) return MPRemoteCommandHandlerStatusCommandFailed;
                QMetaObject::invokeMethod(app, [guard, signal] {
                    if (guard) (guard.data()->*signal)();
                }, Qt::QueuedConnection);
                return MPRemoteCommandHandlerStatusSuccess;
            }];
            commands.push_back({command, token});
        };
        bind(center.playCommand, &MediaControls::playRequested);
        bind(center.pauseCommand, &MediaControls::pauseRequested);
        bind(center.togglePlayPauseCommand, &MediaControls::playPauseRequested);
        bind(center.nextTrackCommand, &MediaControls::nextRequested);
        bind(center.previousTrackCommand, &MediaControls::previousRequested);
        bind(center.stopCommand, &MediaControls::stopRequested);
        auto* seek = center.changePlaybackPositionCommand;
        id token = [seek addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent* event) {
            auto* app = QCoreApplication::instance();
            if (!app || ![event isKindOfClass:[MPChangePlaybackPositionCommandEvent class]])
                return MPRemoteCommandHandlerStatusCommandFailed;
            const double time = [(MPChangePlaybackPositionCommandEvent*)event positionTime];
            if (!std::isfinite(time) || time < 0 || time >= static_cast<double>(INT64_MAX / 1000000))
                return MPRemoteCommandHandlerStatusCommandFailed;
            QMetaObject::invokeMethod(app, [guard, time] {
                if (guard) emit guard->setPositionUsRequested(std::llround(time * 1000000));
            }, Qt::QueuedConnection);
            return MPRemoteCommandHandlerStatusSuccess;
        }];
        commands.push_back({seek, token});
    }

    ~State() {
        for (const auto& entry : commands)
            if (entry.token) [entry.command removeTarget:entry.token];
        if (track) info.nowPlayingInfo = nil;
    }

    void publish() {
        if (!track) return;
        track[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(lastPosition / 1000.0);
        track[MPNowPlayingInfoPropertyPlaybackRate] = @(state == PlaybackState::Playing ? rate : 0.0);
        publishedPosition = lastPosition;
        info.nowPlayingInfo = track;
#ifdef Q_OS_MACOS
        if (state == PlaybackState::Playing) info.playbackState = MPNowPlayingPlaybackStatePlaying;
        else if (state == PlaybackState::Paused || state == PlaybackState::Loading)
            info.playbackState = MPNowPlayingPlaybackStatePaused;
        else info.playbackState = MPNowPlayingPlaybackStateStopped;
#endif
    }
};

AppleMediaControls::AppleMediaControls(QObject* parent)
    : MediaControls(parent), d(std::make_unique<State>(this)) {
    updateCapabilities(false, false, false, false, false);
}
AppleMediaControls::~AppleMediaControls() = default;
void AppleMediaControls::updatePlaybackState(PlaybackState state) {
    d->state = state;
    d->publish();
}
void AppleMediaControls::updateTrack(const SongItem& song, int64_t duration, const QString&) {
    d->lastPosition = 0;
    d->track = [NSMutableDictionary dictionary];
    d->track[MPMediaItemPropertyTitle] = text(song.nameQ());
    d->track[MPMediaItemPropertyArtist] = text(song.artistDisplay());
    d->track[MPMediaItemPropertyAlbumTitle] = text(song.albumDisplay());
    updateDurationMs(duration);
}
void AppleMediaControls::clearTrack() {
    d->track = nil;
    d->info.nowPlayingInfo = nil;
}
void AppleMediaControls::updateDurationMs(int64_t duration) {
    if (duration > 0) d->track[MPMediaItemPropertyPlaybackDuration] = @(duration / 1000.0);
    else [d->track removeObjectForKey:MPMediaItemPropertyPlaybackDuration];
    d->publish();
}
void AppleMediaControls::updatePositionMs(int64_t position) {
    d->lastPosition = std::max<int64_t>(0, position);
    // The system clock interpolates between updates.
    if (std::abs(d->lastPosition - d->publishedPosition) >= 5000) d->publish();
}
void AppleMediaControls::notifySeeked(int64_t position) {
    d->lastPosition = std::max<int64_t>(0, position);
    d->publish();
}
void AppleMediaControls::updateCapabilities(bool next, bool previous, bool play, bool pause, bool seek) {
    d->center.nextTrackCommand.enabled = next;
    d->center.previousTrackCommand.enabled = previous;
    d->center.playCommand.enabled = play;
    d->center.pauseCommand.enabled = pause;
    d->center.togglePlayPauseCommand.enabled = play || pause;
    d->center.stopCommand.enabled = play || pause;
    d->center.changePlaybackPositionCommand.enabled = seek;
}
void AppleMediaControls::updateRate(double rate) {
    d->rate = rate;
    d->publish();
}

} // namespace arris
