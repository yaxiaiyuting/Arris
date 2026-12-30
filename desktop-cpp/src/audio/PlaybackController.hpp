#pragma once

#include "audio/IAudioEngine.hpp"
#include "audio/MediaControls.hpp"
#include "core/EqualizerModel.hpp"
#include "core/LocalStore.hpp"
#include "core/LyricsEngine.hpp"
#include "core/Models.hpp"
#include "core/QueueEngine.hpp"
#include "core/SettingsStore.hpp"
#include "core/StatsTracker.hpp"
#include "providers/OfflineAudioCache.hpp"
#include "providers/ProviderManager.hpp"
#include "providers/TogetherClient.hpp"

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace arris {

class PlaybackController : public QObject {
    Q_OBJECT
public:
    explicit PlaybackController(IAudioEngine* audio,
                                ProviderManager* providers,
                                OfflineAudioCache* offlineCache,
                                SettingsStore* settings,
                                StatsTracker* stats,
                                SavedSongsStore* savedSongs,
                                TogetherClient* together,
                                MediaControls* mediaControls = nullptr,
                                QObject* parent = nullptr,
                                QString stateFilePath = {});
    ~PlaybackController() override;

    QueueEngine& queue() noexcept { return m_queue; }
    const QueueEngine& queue() const noexcept { return m_queue; }

    std::optional<SongItem> currentSong() const;
    PlaybackState playbackState() const;
    int64_t positionMs() const;
    int64_t durationMs() const;
    const LyricBundle& currentLyrics() const noexcept { return m_lyrics; }
    const SongUrlResult& currentUrlInfo() const noexcept { return m_currentUrl; }
    QString currentLyricLine() const;

    // Transport / Queue controls
    void playSong(const SongItem& song);
    void playList(const std::vector<SongItem>& songs, int startIndex = 0, bool enterFm = false);
    void playIndex(int index);
    void insertNext(const SongItem& song);
    void appendToQueue(const SongItem& song);
    int appendAllToQueue(const std::vector<SongItem>& songs);
    void removeFromQueue(int index);
    void moveInQueue(int fromIndex, int toIndex);
    void clearQueue();

    void togglePlayPause();
    void play();
    void pause();
    void stop();
    void next(bool autoAdvance = false);
    void previous();
    void seekMs(int64_t posMs);
    void setVolume(int percent);
    void setQuality(const QString& level);
    void cycleQueueMode();
    void setQueueMode(QueueMode mode);
    void applyEqualizer(bool enabled, const QString& presetName, const EqualizerModel::GainsArray& gainsMb);

    void savePlaybackState() const;
    void saveAndStopForExit();
    void restorePlaybackState();

    // Used for seeding demo data in --screenshot-dir mode
    void setDemoState(const std::vector<SongItem>& songs, int index, const LyricBundle& lyrics, int64_t posMs, int64_t durMs);

    static std::optional<SongItem> selectBestTogetherCandidate(const TogetherTrack& track,
                                                               const std::vector<SongItem>& candidates);

signals:
    void currentSongChanged(const std::optional<arris::SongItem>& song);
    void currentIndexChanged(int index);
    void queueModeChanged(arris::QueueMode mode);
    void queueChanged();
    void lyricsChanged(const arris::LyricBundle& bundle);
    void activeLyricLineChanged(const QString& line);
    void playbackStateChanged(arris::PlaybackState state);
    void positionChanged(qint64 posMs, qint64 durMs);
    void urlInfoChanged(const arris::SongUrlResult& info);
    void statusMessage(const QString& message, bool isError = false);
    void bufferingChanged(bool buffering);
    void togetherNextUpChanged(const QString& title);
    void togetherStatusChanged(const QString& status);

private:
    struct TogetherFollowIdentity {
        QString songId;
        QString sourceKey;
        QString title;
        QString artist;
        bool operator==(const TogetherFollowIdentity&) const = default;
    };

    void startCurrentTrack(int64_t startPosMs = 0,
                           bool autoPlay = true,
                           uint64_t togetherFollowGen = 0,
                           std::optional<TogetherTrack> togetherFallbackTrack = std::nullopt);
    void scheduleAutoSkip(uint64_t expectedGen);
    void preloadNextTrack();
    void extendInfinityQueue();
    void updateActiveLyricLine(int64_t posMs);
    void updateMediaCapabilities();
    void saveStateDebounced();
    void runDebouncedSave();
    void onTogetherSessionChanged(bool inRoom, bool isHost, const QString& roomId);
    void syncTogetherHost(bool force = false,
                          std::optional<int64_t> overridePosMs = std::nullopt,
                          std::optional<bool> overridePlaying = std::nullopt);
    void applyTogetherSnapshot(const TogetherSnapshot& snap);
    int64_t liveFollowTargetPosMs() const;
    void resetTogetherPlaybackSpeed();
    void applyTogetherDriftCorrection(int64_t targetPosMs, bool hostJumped);
    bool isSameTogetherTrack(const TogetherTrack& remote) const;
    void resolveAndPlayTogetherTrack(uint64_t followGen, const TogetherTrack& track, bool allowDirectTry = true);
    void searchFallbackTogetherTrack(uint64_t followGen, const TogetherTrack& track);
    void commitResolvedTogetherTrack(uint64_t followGen,
                                     const SongItem& song,
                                     const TogetherTrack& remoteTrack,
                                     bool isDirectAttempt);
    void wireMediaControls();
    void syncAudioSettings();
    bool isOfflineHitAcceptable(const CachedAudioHit& hit, const QString& requestedQuality) const;
    QString stateFilePath() const;

    IAudioEngine* m_audio = nullptr;
    ProviderManager* m_providers = nullptr;
    OfflineAudioCache* m_offlineCache = nullptr;
    SettingsStore* m_settings = nullptr;
    StatsTracker* m_stats = nullptr;
    SavedSongsStore* m_savedSongs = nullptr;
    TogetherClient* m_together = nullptr;
    MediaControls* m_mediaControls = nullptr;

    QString m_stateFilePath;
    QueueEngine m_queue;
    LyricBundle m_lyrics;
    std::vector<int64_t> m_lyricStarts;
    QString m_activeLyricLine;
    SongUrlResult m_currentUrl;
    SongUrlResult m_preloadedUrl;
    int64_t m_demoPosMs = -1;
    int64_t m_demoDurMs = -1;
    int64_t m_restoredPosMs = 0;
    mutable int64_t m_lastSavedPosMs = 0;
    mutable bool m_stateDirty = false;
    struct StateWriter;
    std::shared_ptr<StateWriter> m_writer;
    mutable uint64_t m_saveRevision = 0;
    uint64_t m_resolveGen = 0;
    uint64_t m_preloadGen = 0;
    uint64_t m_infinityGen = 0;
    int m_consecutiveAutoSkips = 0;
    bool m_extendingInfinity = false;

    QTimer m_statsTimer;
    QTimer m_saveTimer;
    QTimer m_hostTimer;
    PlayStateFilter m_togetherPlayFilter;
    bool m_togetherInRoom = false;
    bool m_togetherIsHost = false;
    QString m_togetherRoomId;
    bool m_suppressHostStopBroadcast = false;
    int64_t m_lastHostSeq = 0;
    int64_t m_lastGuestSeq = std::numeric_limits<int64_t>::min();
    int64_t m_lastHostSentPosMs = 0;
    int64_t m_lastHostSentAtMs = 0;
    bool m_lastHostPlaying = false;
    QString m_lastHostTrackTag;
    QString m_lastHostNextTag;

    uint64_t m_togetherFollowGen = 0;
    bool m_followResolving = false;
    bool m_pendingInitialFollowAlign = false;
    std::optional<TogetherFollowIdentity> m_lastFollowRemoteId;
    std::optional<TrackKey> m_lastFollowResolvedKey;
    int64_t m_latestFollowAnchorPosMs = 0;
    int64_t m_latestFollowAnchorMonoMs = 0;
    double m_latestFollowRate = 1.0;
    bool m_latestFollowAnchorValid = false;
    bool m_latestFollowPlaying = false;
    bool m_togetherSpeedAdjusted = false;
    int64_t m_lastFollowSeekMonoMs = -100'000;
    QString m_lastTogetherNextUp;
    int64_t m_lastFailedResolveAtMs = 0;
    std::optional<TogetherFollowIdentity> m_lastFailedRemoteId;

    QElapsedTimer m_monoClock;
    bool m_audioBuffering = false;
    bool m_resolvingTrack = false;
    bool m_resolvingAutoPlay = true;
    int64_t m_resolvingStartPosMs = 0;
    bool m_pendingHostSeek = false;
    int64_t m_pendingHostSeekTargetMs = 0;
    int64_t m_pendingHostSeekMonoMs = 0;
};

} // namespace arris
