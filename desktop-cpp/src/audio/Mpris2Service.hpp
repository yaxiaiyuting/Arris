#pragma once

#include "MediaControls.hpp"

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <cstdint>

namespace arris {

class Mpris2Service;

class Mpris2RootAdaptor final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")

    Q_PROPERTY(bool CanQuit READ canQuit CONSTANT)
    Q_PROPERTY(bool CanRaise READ canRaise CONSTANT)
    Q_PROPERTY(bool HasTrackList READ hasTrackList CONSTANT)
    Q_PROPERTY(QString Identity READ identity CONSTANT)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry CONSTANT)
    Q_PROPERTY(QStringList SupportedUriSchemes READ supportedUriSchemes CONSTANT)
    Q_PROPERTY(QStringList SupportedMimeTypes READ supportedMimeTypes CONSTANT)

public:
    explicit Mpris2RootAdaptor(Mpris2Service* service);

    bool canQuit() const noexcept { return true; }
    bool canRaise() const noexcept { return true; }
    bool hasTrackList() const noexcept { return false; }
    QString identity() const { return QStringLiteral("Arris"); }
    QString desktopEntry() const { return QStringLiteral("arris-desktop"); }
    QStringList supportedUriSchemes() const;
    QStringList supportedMimeTypes() const;

public slots:
    void Raise();
    void Quit();

private:
    Mpris2Service* m_service;
};

class Mpris2PlayerAdaptor final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")

    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ minimumRate CONSTANT)
    Q_PROPERTY(double MaximumRate READ maximumRate CONSTANT)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)
    Q_PROPERTY(bool CanPlay READ canPlay)
    Q_PROPERTY(bool CanPause READ canPause)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ canControl CONSTANT)

public:
    explicit Mpris2PlayerAdaptor(Mpris2Service* service);

    QString playbackStatus() const;
    QString loopStatus() const;
    void setLoopStatus(const QString& status);
    double rate() const;
    void setRate(double rate);
    bool shuffle() const;
    void setShuffle(bool shuffle);
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double volume);
    qlonglong position() const;
    double minimumRate() const noexcept { return 0.5; }
    double maximumRate() const noexcept { return 2.0; }
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool canPlay() const;
    bool canPause() const;
    bool canSeek() const;
    bool canControl() const noexcept { return true; }

public slots:
    void Next();
    void Previous();
    void Pause();
    void PlayPause();
    void Stop();
    void Play();
    void Seek(qlonglong offsetUs);
    void SetPosition(const QDBusObjectPath& trackId, qlonglong posUs);
    void OpenUri(const QString& uri);

signals:
    void Seeked(qlonglong Position);

private:
    Mpris2Service* m_service;
};

/// Linux MPRIS2 D-Bus service ("org.mpris.MediaPlayer2.arris" at
/// "/org/mpris/MediaPlayer2"). Gracefully no-ops if no session bus exists.
class Mpris2Service final : public MediaControls {
    Q_OBJECT
public:
    static constexpr const char* kServiceName = "org.mpris.MediaPlayer2.arris";
    static constexpr const char* kObjectPath = "/org/mpris/MediaPlayer2";
    static constexpr const char* kRootInterface = "org.mpris.MediaPlayer2";
    static constexpr const char* kPlayerInterface = "org.mpris.MediaPlayer2.Player";

    explicit Mpris2Service(QObject* parent = nullptr, bool registerOnBus = true);
    ~Mpris2Service() override;

    Mpris2Service(const Mpris2Service&) = delete;
    Mpris2Service& operator=(const Mpris2Service&) = delete;

    bool isRegistered() const noexcept { return m_registered; }
    QString serviceName() const { return m_serviceName; }

    // Static helpers (exposed for unit tests & reuse)
    static QString playbackStatusString(PlaybackState state);
    static QString loopStatusString(QueueMode mode);
    static QueueMode queueModeFromLoopStatus(const QString& loopStatus, bool shuffle);
    static QDBusObjectPath trackObjectPath(const SongItem& song);
    static QVariantMap buildMetadataMap(const SongItem& song,
                                        int64_t durationMs = 0,
                                        const QString& artUrl = {});

    // State updaters (emit PropertiesChanged over D-Bus when registered)
    void updatePlaybackState(PlaybackState state) override;
    void updateTrack(const SongItem& song, int64_t durationMs = 0, const QString& artUrl = {}) override;
    void clearTrack() override;
    void updateDurationMs(int64_t durationMs) override;
    void updatePositionMs(int64_t positionMs) override;
    void notifySeeked(int64_t positionMs) override;
    void updateVolume(int volumePercent) override;
    void updateVolume01(double volume01);
    void updateRate(double rate) override;
    void updateQueueMode(QueueMode mode) override;
    void updateLoopAndShuffle(const QString& loopStatus, bool shuffle);
    void updateCapabilities(bool canGoNext, bool canGoPrevious, bool canPlay, bool canPause, bool canSeek) override;

    // State readers
    QString playbackStatus() const { return m_playbackStatus; }
    QString loopStatus() const { return m_loopStatus; }
    double rate() const noexcept { return m_rate; }
    bool shuffle() const noexcept { return m_shuffle; }
    QVariantMap metadata() const { return m_metadata; }
    QDBusObjectPath currentTrackId() const { return m_currentTrackId; }
    double volume() const noexcept { return m_volume; }
    qlonglong positionUs() const noexcept { return m_positionUs; }
    bool canGoNext() const noexcept { return m_canGoNext; }
    bool canGoPrevious() const noexcept { return m_canGoPrevious; }
    bool canPlay() const noexcept { return m_canPlay; }
    bool canPause() const noexcept { return m_canPause; }
    bool canSeek() const noexcept { return m_canSeek; }

signals:
    void openUriRequested(const QString& uri);

private:
    friend class Mpris2RootAdaptor;
    friend class Mpris2PlayerAdaptor;

    void emitPropertiesChanged(const QString& interfaceName, const QVariantMap& changedProps);
    void handleLoopStatusFromBus(const QString& status);
    void handleRateFromBus(double rate);
    void handleShuffleFromBus(bool shuffle);
    void handleVolumeFromBus(double volume01);
    void handleSetPositionFromBus(const QDBusObjectPath& trackId, qlonglong posUs);

    Mpris2RootAdaptor* m_rootAdaptor = nullptr;
    Mpris2PlayerAdaptor* m_playerAdaptor = nullptr;
    bool m_registered = false;
    QString m_serviceName;

    QString m_playbackStatus = QStringLiteral("Stopped");
    QString m_loopStatus = QStringLiteral("Playlist");
    double m_rate = 1.0;
    bool m_shuffle = false;
    QVariantMap m_metadata;
    QDBusObjectPath m_currentTrackId;
    double m_volume = 1.0;
    qlonglong m_positionUs = 0;
    bool m_canGoNext = false;
    bool m_canGoPrevious = false;
    bool m_canPlay = true;
    bool m_canPause = true;
    bool m_canSeek = false;
};

} // namespace arris
