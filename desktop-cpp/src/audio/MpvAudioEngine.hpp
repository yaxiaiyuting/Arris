#pragma once

#include "IAudioEngine.hpp"

#include <QElapsedTimer>
#include <QString>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

struct mpv_handle;

namespace arris {

/// libmpv-backed implementation of IAudioEngine.
///
/// Key guarantees:
/// - Sets LC_NUMERIC to "C" prior to mpv_create() as required by libmpv.
/// - Disables video/terminal/input/ytdl defaults for pure audio playback.
/// - Supports headless null output via ARRIS_AUDIO_NULL=1|true or constructor flag.
/// - Isolates HTTP headers across tracks so credentials/referers never leak
///   between sources (e.g. Bilibili <-> QQ <-> Local).
/// - Uses mpv_set_wakeup_callback + Qt::QueuedConnection so all Qt signals are
///   emitted strictly on the object's owning thread.
class MpvAudioEngine final : public IAudioEngine {
    Q_OBJECT
public:
    explicit MpvAudioEngine(QObject* parent = nullptr, bool nullAudioOutput = false);
    ~MpvAudioEngine() override;

    MpvAudioEngine(const MpvAudioEngine&) = delete;
    MpvAudioEngine& operator=(const MpvAudioEngine&) = delete;

    /// Returns true if the underlying libmpv handle initialized successfully.
    bool isValid() const noexcept { return m_mpv != nullptr; }

    /// Returns true if null audio output (ao=null) was selected.
    bool isNullAudioOutput() const noexcept { return m_nullAudio; }

    /// Last applied libmpv audio filter string ("af" property).
    QString activeAudioFilter() const { return m_activeFilter; }

    /// Toggle gapless audio ("weak" when enabled to preserve Hi-Res/Dolby stream
    /// sample rates and channel layouts across tracks; "no" when disabled).
    void setGaplessEnabled(bool enabled) override;
    bool gaplessEnabled() const noexcept { return m_gaplessEnabled; }

    /// Bypass system HTTP proxy for CN audio CDNs when enabled (default: true).
    void setDirectCnConnection(bool direct) override;
    bool directCnConnection() const noexcept { return m_directCnConnection; }

    /// Cleanly and promptly shuts down libmpv without blocking on network streams.
    /// Idempotent; safe to call explicitly on app quit and from destructor.
    void shutdown() override;

    /// Returns true if the URI refers to a local file path or file:// URL.
    static bool isLocalUri(const QString& uri);

    /// Returns true if the URI targets a CN music CDN eligible for direct connection.
    static bool isCnDirectAudioUri(const QString& uri);

    /// Normalizes HTTP headers (lowercase trimmed keys, CR/LF stripped, sorted).
    static HttpHeaders normalizeHeaders(const HttpHeaders& headers);

    /// True if the normalized header lists are identical.
    static bool headersEqual(const HttpHeaders& a, const HttpHeaders& b);

    // IAudioEngine interface
    void playMedia(const QString& uri, const HttpHeaders& headers = {}, int64_t startPosMs = 0) override;
    void setNextMedia(const QString& uri, const HttpHeaders& headers = {}) override;
    void clearNextMedia() override;

    void pause() override;
    void resume() override;
    void stop() override;
    void seekMs(int64_t positionMs) override;

    void setVolume(int percent) override;
    int volume() const override { return m_volume; }

    void setSpeed(double speed) override;
    double speed() const override { return m_speed; }

    void setEqualizer(bool enabled, const std::array<int, 10>& gainsMb) override;

    PlaybackState state() const override { return m_state; }
    int64_t positionMs() const override { return m_positionMs; }
    int64_t durationMs() const override { return m_durationMs; }

private slots:
    void processMpvEvents();

private:
    static void wakeupCallback(void* ctx);

    void setState(PlaybackState newState);
    void clearBuffering();
    void setPropertyStringAsync(const char* name, const char* value);
    void applyProxyForUri(const QString& uri);
    bool shouldBypassProxy(const QString& uri) const;
    void applyHeaders(const HttpHeaders& normalizedHeaders);
    void clearHeaders();
    void loadUriReplace(const QString& uri, const HttpHeaders& normalizedHeaders, int64_t startPosMs);
    void handleEndFile(int64_t entryId, int reason, int errorCode);
    void handlePropertyChange(const char* name, int format, const void* data);

    struct WakeupState {
        std::mutex mutex;
        MpvAudioEngine* engine = nullptr;
        std::atomic<bool> wakeupPending{false};
    };

    mpv_handle* m_mpv = nullptr;
    bool m_nullAudio = false;
    bool m_gaplessEnabled = true;
    bool m_directCnConnection = true;
    QString m_defaultHttpProxy;
    QString m_appliedHttpProxy;
    bool m_proxyInitialized = false;
    std::shared_ptr<WakeupState> m_wakeupState;

    PlaybackState m_state = PlaybackState::Stopped;
    int64_t m_positionMs = 0;
    int64_t m_durationMs = 0;
    int m_volume = 100;
    double m_speed = 1.0;
    bool m_paused = false;
    bool m_buffering = false;
    bool m_fileLoaded = false;

    bool m_eqEnabled = false;
    std::array<int, 10> m_eqGains{};
    QString m_activeFilter;

    QString m_currentUri;
    HttpHeaders m_currentHeaders;

    bool m_hasPendingNext = false;
    bool m_appendedNext = false;
    QString m_nextUri;
    HttpHeaders m_nextHeaders;

    // Monotonic entry/reply tracking so stale END_FILE/START_FILE/pause events
    // from replaced tracks never affect the active track.
    int64_t m_activeEntryId = 0;
    int64_t m_lastSeenEntryId = 0;
    int64_t m_minValidEntryId = 0;
    uint64_t m_nextReplyId = 100;
    uint64_t m_latestLoadReplyId = 0;
    int m_inFlightLoadReplaces = 0;
    bool m_expectingAppendedStart = false;
    uint64_t m_pauseInFlight = 0;

    bool m_seekPending = false;
    int64_t m_pendingSeekTargetMs = 0;
    QElapsedTimer m_seekTimer;
    uint64_t m_seeksInFlight = 0;
};

} // namespace arris
