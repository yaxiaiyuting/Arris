#include "audio/PlaybackController.hpp"

#include "audio/MpvAudioEngine.hpp"
#include "core/CrossSourceMatcher.hpp"
#include "core/QualityLadder.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThreadPool>

#include <algorithm>
#include <cmath>
#include <mutex>

namespace arris {

struct PlaybackController::StateWriter {
    std::mutex mutex;
    uint64_t committed = 0;
    bool write(const QString& path, const QJsonObject& queueJson, int64_t posMs, uint64_t revision);
};

bool PlaybackController::StateWriter::write(const QString& path, const QJsonObject& queueJson,
                                            int64_t posMs, uint64_t revision) {
    std::lock_guard lock(mutex);
    // An older, large queue can finish serialization after the final exit save.
    if (revision < committed) return true;
    const QString dirPath = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dirPath)) {
        return false;
    }

    QJsonObject obj;
    obj[QStringLiteral("queue")] = queueJson;
    obj[QStringLiteral("positionMs")] = static_cast<qint64>(std::max<int64_t>(0, posMs));
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    if (f.write(bytes) != bytes.size()) {
        f.cancelWriting();
        return false;
    }
    if (!f.commit()) return false;
    committed = revision;
    return true;
}

PlaybackController::PlaybackController(IAudioEngine* audio,
                                       ProviderManager* providers,
                                       OfflineAudioCache* offlineCache,
                                       SettingsStore* settings,
                                       StatsTracker* stats,
                                       SavedSongsStore* savedSongs,
                                       TogetherClient* together,
                                       MediaControls* mediaControls,
                                       QObject* parent,
                                       QString stateFilePath)
    : QObject(parent),
      m_audio(audio),
      m_providers(providers),
      m_offlineCache(offlineCache),
      m_settings(settings),
      m_stats(stats),
      m_savedSongs(savedSongs),
      m_together(together),
      m_mediaControls(mediaControls),
      m_stateFilePath(std::move(stateFilePath)),
      m_writer(std::make_shared<StateWriter>()) {
    m_monoClock.start();
    if (m_audio) {
        if (m_settings) {
            m_audio->setVolume(m_settings->settings().volume);
            m_audio->setEqualizer(m_settings->settings().eqEnabled, m_settings->settings().eqGainsMb);
            syncAudioSettings();
            connect(m_settings, &SettingsStore::settingsChanged, this, [this]() {
                syncAudioSettings();
            });
        }

        connect(m_audio, &IAudioEngine::stateChanged, this, [this](PlaybackState st) {
            if (st == PlaybackState::Playing) {
                m_consecutiveAutoSkips = 0;
                if (!m_statsTimer.isActive()) {
                    m_statsTimer.start();
                }
                if (m_pendingInitialFollowAlign && m_together && m_together->isInRoom() && !m_together->isHost()) {
                    m_pendingInitialFollowAlign = false;
                    if (!m_latestFollowPlaying) {
                        resetTogetherPlaybackSpeed();
                        pause();
                    } else {
                        applyTogetherDriftCorrection(liveFollowTargetPosMs(), /*hostJumped=*/false);
                    }
                }
            } else {
                m_statsTimer.stop();
            }

            emit playbackStateChanged(st);
            if (m_mediaControls) m_mediaControls->updatePlaybackState(st);
            if (!m_suppressHostStopBroadcast) {
                syncTogetherHost(true);
            }
            if (st == PlaybackState::Paused || st == PlaybackState::Stopped || st == PlaybackState::Error) {
                if (m_stats) {
                    if (const auto s = currentSong()) {
                        m_stats->recordSample(*s, false, positionMs(), durationMs());
                    }
                    m_stats->save();
                }
            }
        });

        connect(m_audio, &IAudioEngine::positionChanged, this, [this](qint64 posMs) {
            if (posMs > 0) {
                m_restoredPosMs = 0;
            }
            emit positionChanged(posMs, durationMs());
            updateActiveLyricLine(posMs);
            if (m_mediaControls) m_mediaControls->updatePositionMs(posMs);
        });

        connect(m_audio, &IAudioEngine::durationChanged, this, [this](qint64 durMs) {
            emit positionChanged(positionMs(), durMs);
            if (m_mediaControls) m_mediaControls->updateDurationMs(durMs);
        });

        connect(m_audio, &IAudioEngine::bufferingChanged, this, [this](bool buffering) {
            m_audioBuffering = buffering;
            emit bufferingChanged(buffering);
        });

        connect(m_audio, &IAudioEngine::trackFinished, this, [this]() {
            if (m_stats) {
                if (const auto s = currentSong()) {
                    const int64_t dur = durationMs();
                    const int64_t pos = positionMs();
                    const int64_t finalPos = (dur > 0 && dur - pos <= 1500) ? dur : pos;
                    m_stats->recordSample(*s, true, finalPos, dur);
                }
                m_stats->closeCurrentSession();
            }
            next(true);
        });

        connect(m_audio, &IAudioEngine::nextTrackStarted, this, [this]() {
            if (m_stats) {
                if (const auto s = currentSong()) {
                    const int64_t dur = durationMs();
                    const int64_t pos = positionMs();
                    const int64_t finalPos = (dur > 0 && dur - pos <= 1500) ? dur : pos;
                    m_stats->recordSample(*s, true, finalPos, dur);
                }
                m_stats->closeCurrentSession();
            }
            const int nxt = m_queue.advanceNext(true);
            if (nxt >= 0) {
                const auto song = currentSong();
                m_restoredPosMs = 0;

                // Reset lyrics immediately so previous song lyrics never linger.
                m_lyrics = {};
                m_lyricStarts.clear();
                m_activeLyricLine.clear();
                emit lyricsChanged(m_lyrics);
                emit activeLyricLineChanged({});

                // Promote preloaded URL metadata.
                if (m_preloadedUrl.ok) {
                    m_currentUrl = std::move(m_preloadedUrl);
                    m_preloadedUrl = {};
                    emit urlInfoChanged(m_currentUrl);
                } else {
                    m_currentUrl = {};
                    m_preloadedUrl = {};
                }

                emit currentIndexChanged(m_queue.currentIndex());
                emit currentSongChanged(song);

                if (song && m_providers) {
                    QPointer<PlaybackController> self(this);
                    const uint64_t gen = ++m_resolveGen;
                    m_providers->fetchLyrics(*song, [self, gen](const LyricBundle& b, const QString&) {
                        if (!self || gen != self->m_resolveGen) return;
                        self->m_lyrics = b;
                        self->m_lyricStarts = LyricClock::lineStarts(b.lines, true);
                        emit self->lyricsChanged(b);
                        self->updateActiveLyricLine(self->positionMs());
                    });
                }
                if (song && m_mediaControls) {
                    m_mediaControls->updateTrack(*song, song->durationMs.value_or(0), song->coverUrl());
                }
                updateMediaCapabilities();
                preloadNextTrack();
                saveStateDebounced();
                syncTogetherHost(true);
            }
        });

        connect(m_audio, &IAudioEngine::errorOccurred, this, [this](const QString& msg) {
            emit statusMessage(msg, true);
        });
    }

    if (m_together) {
        connect(m_together, &TogetherClient::snapshotReceived, this, [this](const TogetherSnapshot& snap) {
            if (m_together->isInRoom() && !m_together->isHost()) {
                applyTogetherSnapshot(snap);
            }
        });
        connect(m_together, &TogetherClient::sessionChanged, this,
                [this](bool inRoom, bool isHost, const QString& roomId) {
                    onTogetherSessionChanged(inRoom, isHost, roomId);
                });
        connect(m_together, &TogetherClient::memberJoined, this, [this](const QString&) {
            if (m_together->isInRoom() && m_together->isHost()) {
                syncTogetherHost(true);
            }
        });
    }

    m_statsTimer.setInterval(500);
    connect(&m_statsTimer, &QTimer::timeout, this, [this]() {
        if (!m_stats) return;
        if (playbackState() != PlaybackState::Playing) {
            m_statsTimer.stop();
            return;
        }
        if (const auto s = currentSong()) {
            m_stats->recordSample(*s, true, positionMs(), durationMs());
        }
    });

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1200);
    connect(&m_saveTimer, &QTimer::timeout, this, [this]() { runDebouncedSave(); });

    connect(&m_hostTimer, &QTimer::timeout, this, [this]() { syncTogetherHost(false); });

    wireMediaControls();
}

PlaybackController::~PlaybackController() {
    m_statsTimer.stop();
    m_saveTimer.stop();
    m_hostTimer.stop();
    const int64_t pos = positionMs();
    if (m_stateDirty || (!m_queue.empty() && pos != m_lastSavedPosMs)) {
        savePlaybackState();
    }
    if (m_stats) {
        m_stats->closeCurrentSession();
        m_stats->save();
    }
}

void PlaybackController::syncAudioSettings() {
    if (!m_settings) return;
    if (auto* mpv = qobject_cast<MpvAudioEngine*>(m_audio)) {
        mpv->setGaplessEnabled(m_settings->settings().gaplessEnabled);
        mpv->setDirectCnConnection(m_settings->settings().bypassProxyForCnMusic);
    }
}

void PlaybackController::wireMediaControls() {
    if (!m_mediaControls) return;
    connect(m_mediaControls, &MediaControls::playRequested, this, &PlaybackController::play);
    connect(m_mediaControls, &MediaControls::pauseRequested, this, &PlaybackController::pause);
    connect(m_mediaControls, &MediaControls::playPauseRequested, this, &PlaybackController::togglePlayPause);
    connect(m_mediaControls, &MediaControls::stopRequested, this, &PlaybackController::stop);
    connect(m_mediaControls, &MediaControls::nextRequested, this, [this]() { next(false); });
    connect(m_mediaControls, &MediaControls::previousRequested, this, &PlaybackController::previous);
    connect(m_mediaControls, &MediaControls::seekOffsetUsRequested, this, [this](qlonglong offsetUs) {
        seekMs(std::max<int64_t>(0, positionMs() + offsetUs / 1000));
    });
    connect(m_mediaControls, &MediaControls::setPositionUsRequested, this, [this](qlonglong posUs) {
        seekMs(std::max<int64_t>(0, posUs / 1000));
    });
    connect(m_mediaControls, &MediaControls::volumeRequested, this, [this](double vol01) {
        setVolume(static_cast<int>(std::lround(std::clamp(vol01, 0.0, 1.0) * 100.0)));
    });
    connect(m_mediaControls, &MediaControls::rateRequested, this, [this](double rate) {
        if (m_audio) {
            m_audio->setSpeed(rate);
            if (m_mediaControls) m_mediaControls->updateRate(m_audio->speed());
        }
    });
    connect(m_mediaControls, &MediaControls::shuffleRequested, this, [this](bool shuffle) {
        if (shuffle) {
            setQueueMode(QueueMode::Shuffle);
        } else if (m_queue.mode() == QueueMode::Shuffle) {
            setQueueMode(QueueMode::Cycle);
        } else {
            m_mediaControls->updateQueueMode(m_queue.mode());
        }
    });
    connect(m_mediaControls, &MediaControls::loopStatusRequested, this, [this](const QString& status) {
        if (status == QLatin1String("Track")) {
            setQueueMode(QueueMode::Single);
        } else if (status == QLatin1String("Playlist")) {
            setQueueMode(QueueMode::Cycle);
        } else if (status == QLatin1String("None")) {
            setQueueMode(QueueMode::Line);
        }
    });
    m_mediaControls->updateQueueMode(m_queue.mode());
    if (m_settings) m_mediaControls->updateVolume(m_settings->settings().volume);
    updateMediaCapabilities();
}

void PlaybackController::updateMediaCapabilities() {
    if (!m_mediaControls) return;
    const bool hasTrack = currentSong().has_value();
    const bool canNext = m_queue.nextIndex(false) >= 0 ||
                         (m_queue.mode() == QueueMode::Infinity && hasTrack);
    const bool canPrev = m_queue.size() > 1;
    m_mediaControls->updateCapabilities(canNext, canPrev, hasTrack, hasTrack, hasTrack);
}

std::optional<SongItem> PlaybackController::currentSong() const {
    const SongItem* s = m_queue.currentSong();
    return s ? std::optional<SongItem>(*s) : std::nullopt;
}

PlaybackState PlaybackController::playbackState() const {
    if (m_demoPosMs >= 0) return PlaybackState::Playing;
    return m_audio ? m_audio->state() : PlaybackState::Stopped;
}

int64_t PlaybackController::positionMs() const {
    if (m_demoPosMs >= 0) return m_demoPosMs;
    if (m_audio && m_audio->state() != PlaybackState::Stopped) {
        return m_audio->positionMs();
    }
    if (m_restoredPosMs > 0) return m_restoredPosMs;
    return m_audio ? m_audio->positionMs() : 0;
}

int64_t PlaybackController::durationMs() const {
    if (m_demoDurMs >= 0) return m_demoDurMs;
    if (m_audio && m_audio->durationMs() > 0) return m_audio->durationMs();
    if (const auto s = currentSong(); s && s->durationMs) return *s->durationMs;
    return 0;
}

QString PlaybackController::currentLyricLine() const { return m_activeLyricLine; }

void PlaybackController::playSong(const SongItem& song) {
    resetTogetherPlaybackSpeed();
    m_demoPosMs = -1;
    m_demoDurMs = -1;
    m_restoredPosMs = 0;
    m_consecutiveAutoSkips = 0;
    ++m_infinityGen;
    m_extendingInfinity = false;
    if (m_stats) m_stats->closeCurrentSession();
    const auto res = m_queue.playSongItem(song);
    if (res.queueChanged) {
        emit queueChanged();
    }
    emit currentIndexChanged(m_queue.currentIndex());
    updateMediaCapabilities();
    startCurrentTrack(0, true);
}

void PlaybackController::playList(const std::vector<SongItem>& songs, int startIndex, bool enterFm) {
    if (songs.empty()) return;
    resetTogetherPlaybackSpeed();
    m_demoPosMs = -1;
    m_demoDurMs = -1;
    m_restoredPosMs = 0;
    m_consecutiveAutoSkips = 0;
    ++m_infinityGen;
    m_extendingInfinity = false;
    if (m_stats) m_stats->closeCurrentSession();
    const QueueMode prevMode = m_queue.mode();
    m_queue.replaceQueueAndPlay(songs,
                                std::clamp(startIndex, 0, static_cast<int>(songs.size()) - 1),
                                enterFm);
    if (m_queue.mode() != prevMode) {
        if (m_mediaControls) m_mediaControls->updateQueueMode(m_queue.mode());
        emit queueModeChanged(m_queue.mode());
    }
    emit queueChanged();
    emit currentIndexChanged(m_queue.currentIndex());
    updateMediaCapabilities();
    startCurrentTrack(0, true);
}

void PlaybackController::playIndex(int index) {
    if (index < 0 || index >= m_queue.size()) return;
    resetTogetherPlaybackSpeed();
    m_demoPosMs = -1;
    m_demoDurMs = -1;
    m_restoredPosMs = 0;
    m_consecutiveAutoSkips = 0;
    if (m_stats) m_stats->closeCurrentSession();
    m_queue.setCurrentIndex(index);
    emit currentIndexChanged(m_queue.currentIndex());
    updateMediaCapabilities();
    startCurrentTrack(0, true);
}

void PlaybackController::insertNext(const SongItem& song) {
    const auto res = m_queue.insertNext(song);
    if (res.queueChanged()) {
        emit queueChanged();
        emit currentIndexChanged(m_queue.currentIndex());
        updateMediaCapabilities();
    }
    if (res.outcome == InsertOutcome::StartFresh) {
        m_consecutiveAutoSkips = 0;
        startCurrentTrack(0, true);
    } else if (res.outcome == InsertOutcome::Inserted || res.outcome == InsertOutcome::MovedToNext) {
        preloadNextTrack();
        emit statusMessage(QStringLiteral("已添加到下一首播放：%1").arg(song.nameQ()));
        saveStateDebounced();
    }
}

void PlaybackController::appendToQueue(const SongItem& song) {
    const bool wasEmpty = m_queue.empty();
    const int added = m_queue.appendToQueue(song);
    if (added <= 0) {
        return;
    }
    emit queueChanged();
    updateMediaCapabilities();
    if (wasEmpty) {
        m_consecutiveAutoSkips = 0;
        emit currentIndexChanged(m_queue.currentIndex());
        startCurrentTrack(0, true);
    } else {
        preloadNextTrack();
        emit statusMessage(QStringLiteral("已加入播放队列：%1").arg(song.nameQ()));
        saveStateDebounced();
    }
}

int PlaybackController::appendAllToQueue(const std::vector<SongItem>& songs) {
    if (songs.empty()) return 0;
    const bool wasEmpty = m_queue.empty();
    const int added = m_queue.appendAllToQueue(songs);
    if (added <= 0) {
        return 0;
    }
    emit queueChanged();
    updateMediaCapabilities();
    if (wasEmpty) {
        m_consecutiveAutoSkips = 0;
        emit currentIndexChanged(m_queue.currentIndex());
        startCurrentTrack(0, true);
    } else {
        preloadNextTrack();
        saveStateDebounced();
    }
    return added;
}

void PlaybackController::removeFromQueue(int index) {
    const bool removedCurrent = (index == m_queue.currentIndex());
    if (!m_queue.removeAt(index)) {
        return;
    }
    emit queueChanged();
    emit currentIndexChanged(m_queue.currentIndex());
    updateMediaCapabilities();
    if (removedCurrent) {
        if (m_queue.currentSong()) {
            m_consecutiveAutoSkips = 0;
            startCurrentTrack(0, true);
        } else {
            stop();
            if (m_mediaControls) m_mediaControls->clearTrack();
            emit currentSongChanged(std::nullopt);
        }
    } else {
        preloadNextTrack();
    }
    saveStateDebounced();
}

void PlaybackController::moveInQueue(int fromIndex, int toIndex) {
    if (m_queue.reorderByIndices(fromIndex, toIndex)) {
        emit queueChanged();
        emit currentIndexChanged(m_queue.currentIndex());
        updateMediaCapabilities();
        preloadNextTrack();
        saveStateDebounced();
    }
}

void PlaybackController::clearQueue() {
    resetTogetherPlaybackSpeed();
    m_resolvingTrack = false;
    m_pendingHostSeek = false;
    ++m_resolveGen;
    ++m_preloadGen;
    ++m_infinityGen;
    m_extendingInfinity = false;
    m_consecutiveAutoSkips = 0;
    m_restoredPosMs = 0;
    m_pendingHostSeek = false;
    m_preloadedUrl = {};
    m_currentUrl = {};
    m_queue.clear();
    stop();
    if (m_mediaControls) {
        m_mediaControls->clearTrack();
    }
    updateMediaCapabilities();
    m_lyrics = {};
    m_lyricStarts.clear();
    m_activeLyricLine.clear();
    emit lyricsChanged(m_lyrics);
    emit activeLyricLineChanged({});
    emit currentIndexChanged(-1);
    emit currentSongChanged(std::nullopt);
    emit queueChanged();
    saveStateDebounced();
}

void PlaybackController::togglePlayPause() {
    const auto st = playbackState();
    if (st == PlaybackState::Playing || st == PlaybackState::Loading) {
        pause();
    } else if (st == PlaybackState::Paused) {
        play();
    } else if (currentSong()) {
        m_consecutiveAutoSkips = 0;
        startCurrentTrack(positionMs(), true);
    }
}

void PlaybackController::play() {
    if (m_resolvingTrack) {
        m_resolvingAutoPlay = true;
    }
    if (!m_audio) return;
    const auto st = m_audio->state();
    if (st == PlaybackState::Playing || st == PlaybackState::Loading) {
        return;
    }
    m_consecutiveAutoSkips = 0;
    if (st == PlaybackState::Paused) {
        m_audio->resume();
    } else if (currentSong()) {
        startCurrentTrack(positionMs(), true);
    }
}

void PlaybackController::pause() {
    if (m_resolvingTrack) {
        m_resolvingAutoPlay = false;
    }
    if (m_audio) m_audio->pause();
}

void PlaybackController::stop() {
    resetTogetherPlaybackSpeed();
    m_resolvingTrack = false;
    m_pendingHostSeek = false;
    ++m_resolveGen;
    ++m_preloadGen;
    m_preloadedUrl = {};
    m_restoredPosMs = 0;
    m_consecutiveAutoSkips = 0;
    if (m_audio) {
        m_audio->clearNextMedia();
        m_audio->stop();
    }
}

void PlaybackController::next(bool autoAdvance) {
    if (m_queue.empty()) return;
    resetTogetherPlaybackSpeed();
    if (!autoAdvance) {
        m_consecutiveAutoSkips = 0;
    }
    m_restoredPosMs = 0;
    if (m_stats) m_stats->closeCurrentSession();
    const int nxt = m_queue.advanceNext(autoAdvance);
    if (nxt < 0) {
        if (m_queue.mode() == QueueMode::Infinity) {
            extendInfinityQueue();
            return;
        }
        if (m_queue.mode() == QueueMode::Line) {
            m_queue.wrapCursorToStart();
            stop();
            emit currentIndexChanged(m_queue.currentIndex());
            emit currentSongChanged(currentSong());
            updateMediaCapabilities();
            saveStateDebounced();
            return;
        }
        return;
    }
    emit currentIndexChanged(m_queue.currentIndex());
    updateMediaCapabilities();
    startCurrentTrack(0, true);
}

void PlaybackController::previous() {
    if (m_queue.empty()) return;
    resetTogetherPlaybackSpeed();
    m_consecutiveAutoSkips = 0;
    if (positionMs() > 3500) {
        seekMs(0);
        return;
    }
    m_restoredPosMs = 0;
    if (m_stats) m_stats->closeCurrentSession();
    const int prev = m_queue.movePrevious();
    if (prev >= 0) {
        emit currentIndexChanged(m_queue.currentIndex());
        updateMediaCapabilities();
        startCurrentTrack(0, true);
    }
}

void PlaybackController::seekMs(int64_t posMs) {
    const int64_t clampedPos = std::max<int64_t>(0, posMs);
    m_restoredPosMs = 0;
    m_pendingHostSeek = true;
    m_pendingHostSeekTargetMs = clampedPos;
    m_pendingHostSeekMonoMs = m_monoClock.elapsed();
    if (m_audio) {
        m_audio->seekMs(clampedPos);
        if (m_mediaControls) m_mediaControls->notifySeeked(clampedPos);
        updateActiveLyricLine(clampedPos);
        syncTogetherHost(true, clampedPos);
    }
}

void PlaybackController::setVolume(int percent) {
    const int clamped = std::clamp(percent, 0, 100);
    if (m_audio) m_audio->setVolume(clamped);
    if (m_mediaControls) m_mediaControls->updateVolume(clamped);
    if (m_settings) {
        auto s = m_settings->settings();
        if (s.volume != clamped) {
            s.volume = clamped;
            m_settings->setSettings(s, /*immediateSave=*/false);
        }
    }
}

void PlaybackController::setQuality(const QString& level) {
    if (m_settings) {
        auto s = m_settings->settings();
        s.quality = level;
        m_settings->setSettings(s);
    }
    if (m_providers) m_providers->clearUrlCache();
    const auto st = playbackState();
    if (currentSong() && st != PlaybackState::Stopped && st != PlaybackState::Error) {
        startCurrentTrack(positionMs(), st == PlaybackState::Playing || st == PlaybackState::Loading);
    }
}

void PlaybackController::cycleQueueMode() {
    ++m_infinityGen;
    m_extendingInfinity = false;
    m_queue.cycleMode();
    if (m_mediaControls) m_mediaControls->updateQueueMode(m_queue.mode());
    emit queueModeChanged(m_queue.mode());
    updateMediaCapabilities();
    emit statusMessage(QStringLiteral("播放模式：%1").arg(modeDisplayName(m_queue.mode())));
    preloadNextTrack();
    saveStateDebounced();
}

void PlaybackController::setQueueMode(QueueMode mode) {
    if (mode != QueueMode::Infinity) {
        ++m_infinityGen;
        m_extendingInfinity = false;
    }
    const bool changed = (m_queue.mode() != mode);
    m_queue.setMode(mode);
    if (m_mediaControls) m_mediaControls->updateQueueMode(mode);
    if (changed) {
        emit queueModeChanged(mode);
    }
    updateMediaCapabilities();
    preloadNextTrack();
    saveStateDebounced();
}

void PlaybackController::applyEqualizer(bool enabled, const QString& presetName, const EqualizerModel::GainsArray& gainsMb) {
    if (m_audio) m_audio->setEqualizer(enabled, gainsMb);
    if (m_settings) {
        auto s = m_settings->settings();
        s.eqEnabled = enabled;
        s.eqPresetName = presetName;
        s.eqGainsMb = gainsMb;
        m_settings->setSettings(s, /*immediateSave=*/false);
    }
}

bool PlaybackController::isOfflineHitAcceptable(const CachedAudioHit& hit, const QString& requestedQuality) const {
    if (!m_providers) return true;
    const int reqIdx = QualityLadder::indexForQuality(requestedQuality.toStdString());
    const int hitIdx = QualityLadder::indexForQuality(hit.metadata.level.toStdString());
    if (reqIdx >= 0 && hitIdx >= 0 && hitIdx < reqIdx) {
        return false;
    }
    return true;
}

void PlaybackController::scheduleAutoSkip(uint64_t expectedGen) {
    if (m_queue.size() <= 1) {
        return;
    }
    const int maxSkips = std::min(m_queue.size(), 8);
    if (m_consecutiveAutoSkips >= maxSkips) {
        emit statusMessage(QStringLiteral("连续多首歌曲无法播放，已停止自动跳过"), true);
        return;
    }
    ++m_consecutiveAutoSkips;
    // Never pass autoAdvance=true in Single mode, which would re-select the exact same broken track.
    const bool autoAdv = (m_queue.mode() != QueueMode::Single);
    QPointer<PlaybackController> self(this);
    QTimer::singleShot(0, this, [self, expectedGen, autoAdv]() {
        if (!self || expectedGen != self->m_resolveGen) return;
        self->next(autoAdv);
    });
}

void PlaybackController::startCurrentTrack(int64_t startPosMs,
                                           bool autoPlay,
                                           uint64_t togetherFollowGen,
                                           std::optional<TogetherTrack> togetherFallbackTrack) {
    const auto songOpt = currentSong();
    if (!songOpt) return;
    const SongItem song = *songOpt;

    m_restoredPosMs = 0;
    m_pendingHostSeek = false;
    m_preloadedUrl = {};
    const uint64_t gen = ++m_resolveGen;
    ++m_preloadGen;

    if (m_audio) {
        m_audio->clearNextMedia();
    }

    emit currentSongChanged(songOpt);
    if (m_mediaControls) {
        m_mediaControls->updateTrack(song, song.durationMs.value_or(0), song.coverUrl());
    }
    updateMediaCapabilities();

    // Immediately notify room members that the host switched tracks (even before URL resolves).
    if (m_together && m_together->isInRoom() && m_together->isHost()) {
        syncTogetherHost(true, startPosMs, autoPlay);
    }

    m_lyrics = {};
    m_lyricStarts.clear();
    m_activeLyricLine.clear();
    emit lyricsChanged(m_lyrics);
    emit activeLyricLineChanged({});

    const QString quality = m_settings ? m_settings->settings().quality : QStringLiteral("lossless");
    const bool allowTrial = m_settings ? m_settings->settings().vipTrialPlayback : true;

    QPointer<PlaybackController> self(this);

    // Fetch lyrics in parallel
    if (m_providers) {
        m_providers->fetchLyrics(song, [self, gen](const LyricBundle& b, const QString&) {
            if (!self || gen != self->m_resolveGen) return;
            self->m_lyrics = b;
            self->m_lyricStarts = LyricClock::lineStarts(b.lines, true);
            emit self->lyricsChanged(b);
            self->updateActiveLyricLine(self->positionMs());
        });
    }

    // Check offline cache first (skip lower-quality cached file if user requested a higher tier)
    if (m_offlineCache) {
        if (auto hit = m_offlineCache->findCachedPath(song, quality.toStdString(), allowTrial);
            hit && isOfflineHitAcceptable(*hit, quality)) {
            SongUrlResult cachedRes;
            cachedRes.ok = true;
            cachedRes.url = hit->localPath.toStdString();
            cachedRes.requestedLevel = quality.toStdString();
            cachedRes.actualLevel = hit->metadata.level.toStdString();
            cachedRes.br = hit->metadata.brBps;
            cachedRes.type = hit->metadata.ext.toStdString();
            cachedRes.isTrial = hit->metadata.isTrial;
            m_resolvingTrack = false;
            m_currentUrl = cachedRes;
            emit urlInfoChanged(cachedRes);
            const int64_t effectiveStart =
                (togetherFollowGen != 0 && togetherFollowGen == m_togetherFollowGen)
                    ? liveFollowTargetPosMs()
                    : startPosMs;
            const bool effectivePlay =
                (togetherFollowGen != 0 && togetherFollowGen == m_togetherFollowGen)
                    ? m_latestFollowPlaying
                    : autoPlay;
            if (m_audio) {
                m_audio->playMedia(hit->localPath, {}, effectiveStart);
                if (!effectivePlay) m_audio->pause();
            }
            preloadNextTrack();
            saveStateDebounced();
            syncTogetherHost(true, effectiveStart, effectivePlay);
            return;
        }
    }

    if (!m_providers) {
        m_resolvingTrack = false;
        return;
    }

    // Track logical resolve state so Host does not broadcast a fake playing=false snapshot
    // while asynchronously resolving a remote URL.
    m_resolvingTrack = true;
    m_resolvingAutoPlay = autoPlay;
    m_resolvingStartPosMs = startPosMs;

    // Stop previous track cleanly while resolving the new track asynchronously,
    // without broadcasting a spurious playing=false snapshot to Listen Together members.
    if (m_audio && song.resolvedSource() != MusicSource::Local && m_audio->state() != PlaybackState::Stopped) {
        struct SuppressGuard {
            bool& flag;
            bool prev;
            explicit SuppressGuard(bool& f) : flag(f), prev(f) { flag = true; }
            ~SuppressGuard() { flag = prev; }
        } guard(m_suppressHostStopBroadcast);
        m_audio->stop();
    }

    m_providers->resolvePlayUrl(
        song, quality,
        [self, gen, song, startPosMs, autoPlay, allowTrial,
         togetherFollowGen, togetherFallbackTrack = std::move(togetherFallbackTrack)](const SongUrlResult& res) {
            if (!self || gen != self->m_resolveGen) return;
            self->m_resolvingTrack = false;
            self->m_currentUrl = res;
            emit self->urlInfoChanged(res);

            if (!res.ok) {
                if (togetherFollowGen != 0 &&
                    togetherFollowGen == self->m_togetherFollowGen &&
                    togetherFallbackTrack.has_value() &&
                    self->m_together && self->m_together->isInRoom() && !self->m_together->isHost()) {
                    self->searchFallbackTogetherTrack(togetherFollowGen, *togetherFallbackTrack);
                    return;
                }
                QString msg = QString::fromStdString(res.errorMessage);
                if (msg.isEmpty()) msg = resolveFailureLabel(res.failure);
                if (suggestsOtherSource(res.failure)) {
                    if (const auto other = otherCrossSource(song.resolvedSource())) {
                        msg += QStringLiteral(" · 可尝试在 %1 搜索此曲").arg(sourceDisplayName(*other));
                    }
                }
                emit self->statusMessage(msg, true);
                if (allowsAutoSkip(res.failure) && self->m_queue.size() > 1) {
                    self->scheduleAutoSkip(gen);
                }
                return;
            }

            if (res.isTrial && !allowTrial) {
                emit self->statusMessage(QStringLiteral("已跳过试听曲目：%1").arg(song.nameQ()));
                if (self->m_queue.size() > 1) {
                    self->scheduleAutoSkip(gen);
                }
                return;
            }

            if (res.unblockedFrom.has_value()) {
                emit self->statusMessage(
                    QStringLiteral("已通过 %1 跨源播放").arg(sourceFriendlyName(*res.unblockedFrom)));
            } else if (res.isTrial) {
                emit self->statusMessage(QStringLiteral("正在试听（VIP 曲目片段）"));
            }

            const int64_t effectiveStart =
                (togetherFollowGen != 0 && togetherFollowGen == self->m_togetherFollowGen)
                    ? self->liveFollowTargetPosMs()
                    : startPosMs;
            const bool effectivePlay =
                (togetherFollowGen != 0 && togetherFollowGen == self->m_togetherFollowGen)
                    ? self->m_latestFollowPlaying
                    : self->m_resolvingAutoPlay;

            if (self->m_audio) {
                self->m_audio->playMedia(QString::fromStdString(res.url), res.httpHeaders, effectiveStart);
                if (!effectivePlay) self->m_audio->pause();
            }
            self->preloadNextTrack();
            self->saveStateDebounced();
            self->syncTogetherHost(true, effectiveStart, effectivePlay);
        });
}

void PlaybackController::preloadNextTrack() {
    m_preloadedUrl = {};
    if (!m_audio || !m_providers || !m_settings || !m_settings->settings().gaplessEnabled) {
        if (m_audio) m_audio->clearNextMedia();
        return;
    }

    if (m_queue.mode() == QueueMode::Shuffle && m_queue.peekNextIndex(true) < 0) {
        m_queue.preparePendingShuffleRound();
    }

    const int nxtIdx = m_queue.peekNextIndex(true);
    if (nxtIdx < 0 || nxtIdx >= m_queue.size()) {
        m_audio->clearNextMedia();
        return;
    }

    const SongItem nextSong = m_queue.songs()[static_cast<size_t>(nxtIdx)];
    const QString quality = m_settings->settings().quality;
    const bool allowTrial = m_settings->settings().vipTrialPlayback;
    const uint64_t pgen = ++m_preloadGen;

    if (m_offlineCache) {
        if (auto hit = m_offlineCache->findCachedPath(nextSong, quality.toStdString(), allowTrial);
            hit && isOfflineHitAcceptable(*hit, quality)) {
            SongUrlResult cachedRes;
            cachedRes.ok = true;
            cachedRes.url = hit->localPath.toStdString();
            cachedRes.requestedLevel = quality.toStdString();
            cachedRes.actualLevel = hit->metadata.level.toStdString();
            cachedRes.br = hit->metadata.brBps;
            cachedRes.type = hit->metadata.ext.toStdString();
            cachedRes.isTrial = hit->metadata.isTrial;
            m_preloadedUrl = std::move(cachedRes);
            m_audio->setNextMedia(hit->localPath, {});
            return;
        }
    }

    QPointer<PlaybackController> self(this);
    m_providers->resolvePlayUrl(nextSong, quality, [self, pgen](const SongUrlResult& res) {
        if (!self || pgen != self->m_preloadGen || !self->m_audio) return;
        if (res.ok && !res.url.empty() && !res.isTrial) {
            self->m_preloadedUrl = res;
            self->m_audio->setNextMedia(QString::fromStdString(res.url), res.httpHeaders);
        }
    });
}

void PlaybackController::extendInfinityQueue() {
    if (m_extendingInfinity || !m_providers || m_queue.mode() != QueueMode::Infinity) return;
    const auto seed = currentSong();
    if (!seed) return;
    m_extendingInfinity = true;
    const uint64_t infGen = m_infinityGen;
    QPointer<PlaybackController> self(this);
    m_providers->fetchSimilarSongs(*seed, [self, infGen](const std::vector<SongItem>& more, const QString&) {
        if (!self) return;
        self->m_extendingInfinity = false;
        if (infGen != self->m_infinityGen || self->m_queue.mode() != QueueMode::Infinity) {
            return;
        }
        if (more.empty()) return;
        const int added = self->m_queue.appendAllToQueue(more);
        if (added > 0) {
            emit self->queueChanged();
            self->updateMediaCapabilities();
            self->saveStateDebounced();
            self->next(true);
        }
    });
}

void PlaybackController::updateActiveLyricLine(int64_t posMs) {
    if (m_lyrics.lines.empty() || m_lyricStarts.empty()) return;
    const int idx = LyricClock::currentLineIndex(posMs, m_lyricStarts);
    const QString line = (idx >= 0 && idx < static_cast<int>(m_lyrics.lines.size()))
                             ? QString::fromStdString(m_lyrics.lines[static_cast<size_t>(idx)].text)
                             : QString{};
    if (line != m_activeLyricLine) {
        m_activeLyricLine = line;
        emit activeLyricLineChanged(m_activeLyricLine);
    }
}

void PlaybackController::saveStateDebounced() {
    m_stateDirty = true;
    m_saveTimer.start();
}

void PlaybackController::runDebouncedSave() {
    if (!m_stateDirty) {
        return;
    }
    const int64_t pos = positionMs();
    m_stateDirty = false;
    m_lastSavedPosMs = pos;

    if (m_queue.size() > 200) {
        const QString path = stateFilePath();
        QueueEngine queueSnapshot = m_queue;
        const auto revision = ++m_saveRevision;
        QThreadPool::globalInstance()->start(
            [path, queueSnapshot = std::move(queueSnapshot), pos, writer = m_writer, revision]() {
                writer->write(path, queueSnapshot.toJson(), pos, revision);
            });
        return;
    }

    savePlaybackState();
}

QString PlaybackController::stateFilePath() const {
    if (!m_stateFilePath.isEmpty()) {
        return m_stateFilePath;
    }
    return SettingsStore::dataDir() + QStringLiteral("/playback_state.json");
}

void PlaybackController::savePlaybackState() const {
    const int64_t pos = positionMs();
    if (m_writer->write(stateFilePath(), m_queue.toJson(), pos, ++m_saveRevision)) {
        m_stateDirty = false;
        m_lastSavedPosMs = pos;
    }
}

void PlaybackController::saveAndStopForExit() {
    // An explicit Stop rewinds to zero. Closing the application should retain
    // the playhead, including a restored track which has not started yet.
    const auto resumeAt = positionMs();
    m_saveTimer.stop();
    stop();
    m_restoredPosMs = resumeAt;
    savePlaybackState();
}

void PlaybackController::restorePlaybackState() {
    QFile f(stateFilePath());
    if (!f.open(QIODevice::ReadOnly)) return;
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    const auto obj = doc.object();
    if (!m_queue.restoreFromJson(obj.value(QStringLiteral("queue")).toObject())) {
        return;
    }

    int64_t savedPos = std::max<int64_t>(0, obj.value(QStringLiteral("positionMs")).toInteger(0));
    const auto song = currentSong();
    const int64_t dur = durationMs();
    if (!song) {
        savedPos = 0;
    } else if (dur > 0 && savedPos > dur) {
        savedPos = 0;
    }
    m_restoredPosMs = savedPos;
    m_lastSavedPosMs = savedPos;
    m_stateDirty = false;

    if (m_mediaControls) {
        m_mediaControls->updateQueueMode(m_queue.mode());
        if (song) {
            m_mediaControls->updateTrack(*song, song->durationMs.value_or(0), song->coverUrl());
            m_mediaControls->updatePositionMs(savedPos);
        } else {
            m_mediaControls->clearTrack();
        }
    }
    updateMediaCapabilities();

    emit queueModeChanged(m_queue.mode());
    emit queueChanged();
    emit currentIndexChanged(m_queue.currentIndex());
    emit currentSongChanged(song);
    emit positionChanged(savedPos, dur);
}

void PlaybackController::setDemoState(const std::vector<SongItem>& songs,
                                      int index,
                                      const LyricBundle& lyrics,
                                      int64_t posMs,
                                      int64_t durMs) {
    m_queue.replaceQueueAndPlay(songs, index);
    m_lyrics = lyrics;
    m_lyricStarts = LyricClock::lineStarts(lyrics.lines, true);
    m_demoPosMs = posMs;
    m_demoDurMs = durMs;
    m_currentUrl.ok = true;
    m_currentUrl.actualLevel = "lossless";
    m_currentUrl.br = 1'120'000;
    m_currentUrl.type = "flac";
    updateActiveLyricLine(posMs);
    emit queueChanged();
    emit currentIndexChanged(m_queue.currentIndex());
    emit currentSongChanged(currentSong());
    emit lyricsChanged(m_lyrics);
    emit urlInfoChanged(m_currentUrl);
    emit positionChanged(posMs, durMs);
}

void PlaybackController::onTogetherSessionChanged(bool inRoom, bool isHost, const QString& roomId) {
    resetTogetherPlaybackSpeed();
    m_togetherInRoom = inRoom;
    m_togetherIsHost = isHost;
    m_togetherRoomId = roomId;

    m_lastHostSeq = 0;
    m_lastGuestSeq = std::numeric_limits<int64_t>::min();
    m_lastHostTrackTag.clear();
    m_lastHostNextTag.clear();
    m_lastHostSentPosMs = 0;
    m_lastHostSentAtMs = 0;
    m_lastHostPlaying = false;
    m_pendingHostSeek = false;

    ++m_togetherFollowGen;
    m_followResolving = false;
    m_pendingInitialFollowAlign = false;
    m_lastFollowRemoteId.reset();
    m_lastFollowResolvedKey.reset();
    m_lastFailedRemoteId.reset();
    m_lastFailedResolveAtMs = 0;
    m_latestFollowAnchorPosMs = 0;
    m_latestFollowAnchorMonoMs = 0;
    m_latestFollowRate = 1.0;
    m_latestFollowAnchorValid = false;
    m_latestFollowPlaying = false;
    m_lastFollowSeekMonoMs = -100'000;
    m_togetherPlayFilter.reset(playbackState() == PlaybackState::Playing);

    if (!m_lastTogetherNextUp.isEmpty()) {
        m_lastTogetherNextUp.clear();
        emit togetherNextUpChanged({});
    }

    if (inRoom && isHost) {
        m_hostTimer.start(150);
        syncTogetherHost(true);
    } else {
        m_hostTimer.stop();
    }
}

int64_t PlaybackController::liveFollowTargetPosMs() const {
    if (!m_latestFollowAnchorValid) return 0;
    if (!m_latestFollowPlaying) return m_latestFollowAnchorPosMs;
    const int64_t dt = std::clamp<int64_t>(m_monoClock.elapsed() - m_latestFollowAnchorMonoMs, 0, 5000);
    return std::max<int64_t>(0, m_latestFollowAnchorPosMs + static_cast<int64_t>(std::llround(dt * m_latestFollowRate)));
}

void PlaybackController::resetTogetherPlaybackSpeed() {
    if (!m_togetherSpeedAdjusted) return;
    m_togetherSpeedAdjusted = false;
    if (m_audio) {
        m_audio->setSpeed(1.0);
    }
    if (m_mediaControls) {
        m_mediaControls->updateRate(1.0);
    }
}

void PlaybackController::applyTogetherDriftCorrection(int64_t targetPosMs, bool hostJumped) {
    if (!m_audio) return;
    const int64_t signedDrift = targetPosMs - positionMs();
    const int64_t absDrift = std::llabs(signedDrift);
    const double baseRate = std::clamp(m_latestFollowRate, 0.5, 2.0);
    const int64_t nowMono = m_monoClock.elapsed();

    if (absDrift > 4500) {
        if (hostJumped || (!m_audioBuffering && (nowMono - m_lastFollowSeekMonoMs) >= 6000)) {
            if (m_togetherSpeedAdjusted || std::abs(m_audio->speed() - baseRate) >= 0.005) {
                m_audio->setSpeed(baseRate);
                m_togetherSpeedAdjusted = (std::abs(baseRate - 1.0) >= 0.005);
                if (m_mediaControls) m_mediaControls->updateRate(baseRate);
            }
            m_lastFollowSeekMonoMs = nowMono;
            seekMs(targetPosMs);
        }
        return;
    }

    if (absDrift <= 300) {
        if (m_togetherSpeedAdjusted || std::abs(m_audio->speed() - baseRate) >= 0.005) {
            m_audio->setSpeed(baseRate);
            m_togetherSpeedAdjusted = (std::abs(baseRate - 1.0) >= 0.005);
            if (m_mediaControls) m_mediaControls->updateRate(baseRate);
        }
        return;
    }

    // Moderate drift (300ms..4500ms): smoothly converge via pitch-preserved tempo adjustment.
    if (!m_audioBuffering) {
        const double ratio = std::clamp(static_cast<double>(signedDrift) / 2500.0, -1.0, 1.0);
        const double desired = std::clamp(baseRate * (1.0 + ratio * 0.04), 0.5, 2.0);
        if (std::abs(desired - m_audio->speed()) >= 0.005) {
            m_audio->setSpeed(desired);
            m_togetherSpeedAdjusted = true;
        }
    }
}

void PlaybackController::syncTogetherHost(bool force,
                                          std::optional<int64_t> overridePosMs,
                                          std::optional<bool> overridePlaying) {
    if (!m_together || !m_together->isInRoom() || !m_together->isHost()) return;
    if (m_suppressHostStopBroadcast && !overridePlaying.has_value()) return;
    const auto song = currentSong();
    if (!song) return;

    const int64_t localNowMs = QDateTime::currentMSecsSinceEpoch();
    const int64_t monoNow = m_monoClock.elapsed();
    const auto st = playbackState();
    bool playing = false;
    int64_t pos = 0;

    if (m_resolvingTrack && !overridePlaying.has_value()) {
        playing = m_resolvingAutoPlay;
        pos = overridePosMs ? std::max<int64_t>(0, *overridePosMs) : m_resolvingStartPosMs;
    } else {
        playing = overridePlaying.value_or(
            st == PlaybackState::Playing || st == PlaybackState::Loading);
        pos = overridePosMs ? std::max<int64_t>(0, *overridePosMs) : positionMs();
        if (!overridePosMs.has_value() && m_pendingHostSeek) {
            if (std::llabs(pos - m_pendingHostSeekTargetMs) <= 1500 ||
                (monoNow - m_pendingHostSeekMonoMs) >= 2000) {
                m_pendingHostSeek = false;
            } else {
                const int64_t dt = playing ? std::max<int64_t>(0, monoNow - m_pendingHostSeekMonoMs) : 0;
                pos = m_pendingHostSeekTargetMs + dt;
            }
        }
    }
    const QString tag = song->trackKey().tagQ();

    const int nxtIdx = m_queue.peekNextIndex(true);
    const bool hasNext = (nxtIdx >= 0 && nxtIdx < m_queue.size() && nxtIdx != m_queue.currentIndex());
    const QString nextTag = hasNext
        ? m_queue.songs()[static_cast<size_t>(nxtIdx)].trackKey().tagQ()
        : QString{};

    const bool trackChanged = (tag != m_lastHostTrackTag);
    const bool nextChanged = (nextTag != m_lastHostNextTag);
    const bool playChanged = (playing != m_lastHostPlaying);
    const int64_t expectedPos = m_lastHostSentPosMs +
        (m_lastHostPlaying ? std::max<int64_t>(0, localNowMs - m_lastHostSentAtMs) : 0);
    const bool seeked = overridePosMs.has_value() || std::abs(pos - expectedPos) > 400;

    if (!force && !trackChanged && !nextChanged && !playChanged && !seeked &&
        (localNowMs - m_lastHostSentAtMs < 1000)) {
        return;
    }

    TogetherSnapshot snap;
    snap.protocolVersion = 1;
    snap.roomId = m_together->roomId();
    snap.epoch = 0;
    snap.seq = ++m_lastHostSeq;
    snap.hostUserId = QStringLiteral("host");
    snap.playing = playing;
    snap.positionMs = pos;
    snap.rate = m_audio ? m_audio->speed() : 1.0;
    snap.stampedAtMs = localNowMs;

    TogetherTrack cur;
    cur.roomTrackId = QStringLiteral("rt-") + tag;
    cur.title = song->nameQ();
    cur.artist = song->artistDisplay();
    cur.album = song->albumDisplay();
    cur.durationMs = durationMs();
    cur.songId = QString::number(song->id);
    cur.sourceKey = sourceKeyQ(song->resolvedSource());
    if (song->sourceId) cur.sourceId = QString::fromStdString(*song->sourceId);
    if (song->mediaId) cur.mediaId = QString::fromStdString(*song->mediaId);
    snap.queue.push_back(std::move(cur));
    snap.currentRoomTrackId = QStringLiteral("rt-") + tag;

    if (hasNext) {
        const auto& nextSong = m_queue.songs()[static_cast<size_t>(nxtIdx)];
        TogetherTrack nt;
        nt.roomTrackId = QStringLiteral("rt-next-") + nextTag;
        nt.title = nextSong.nameQ();
        nt.artist = nextSong.artistDisplay();
        nt.album = nextSong.albumDisplay();
        nt.durationMs = nextSong.durationMs.value_or(0);
        nt.songId = QString::number(nextSong.id);
        nt.sourceKey = sourceKeyQ(nextSong.resolvedSource());
        if (nextSong.sourceId) nt.sourceId = QString::fromStdString(*nextSong.sourceId);
        if (nextSong.mediaId) nt.mediaId = QString::fromStdString(*nextSong.mediaId);
        snap.queue.push_back(std::move(nt));
    }

    m_lastHostTrackTag = tag;
    m_lastHostNextTag = nextTag;
    m_lastHostPlaying = playing;
    m_lastHostSentPosMs = pos;
    m_lastHostSentAtMs = localNowMs;
    m_together->sendSnapshot(snap);
}

bool PlaybackController::isSameTogetherTrack(const TogetherTrack& remote) const {
    const TogetherFollowIdentity remoteId{remote.songId, remote.sourceKey, remote.title, remote.artist};
    const auto cur = currentSong();

    if (m_lastFollowRemoteId && *m_lastFollowRemoteId == remoteId) {
        if (m_followResolving) return true;
        if (cur && m_lastFollowResolvedKey && cur->trackKey() == *m_lastFollowResolvedKey) {
            return true;
        }
    }

    if (!cur) return false;
    bool idOk = false;
    const int64_t remoteNumId = remote.songId.toLongLong(&idOk);
    if (idOk && remoteNumId > 0) {
        if (cur->id == remoteNumId) {
            if (remote.sourceKey.isEmpty() || sourceKeyQ(cur->resolvedSource()) == remote.sourceKey) {
                return true;
            }
        }
        return false;
    }
    if (!remote.title.isEmpty() && cur->nameQ() == remote.title) {
        return true;
    }
    return false;
}

void PlaybackController::applyTogetherSnapshot(const TogetherSnapshot& snap) {
    if (!m_together || !m_together->isInRoom() || m_together->isHost()) return;
    if (snap.queue.empty()) return;
    if (!snap.roomId.isEmpty() && !m_together->roomId().isEmpty() && snap.roomId != m_together->roomId()) {
        return;
    }
    if (snap.seq <= m_lastGuestSeq) {
        return;
    }
    m_lastGuestSeq = snap.seq;

    size_t activeIdx = 0;
    for (size_t i = 0; i < snap.queue.size(); ++i) {
        if (snap.queue[i].roomTrackId == snap.currentRoomTrackId) {
            activeIdx = i;
            break;
        }
    }
    const TogetherTrack& active = snap.queue[activeIdx];
    const QString nextUpTitle = (activeIdx + 1 < snap.queue.size())
        ? snap.queue[activeIdx + 1].title
        : QString{};
    if (nextUpTitle != m_lastTogetherNextUp) {
        m_lastTogetherNextUp = nextUpTitle;
        emit togetherNextUpChanged(nextUpTitle);
    }

    const int64_t elapsed = m_together->hasClockOffset()
        ? std::clamp<int64_t>(m_together->estimatedServerNowMs() - snap.stampedAtMs, 0, 3000)
        : 0;
    const int64_t targetPos = std::max<int64_t>(0, snap.positionMs + (snap.playing ? elapsed : 0));

    const bool hadAnchor = m_latestFollowAnchorValid;
    const int64_t prevLivePos = hadAnchor ? liveFollowTargetPosMs() : targetPos;
    const int64_t nowMono = m_monoClock.elapsed();
    m_latestFollowAnchorPosMs = targetPos;
    m_latestFollowAnchorMonoMs = nowMono;
    m_latestFollowRate = (std::isfinite(snap.rate) && snap.rate > 0.0 && snap.rate <= 4.0) ? snap.rate : 1.0;
    m_latestFollowAnchorValid = true;
    m_latestFollowPlaying = snap.playing;

    const TogetherFollowIdentity remoteId{active.songId, active.sourceKey, active.title, active.artist};
    if (!isSameTogetherTrack(active)) {
        const int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
        if (m_lastFailedRemoteId && *m_lastFailedRemoteId == remoteId &&
            (nowMs - m_lastFailedResolveAtMs) < 5000) {
            return;
        }
        resetTogetherPlaybackSpeed();
        m_lastFollowSeekMonoMs = -100'000;
        const uint64_t gen = ++m_togetherFollowGen;
        m_followResolving = true;
        m_pendingInitialFollowAlign = true;
        m_lastFollowRemoteId = remoteId;
        m_lastFollowResolvedKey.reset();
        m_togetherPlayFilter.reset(snap.playing);

        const QString note = QStringLiteral("房主在放：%1").arg(active.title);
        m_together->setStatusNote(note);
        emit togetherStatusChanged(note);

        resolveAndPlayTogetherTrack(gen, active, true);
        return;
    }

    if (m_followResolving) {
        return;
    }

    if (m_audio && m_audio->state() == PlaybackState::Stopped && snap.playing) {
        m_pendingInitialFollowAlign = true;
        m_togetherPlayFilter.reset(true);
        startCurrentTrack(targetPos, true, m_togetherFollowGen);
        return;
    }

    if (m_audio && m_audio->state() == PlaybackState::Loading) {
        return;
    }

    const bool hostJumped = hadAnchor && std::llabs(targetPos - prevLivePos) > 2500;
    const bool localPlaying = (playbackState() == PlaybackState::Playing);
    if (localPlaying != snap.playing) {
        if (const auto flipped = m_togetherPlayFilter.observe(snap.playing)) {
            if (*flipped) {
                play();
            } else {
                resetTogetherPlaybackSpeed();
                pause();
            }
        }
    } else {
        m_togetherPlayFilter.reset(localPlaying);
    }

    if (snap.playing && playbackState() == PlaybackState::Playing) {
        applyTogetherDriftCorrection(targetPos, hostJumped);
    } else if (!snap.playing && playbackState() == PlaybackState::Paused) {
        resetTogetherPlaybackSpeed();
        if (std::llabs(targetPos - positionMs()) > 4500 &&
            (hostJumped || (nowMono - m_lastFollowSeekMonoMs) >= 6000)) {
            m_lastFollowSeekMonoMs = nowMono;
            seekMs(targetPos);
        }
    }
}

void PlaybackController::resolveAndPlayTogetherTrack(uint64_t followGen,
                                                     const TogetherTrack& track,
                                                     bool allowDirectTry) {
    if (followGen != m_togetherFollowGen || !m_together || !m_together->isInRoom() || m_together->isHost()) {
        return;
    }

    const MusicSource src = parseSourceKeyQ(track.sourceKey);
    bool idOk = false;
    const int64_t numId = track.songId.toLongLong(&idOk);

    auto makeStub = [&]() {
        SongItem s;
        s.id = (idOk && numId > 0) ? numId : 0;
        s.name = track.title.toStdString();
        if (!track.artist.isEmpty()) {
            s.artists.push_back(ArtistItem{std::nullopt, track.artist.toStdString(), std::nullopt});
        }
        if (!track.album.isEmpty()) {
            AlbumItem al;
            al.name = track.album.toStdString();
            s.album = std::move(al);
        }
        if (track.durationMs > 0) {
            s.durationMs = track.durationMs;
        }
        s.source = sourceKey(src);
        if (!track.sourceId.isEmpty()) s.sourceId = track.sourceId.toStdString();
        if (!track.mediaId.isEmpty()) s.mediaId = track.mediaId.toStdString();
        return s;
    };

    // 1. Local source: try exact id or title match in local library first.
    if (src == MusicSource::Local) {
        if (m_providers && m_providers->localLibrary()) {
            const auto& locals = m_providers->localLibrary()->songs();
            const SongItem* found = nullptr;
            if (idOk && numId > 0) {
                for (const auto& s : locals) {
                    if (s.id == numId) { found = &s; break; }
                }
            }
            if (!found && !track.title.isEmpty()) {
                for (const auto& s : locals) {
                    if (s.nameQ().compare(track.title, Qt::CaseInsensitive) == 0) {
                        found = &s;
                        break;
                    }
                }
            }
            if (found) {
                commitResolvedTogetherTrack(followGen, *found, track, false);
                return;
            }
        }
        searchFallbackTogetherTrack(followGen, track);
        return;
    }

    // 2. NetEase with numeric id: fetch full metadata if possible, then direct resolve (with search fallback).
    if (src == MusicSource::Netease && idOk && numId > 0 && allowDirectTry) {
        if (m_providers && m_providers->netease()) {
            QPointer<PlaybackController> self(this);
            m_providers->netease()->fetchSongDetails(
                {numId},
                [self, followGen, track, stub = makeStub()](const std::vector<SongItem>& songs, const QString&) {
                    if (!self || followGen != self->m_togetherFollowGen) return;
                    if (!songs.empty()) {
                        self->commitResolvedTogetherTrack(followGen, songs.front(), track, true);
                    } else {
                        self->commitResolvedTogetherTrack(followGen, stub, track, true);
                    }
                });
            return;
        }
        commitResolvedTogetherTrack(followGen, makeStub(), track, false);
        return;
    }

    // 3. QQ Music / Bilibili WITH routing sourceId: try direct play, fall back to search on URL error.
    if ((src == MusicSource::QqMusic || src == MusicSource::Bilibili) &&
        !track.sourceId.isEmpty() && allowDirectTry) {
        commitResolvedTogetherTrack(followGen, makeStub(), track, true);
        return;
    }

    // 4. Missing sourceId (e.g. Android host QQ/Bili) or missing id: search cross-source directly.
    searchFallbackTogetherTrack(followGen, track);
}

std::optional<SongItem> PlaybackController::selectBestTogetherCandidate(
    const TogetherTrack& track,
    const std::vector<SongItem>& candidates) {
    if (candidates.empty()) return std::nullopt;

    const bool hasSource = !track.sourceKey.trimmed().isEmpty();
    const MusicSource preferredSrc = hasSource ? parseSourceKeyQ(track.sourceKey) : MusicSource::Netease;
    bool idOk = false;
    const int64_t remoteNumId = track.songId.toLongLong(&idOk);

    // Tier 1: Exact platform identity (sourceId first, then numeric id).
    if (!track.sourceId.trimmed().isEmpty()) {
        for (const auto& cand : candidates) {
            if (cand.sourceId && QString::fromStdString(*cand.sourceId) == track.sourceId.trimmed()) {
                if (!hasSource || cand.resolvedSource() == preferredSrc) {
                    return cand;
                }
            }
        }
    }
    if (idOk && remoteNumId > 0) {
        for (const auto& cand : candidates) {
            if (cand.id == remoteNumId && (!hasSource || cand.resolvedSource() == preferredSrc)) {
                return cand;
            }
        }
    }

    auto splitNormArtists = [](const QString& raw) {
        static const QRegularExpression sepRe(QStringLiteral("[/、,&，]+"));
        QStringList out;
        for (const QString& part : raw.split(sepRe, Qt::SkipEmptyParts)) {
            const QString n = NameNormalizer::normalize(part.trimmed());
            if (!n.isEmpty()) out.push_back(n);
        }
        return out;
    };
    auto artistsOverlap = [](const QStringList& a, const QStringList& b) {
        for (const QString& x : a) {
            for (const QString& y : b) {
                if (x == y) return true;
                const qsizetype minLen = std::min(x.size(), y.size());
                if (minLen >= 2 && (x.contains(y) || y.contains(x))) return true;
            }
        }
        return false;
    };

    const QString targetTitleRaw = track.title.trimmed();
    const QString targetNormTitle = NameNormalizer::normalize(targetTitleRaw);
    const QSet<QString> targetEditions = NameNormalizer::editionKinds(targetTitleRaw);
    const QStringList targetArtists = splitNormArtists(track.artist);
    const bool hasTargetDur = track.durationMs > 0;

    // Tier 2: Strict metadata scoring (matching edition & artist required when available, preferring same source).
    int bestScore = 0;
    const SongItem* bestCand = nullptr;
    for (const auto& cand : candidates) {
        const QString candTitleRaw = cand.nameQ().trimmed();
        const QString candNormTitle = NameNormalizer::normalize(candTitleRaw);
        if (targetNormTitle.isEmpty() || candNormTitle.isEmpty()) continue;

        int score = 0;
        if (candNormTitle == targetNormTitle) {
            score += 60;
        } else if (candNormTitle.contains(targetNormTitle) || targetNormTitle.contains(candNormTitle)) {
            score += 25;
        } else {
            continue;
        }

        const QSet<QString> candEditions = NameNormalizer::editionKinds(candTitleRaw);
        if (candEditions != targetEditions) {
            continue;
        }
        score += 20;

        QStringList candArtists;
        for (const auto& ar : cand.artists) {
            const QString n = NameNormalizer::normalize(ar.nameQ());
            if (!n.isEmpty()) candArtists.push_back(n);
        }
        if (!targetArtists.isEmpty() && !candArtists.isEmpty()) {
            if (!artistsOverlap(targetArtists, candArtists)) {
                continue;
            }
            score += 35;
        }

        if (hasTargetDur && cand.durationMs && *cand.durationMs > 0) {
            const int64_t diff = std::llabs(track.durationMs - *cand.durationMs);
            if (diff > 25'000) continue;
            if (diff <= 3'000) score += 25;
            else if (diff <= 8'000) score += 15;
            else score += 5;
        }

        if (hasSource && cand.resolvedSource() == preferredSrc) {
            score += 12;
        }

        if (score > bestScore) {
            bestScore = score;
            bestCand = &cand;
        }
    }
    if (bestCand) {
        return *bestCand;
    }

    // Tier 3: CrossSourceMatcher with proper stub.source set.
    SongItem stub;
    stub.name = track.title.toStdString();
    stub.source = sourceKey(preferredSrc);
    if (!track.artist.trimmed().isEmpty()) {
        stub.artists.push_back(ArtistItem{std::nullopt, track.artist.trimmed().toStdString(), std::nullopt});
    }
    if (track.durationMs > 0) stub.durationMs = track.durationMs;
    if (const auto matched = CrossSourceMatcher::findBestMatch(stub, candidates)) {
        return *matched;
    }

    // Tier 4: Safe title containment only with matching editionKinds (and artist overlap when both sides have artists).
    for (const auto& cand : candidates) {
        const QString ct = cand.nameQ().trimmed();
        if (targetTitleRaw.isEmpty() || ct.isEmpty()) continue;
        if (!ct.contains(targetTitleRaw, Qt::CaseInsensitive) &&
            !targetTitleRaw.contains(ct, Qt::CaseInsensitive)) {
            continue;
        }
        if (NameNormalizer::editionKinds(ct) != targetEditions) continue;
        QStringList candArtists;
        for (const auto& ar : cand.artists) {
            const QString n = NameNormalizer::normalize(ar.nameQ());
            if (!n.isEmpty()) candArtists.push_back(n);
        }
        if (!targetArtists.isEmpty() && !candArtists.isEmpty() &&
            !artistsOverlap(targetArtists, candArtists)) {
            continue;
        }
        return cand;
    }

    for (const auto& cand : candidates) {
        const QString ct = cand.nameQ().trimmed();
        if (targetTitleRaw.isEmpty() || ct.isEmpty()) continue;
        if ((ct.contains(targetTitleRaw, Qt::CaseInsensitive) ||
             targetTitleRaw.contains(ct, Qt::CaseInsensitive)) &&
            NameNormalizer::editionKinds(ct) == targetEditions) {
            return cand;
        }
    }

    return std::nullopt;
}

void PlaybackController::searchFallbackTogetherTrack(uint64_t followGen, const TogetherTrack& track) {
    if (followGen != m_togetherFollowGen || !m_together || !m_together->isInRoom() || m_together->isHost()) {
        return;
    }

    auto markFailed = [this, followGen, track]() {
        if (followGen != m_togetherFollowGen) return;
        m_followResolving = false;
        m_pendingInitialFollowAlign = false;
        m_lastFailedRemoteId = TogetherFollowIdentity{track.songId, track.sourceKey, track.title, track.artist};
        m_lastFailedResolveAtMs = QDateTime::currentMSecsSinceEpoch();
        const QString note = QStringLiteral("房主在放：%1（本机曲库里找不到）").arg(track.title);
        if (m_together) m_together->setStatusNote(note);
        emit togetherStatusChanged(note);
    };

    const QString keyword = (track.title.trimmed() + QLatin1Char(' ') + track.artist.trimmed()).trimmed();
    if (!m_providers || keyword.isEmpty() || (!m_providers->netease() && !m_providers->qq() && !m_providers->bili())) {
        markFailed();
        return;
    }

    QPointer<PlaybackController> self(this);
    auto handleCandidates = [self, followGen, track, markFailed](const std::vector<SongItem>& candidates) {
        if (!self || followGen != self->m_togetherFollowGen ||
            !self->m_together || !self->m_together->isInRoom() || self->m_together->isHost()) {
            return;
        }
        if (const auto picked = selectBestTogetherCandidate(track, candidates)) {
            self->commitResolvedTogetherTrack(followGen, *picked, track, false);
            return;
        }
        markFailed();
    };

    const bool hasSource = !track.sourceKey.trimmed().isEmpty();
    const MusicSource preferredSrc = hasSource ? parseSourceKeyQ(track.sourceKey) : MusicSource::Netease;
    if (preferredSrc == MusicSource::Bilibili && m_providers->bili()) {
        m_providers->bili()->searchVideos(
            keyword, 15,
            [self, followGen, track, keyword, handleCandidates](const std::vector<SongItem>& biliSongs, const QString&) {
                if (!self || followGen != self->m_togetherFollowGen) return;
                if (const auto picked = selectBestTogetherCandidate(track, biliSongs)) {
                    self->commitResolvedTogetherTrack(followGen, *picked, track, false);
                    return;
                }
                if (!self->m_providers) {
                    handleCandidates({});
                    return;
                }
                self->m_providers->searchAll(
                    keyword, SearchType::Songs, 1, 15,
                    [handleCandidates](const SearchResult& res) { handleCandidates(res.songs); });
            });
        return;
    }

    m_providers->searchAll(
        keyword, SearchType::Songs, 1, 15,
        [handleCandidates](const SearchResult& res) { handleCandidates(res.songs); });
}

void PlaybackController::commitResolvedTogetherTrack(uint64_t followGen,
                                                     const SongItem& song,
                                                     const TogetherTrack& remoteTrack,
                                                     bool isDirectAttempt) {
    if (followGen != m_togetherFollowGen || !m_together || !m_together->isInRoom() || m_together->isHost()) {
        return;
    }

    m_followResolving = false;
    m_lastFailedRemoteId.reset();
    m_lastFollowResolvedKey = song.trackKey();

    m_demoPosMs = -1;
    m_demoDurMs = -1;
    m_restoredPosMs = 0;
    m_consecutiveAutoSkips = 0;
    if (m_stats) m_stats->closeCurrentSession();

    const auto res = m_queue.playSongItem(song);
    if (res.queueChanged) {
        emit queueChanged();
    }
    emit currentIndexChanged(m_queue.currentIndex());
    updateMediaCapabilities();

    m_togetherPlayFilter.reset(m_latestFollowPlaying);
    startCurrentTrack(liveFollowTargetPosMs(),
                      m_latestFollowPlaying,
                      followGen,
                      isDirectAttempt ? std::optional<TogetherTrack>(remoteTrack) : std::nullopt);
}

} // namespace arris
