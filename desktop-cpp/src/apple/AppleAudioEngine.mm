#include "AppleAudioEngine.hpp"
#include "AppleMediaSource.hpp"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#if defined(Q_OS_IOS)
#import <AVFAudio/AVFAudio.h>
#endif

#include <QDir>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace arris {
namespace {

int64_t milliseconds(CMTime time) {
    const auto seconds = CMTimeGetSeconds(time);
    if (!std::isfinite(seconds) || seconds <= 0 || seconds >= static_cast<double>(INT64_MAX / 1000)) return 0;
    return std::llround(seconds * 1000);
}

AVPlayerItem* makeItem(const QUrl& url) {
    auto* address = [NSURL URLWithString:[NSString stringWithUTF8String:url.toEncoded().constData()]];
    return address ? [AVPlayerItem playerItemWithURL:address] : nil;
}

QString message(NSError* error) {
    if (!error) return QStringLiteral("当前媒体无法播放。");
    return QString::fromUtf8(error.localizedDescription.UTF8String);
}

} // namespace

struct AppleAudioEngine::State {
    AppleAudioEngine* owner;
    AVPlayer* player = [[AVPlayer alloc] init];
    AVPlayerItem* prepared = nil;
    id ended = nil;
    id failed = nil;
#ifdef Q_OS_IOS
    id interrupted = nil;
    id route = nil;
    bool active = false;
    bool resumeAfterInterruption = false;
#endif
    QTimer tick;
    QNetworkAccessManager network;
    QPointer<QNetworkReply> transfer;
    std::unique_ptr<QTemporaryFile> temporary;
    PlaybackState status = PlaybackState::Stopped;
    bool preloading = false;
    bool playRequested = false;
    bool waiting = false;
    bool started = false;
    int gain = 100;
    double speed = 1.0;
    int64_t position = 0;
    int64_t duration = 0;
    int64_t initialPosition = 0;

    explicit State(AppleAudioEngine* parent) : owner(parent) {
        tick.setInterval(200);
        QObject::connect(&tick, &QTimer::timeout, parent, [this] { poll(); });
        QPointer<AppleAudioEngine> guard(parent);
        auto* center = [NSNotificationCenter defaultCenter];
        auto* mainQueue = [NSOperationQueue mainQueue];
        ended = [center addObserverForName:AVPlayerItemDidPlayToEndTimeNotification
            object:nil queue:mainQueue usingBlock:^(NSNotification* note) {
                if (!guard || !guard->d || note.object != guard->d->player.currentItem) return;
                guard->d->finish();
            }];
        failed = [center addObserverForName:AVPlayerItemFailedToPlayToEndTimeNotification
            object:nil queue:mainQueue usingBlock:^(NSNotification* note) {
                if (!guard || !guard->d || note.object != guard->d->player.currentItem) return;
                guard->d->failure(message(guard->d->player.currentItem.error));
            }];
#ifdef Q_OS_IOS
        auto* session = [AVAudioSession sharedInstance];
        interrupted = [center addObserverForName:AVAudioSessionInterruptionNotification
            object:session queue:mainQueue usingBlock:^(NSNotification* note) {
                if (!guard || !guard->d) return;
                auto& s = *guard->d;
                const auto type = [note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
                if (type == AVAudioSessionInterruptionTypeBegan) {
                    const bool resume = s.playRequested;
                    s.active = false;
                    guard->pause();
                    s.resumeAfterInterruption = resume;
                } else if (s.resumeAfterInterruption) {
                    s.resumeAfterInterruption = false;
                    const auto options = [note.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue];
                    if (options & AVAudioSessionInterruptionOptionShouldResume) guard->resume();
                }
            }];
        route = [center addObserverForName:AVAudioSessionRouteChangeNotification
            object:session queue:mainQueue usingBlock:^(NSNotification* note) {
                const auto reason = [note.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue];
                if (guard && guard->d && reason == AVAudioSessionRouteChangeReasonOldDeviceUnavailable)
                    guard->pause();
            }];
#endif
    }

    ~State() {
        auto* center = [NSNotificationCenter defaultCenter];
        if (ended) [center removeObserver:ended];
        if (failed) [center removeObserver:failed];
#ifdef Q_OS_IOS
        if (interrupted) [center removeObserver:interrupted];
        if (route) [center removeObserver:route];
#endif
        discard();
        deactivate();
    }

    bool activate() {
#ifdef Q_OS_IOS
        if (active) return true;
        NSError* error = nil;
        auto* session = [AVAudioSession sharedInstance];
        if (![session setCategory:AVAudioSessionCategoryPlayback error:&error] ||
            ![session setActive:YES error:&error]) {
            failure(message(error));
            return false;
        }
        active = true;
#endif
        return true;
    }

    void deactivate() {
#ifdef Q_OS_IOS
        if (active) {
            [[AVAudioSession sharedInstance] setActive:NO
                withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nullptr];
        }
        active = false;
        resumeAfterInterruption = false;
#endif
    }

    void change(PlaybackState value) {
        if (status == value) return;
        status = value;
        emit owner->stateChanged(value);
    }

    void buffering(bool value) {
        if (waiting == value) return;
        waiting = value;
        emit owner->bufferingChanged(value);
    }

    void discard() {
        tick.stop();
        if (transfer) {
            transfer->disconnect(owner);
            transfer->abort();
            transfer->deleteLater();
            transfer = nullptr;
        }
        [player pause];
        [player replaceCurrentItemWithPlayerItem:nil];
        prepared = nil;
        temporary.reset();
        playRequested = started = false;
        position = duration = initialPosition = 0;
#ifdef Q_OS_IOS
        resumeAfterInterruption = false;
#endif
    }

    void failure(const QString& reason) {
        discard();
        deactivate();
        buffering(false);
        change(PlaybackState::Error);
        emit owner->errorOccurred(reason);
    }

    void start(AVPlayerItem* item) {
        // A failed AVPlayer cannot be reused, including on a manual retry.
        if (!player || player.status == AVPlayerStatusFailed) {
            player = [[AVPlayer alloc] init];
            player.volume = static_cast<float>(gain) / 100.0f;
        }
        if (!player || !item) {
            failure(QStringLiteral("无法打开此音频。"));
            return;
        }
        [player replaceCurrentItemWithPlayerItem:item];
        tick.start();
        poll();
    }

    void play() {
        if (!playRequested || !activate()) return;
        player.rate = static_cast<float>(speed);
    }

    void poll() {
        AVPlayerItem* item = player.currentItem;
        if (!item) return;
        if (player.status == AVPlayerStatusFailed || item.status == AVPlayerItemStatusFailed) {
            failure(message(item.error ?: player.error));
            return;
        }
        if (item.status != AVPlayerItemStatusReadyToPlay) return;
        const auto length = milliseconds(item.duration);
        if (duration != length) {
            duration = length;
            emit owner->durationChanged(duration);
        }
        if (!started) {
            started = true;
            if (initialPosition > 0) owner->seekMs(initialPosition);
            if (playRequested) play();
            if (item != player.currentItem) return;
        }
        const auto now = milliseconds(player.currentTime);
        if (now != position) {
            position = now;
            emit owner->positionChanged(now);
        }
        const bool stalled = playRequested &&
            player.timeControlStatus == AVPlayerTimeControlStatusWaitingToPlayAtSpecifiedRate;
        buffering(stalled);
        if (!playRequested) change(PlaybackState::Paused);
        else if (player.timeControlStatus == AVPlayerTimeControlStatusPlaying) change(PlaybackState::Playing);
    }

    void finish() {
        AVPlayerItem* next = prepared;
        if (next && next.status != AVPlayerItemStatusFailed && playRequested) {
            discard();
            playRequested = true;
            change(PlaybackState::Loading);
            emit owner->nextTrackStarted();
            if (playRequested && !player.currentItem && !transfer) start(next);
        } else {
            tick.stop();
            buffering(false);
            emit owner->trackFinished();
        }
    }

    void fetch(const QNetworkRequest& request) {
        const auto cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (cache.isEmpty() || !QDir().mkpath(cache)) {
            failure(QStringLiteral("无法创建音频缓存目录。"));
            return;
        }
        temporary = std::make_unique<QTemporaryFile>(cache + "/audio-XXXXXX." +
                                                      apple::mediaSuffix(request.url()));
        if (!temporary->open()) {
            failure(temporary->errorString());
            return;
        }
        auto* reply = network.get(request);
        transfer = reply;
        reply->setReadBufferSize(256 * 1024);
        const auto consume = [this, reply]() {
            const auto chunk = reply->readAll();
            if (chunk.size() > apple::maxTemporaryMediaBytes - temporary->pos()) return false;
            return temporary->write(chunk) == chunk.size();
        };
        QObject::connect(reply, &QNetworkReply::readyRead, owner, [this, reply, consume] {
            if (transfer == reply && !consume())
                failure(QStringLiteral("临时音频写入失败或大于 256 MB。"));
        });
        QObject::connect(reply, &QNetworkReply::finished, owner, [this, reply, consume] {
            reply->deleteLater();
            if (transfer != reply) return;
            transfer = nullptr;
            if (reply->error() != QNetworkReply::NoError) {
                failure(reply->errorString());
                return;
            }
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200 ||
                !consume() || temporary->pos() == 0 || !temporary->flush()) {
                failure(QStringLiteral("没有收到完整的音频文件。"));
                return;
            }
            temporary->close();
            start(makeItem(QUrl::fromLocalFile(temporary->fileName())));
        });
    }
};

AppleAudioEngine::AppleAudioEngine(QObject* parent)
    : IAudioEngine(parent), d(std::make_unique<State>(this)) {}
AppleAudioEngine::~AppleAudioEngine() = default;

void AppleAudioEngine::playMedia(const QString& uri, const HttpHeaders& headers, int64_t startPosMs) {
    d->discard();
    const auto url = apple::mediaUrl(uri);
    if (!url) {
        d->failure(QStringLiteral("无法读取本地文件或无效的播放地址。"));
        return;
    }
    d->initialPosition = std::max<int64_t>(startPosMs, 0);
    d->playRequested = true;
    d->change(PlaybackState::Loading);
    d->buffering(true);
    if (!url->isLocalFile() && !headers.empty()) {
        auto request = apple::mediaRequest(*url, headers);
        if (!request) d->failure(QStringLiteral("此音频需要不支持的请求头。"));
        else d->fetch(*request);
    } else {
        d->start(makeItem(*url));
    }
}

void AppleAudioEngine::setNextMedia(const QString& uri, const HttpHeaders& headers) {
    clearNextMedia();
    if (!d->preloading || !headers.empty()) return;
    if (const auto url = apple::mediaUrl(uri)) d->prepared = makeItem(*url);
}

void AppleAudioEngine::clearNextMedia() { d->prepared = nil; }
void AppleAudioEngine::pause() {
#ifdef Q_OS_IOS
    d->resumeAfterInterruption = false;
#endif
    if (!d->player.currentItem && !d->transfer) return;
    d->playRequested = false;
    [d->player pause];
    d->buffering(false);
    d->change(PlaybackState::Paused);
}
void AppleAudioEngine::resume() {
    if (!d->player.currentItem && !d->transfer) return;
    d->playRequested = true;
    d->change(PlaybackState::Loading);
    if (d->started) d->play();
}
void AppleAudioEngine::stop() {
    d->discard();
    d->deactivate();
    d->buffering(false);
    d->change(PlaybackState::Stopped);
}
void AppleAudioEngine::shutdown() { stop(); }
void AppleAudioEngine::seekMs(int64_t ms) {
    if (!d->started) {
        d->initialPosition = std::max<int64_t>(0, ms);
        return;
    }
    ms = std::max<int64_t>(0, d->duration > 0 ? std::min(d->duration, ms) : ms);
    [d->player seekToTime:CMTimeMake(ms, 1000)];
}
void AppleAudioEngine::setVolume(int percent) {
    d->gain = std::clamp(percent, 0, 100);
    d->player.volume = static_cast<float>(d->gain) / 100.0f;
}
int AppleAudioEngine::volume() const { return d->gain; }
void AppleAudioEngine::setSpeed(double speed) {
    if (!std::isfinite(speed)) return;
    d->speed = std::clamp(speed, 0.5, 2.0);
    if (d->started && d->playRequested) d->play();
}
double AppleAudioEngine::speed() const { return d->speed; }
void AppleAudioEngine::setEqualizer(bool enabled, const std::array<int, 10>&) {
    if (enabled) emit errorOccurred(QStringLiteral("Apple 预览版暂不支持均衡器。"));
}
PlaybackState AppleAudioEngine::state() const { return d->status; }
int64_t AppleAudioEngine::positionMs() const { return d->position; }
int64_t AppleAudioEngine::durationMs() const { return d->duration; }
void AppleAudioEngine::setGaplessEnabled(bool enabled) {
    d->preloading = enabled;
    if (!enabled) clearNextMedia();
}
void AppleAudioEngine::setDirectCnConnection(bool direct) {
    d->network.setProxy(QNetworkProxy(direct ? QNetworkProxy::NoProxy : QNetworkProxy::DefaultProxy));
}

} // namespace arris
