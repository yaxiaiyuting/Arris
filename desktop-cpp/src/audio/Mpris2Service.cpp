#include "Mpris2Service.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QMetaMethod>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace arris {

// ---------------------------------------------------------------------------
// Mpris2RootAdaptor
// ---------------------------------------------------------------------------
Mpris2RootAdaptor::Mpris2RootAdaptor(Mpris2Service* service)
    : QDBusAbstractAdaptor(service)
    , m_service(service) {}

QStringList Mpris2RootAdaptor::supportedUriSchemes() const {
    return {
        QStringLiteral("http"),
        QStringLiteral("https"),
        QStringLiteral("file"),
    };
}

QStringList Mpris2RootAdaptor::supportedMimeTypes() const {
    return {
        QStringLiteral("audio/mpeg"),
        QStringLiteral("audio/flac"),
        QStringLiteral("audio/mp4"),
        QStringLiteral("audio/ogg"),
        QStringLiteral("audio/wav"),
        QStringLiteral("audio/x-wav"),
        QStringLiteral("audio/aac"),
        QStringLiteral("audio/opus"),
    };
}

void Mpris2RootAdaptor::Raise() {
    emit m_service->raiseRequested();
}

void Mpris2RootAdaptor::Quit() {
    emit m_service->quitRequested();
}

// ---------------------------------------------------------------------------
// Mpris2PlayerAdaptor
// ---------------------------------------------------------------------------
Mpris2PlayerAdaptor::Mpris2PlayerAdaptor(Mpris2Service* service)
    : QDBusAbstractAdaptor(service)
    , m_service(service) {}

QString Mpris2PlayerAdaptor::playbackStatus() const {
    return m_service->playbackStatus();
}

QString Mpris2PlayerAdaptor::loopStatus() const {
    return m_service->loopStatus();
}

void Mpris2PlayerAdaptor::setLoopStatus(const QString& status) {
    m_service->handleLoopStatusFromBus(status);
}

double Mpris2PlayerAdaptor::rate() const {
    return m_service->rate();
}

void Mpris2PlayerAdaptor::setRate(double rate) {
    m_service->handleRateFromBus(rate);
}

bool Mpris2PlayerAdaptor::shuffle() const {
    return m_service->shuffle();
}

void Mpris2PlayerAdaptor::setShuffle(bool shuffle) {
    m_service->handleShuffleFromBus(shuffle);
}

QVariantMap Mpris2PlayerAdaptor::metadata() const {
    return m_service->metadata();
}

double Mpris2PlayerAdaptor::volume() const {
    return m_service->volume();
}

void Mpris2PlayerAdaptor::setVolume(double volume) {
    m_service->handleVolumeFromBus(volume);
}

qlonglong Mpris2PlayerAdaptor::position() const {
    return m_service->positionUs();
}

bool Mpris2PlayerAdaptor::canGoNext() const {
    return m_service->canGoNext();
}

bool Mpris2PlayerAdaptor::canGoPrevious() const {
    return m_service->canGoPrevious();
}

bool Mpris2PlayerAdaptor::canPlay() const {
    return m_service->canPlay();
}

bool Mpris2PlayerAdaptor::canPause() const {
    return m_service->canPause();
}

bool Mpris2PlayerAdaptor::canSeek() const {
    return m_service->canSeek();
}

void Mpris2PlayerAdaptor::Next() {
    emit m_service->nextRequested();
}

void Mpris2PlayerAdaptor::Previous() {
    emit m_service->previousRequested();
}

void Mpris2PlayerAdaptor::Pause() {
    emit m_service->pauseRequested();
}

void Mpris2PlayerAdaptor::PlayPause() {
    emit m_service->playPauseRequested();
}

void Mpris2PlayerAdaptor::Stop() {
    emit m_service->stopRequested();
}

void Mpris2PlayerAdaptor::Play() {
    emit m_service->playRequested();
}

void Mpris2PlayerAdaptor::Seek(qlonglong offsetUs) {
    emit m_service->seekOffsetUsRequested(offsetUs);
}

void Mpris2PlayerAdaptor::SetPosition(const QDBusObjectPath& trackId, qlonglong posUs) {
    m_service->handleSetPositionFromBus(trackId, posUs);
}

void Mpris2PlayerAdaptor::OpenUri(const QString& uri) {
    emit m_service->openUriRequested(uri);
}

// ---------------------------------------------------------------------------
// Mpris2Service
// ---------------------------------------------------------------------------
Mpris2Service::Mpris2Service(QObject* parent, bool registerOnBus)
    : MediaControls(parent)
    , m_rootAdaptor(new Mpris2RootAdaptor(this))
    , m_playerAdaptor(new Mpris2PlayerAdaptor(this)) {
    if (!registerOnBus) {
        return;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }

    QString chosenName = QLatin1String(kServiceName);
    if (!bus.registerService(chosenName)) {
        chosenName = QStringLiteral("%1.instance%2")
                         .arg(QLatin1String(kServiceName))
                         .arg(QCoreApplication::applicationPid());
        if (!bus.registerService(chosenName)) {
            return;
        }
    }

    if (!bus.registerObject(QLatin1String(kObjectPath), this)) {
        bus.unregisterService(chosenName);
        return;
    }

    m_serviceName = chosenName;
    m_registered = true;
}

Mpris2Service::~Mpris2Service() {
    if (m_registered) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.isConnected()) {
            bus.unregisterObject(QLatin1String(kObjectPath));
            if (!m_serviceName.isEmpty()) {
                bus.unregisterService(m_serviceName);
            }
        }
        m_registered = false;
    }
}

QString Mpris2Service::playbackStatusString(PlaybackState state) {
    switch (state) {
        case PlaybackState::Loading:
        case PlaybackState::Playing:
            return QStringLiteral("Playing");
        case PlaybackState::Paused:
            return QStringLiteral("Paused");
        case PlaybackState::Stopped:
        case PlaybackState::Error:
            return QStringLiteral("Stopped");
    }
    return QStringLiteral("Stopped");
}

QString Mpris2Service::loopStatusString(QueueMode mode) {
    switch (mode) {
        case QueueMode::Single:
            return QStringLiteral("Track");
        case QueueMode::Cycle:
        case QueueMode::Infinity:
            return QStringLiteral("Playlist");
        case QueueMode::Shuffle:
        case QueueMode::Line:
            return QStringLiteral("None");
    }
    return QStringLiteral("None");
}

QueueMode Mpris2Service::queueModeFromLoopStatus(const QString& loopStatus, bool shuffle) {
    if (loopStatus == QLatin1String("Track")) {
        return QueueMode::Single;
    }
    if (loopStatus == QLatin1String("Playlist")) {
        return shuffle ? QueueMode::Shuffle : QueueMode::Cycle;
    }
    return shuffle ? QueueMode::Shuffle : QueueMode::Line;
}

QDBusObjectPath Mpris2Service::trackObjectPath(const SongItem& song) {
    const QString src = sourceKeyQ(song.resolvedSource());
    const qulonglong safeId = static_cast<qulonglong>(song.id);
    return QDBusObjectPath(QStringLiteral("/org/mpris/MediaPlayer2/arris/track/%1_%2").arg(src).arg(safeId));
}

QVariantMap Mpris2Service::buildMetadataMap(const SongItem& song,
                                            int64_t durationMs,
                                            const QString& artUrl) {
    QVariantMap meta;
    meta.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(trackObjectPath(song)));

    const int64_t resolvedDurationMs = durationMs > 0 ? durationMs : song.durationMs.value_or(0);
    if (resolvedDurationMs > 0) {
        meta.insert(QStringLiteral("mpris:length"), static_cast<qlonglong>(resolvedDurationMs * 1000));
    }

    QString resolvedArt = !artUrl.trimmed().isEmpty() ? artUrl.trimmed() : song.coverUrl().trimmed();
    if (!resolvedArt.isEmpty()) {
        if (!resolvedArt.contains(QLatin1String("://"))) {
            resolvedArt = QUrl::fromLocalFile(resolvedArt).toString();
        }
        meta.insert(QStringLiteral("mpris:artUrl"), resolvedArt);
    }

    meta.insert(QStringLiteral("xesam:title"), song.nameQ());

    QStringList artists;
    artists.reserve(static_cast<qsizetype>(song.artists.size()));
    for (const auto& artist : song.artists) {
        const QString name = artist.nameQ().trimmed();
        if (!name.isEmpty()) {
            artists.push_back(name);
        }
    }
    meta.insert(QStringLiteral("xesam:artist"), artists);

    const QString album = song.albumDisplay().trimmed();
    if (!album.isEmpty()) {
        meta.insert(QStringLiteral("xesam:album"), album);
    }

    return meta;
}

void Mpris2Service::updatePlaybackState(PlaybackState state) {
    const QString status = playbackStatusString(state);
    if (status == m_playbackStatus) {
        return;
    }
    m_playbackStatus = status;
    emitPropertiesChanged(QLatin1String(kPlayerInterface),
                          {{QStringLiteral("PlaybackStatus"), m_playbackStatus}});
}

void Mpris2Service::updateTrack(const SongItem& song, int64_t durationMs, const QString& artUrl) {
    m_currentTrackId = trackObjectPath(song);
    m_metadata = buildMetadataMap(song, durationMs, artUrl);
    emitPropertiesChanged(QLatin1String(kPlayerInterface),
                          {{QStringLiteral("Metadata"), m_metadata}});
}

void Mpris2Service::clearTrack() {
    m_currentTrackId = QDBusObjectPath();
    if (m_metadata.isEmpty()) {
        return;
    }
    m_metadata.clear();
    emitPropertiesChanged(QLatin1String(kPlayerInterface),
                          {{QStringLiteral("Metadata"), m_metadata}});
}

void Mpris2Service::updateDurationMs(int64_t durationMs) {
    if (durationMs <= 0 || m_metadata.isEmpty()) {
        return;
    }
    const qlonglong lenUs = static_cast<qlonglong>(durationMs * 1000);
    if (m_metadata.value(QStringLiteral("mpris:length")).toLongLong() == lenUs) {
        return;
    }
    m_metadata.insert(QStringLiteral("mpris:length"), lenUs);
    emitPropertiesChanged(QLatin1String(kPlayerInterface),
                          {{QStringLiteral("Metadata"), m_metadata}});
}

void Mpris2Service::updatePositionMs(int64_t positionMs) {
    m_positionUs = static_cast<qlonglong>(std::max<int64_t>(0, positionMs) * 1000);
}

void Mpris2Service::notifySeeked(int64_t positionMs) {
    m_positionUs = static_cast<qlonglong>(std::max<int64_t>(0, positionMs) * 1000);
    if (m_registered && m_playerAdaptor && QDBusConnection::sessionBus().isConnected()) {
        emit m_playerAdaptor->Seeked(m_positionUs);
    }
}

void Mpris2Service::updateVolume(int volumePercent) {
    updateVolume01(static_cast<double>(std::clamp(volumePercent, 0, 100)) / 100.0);
}

void Mpris2Service::updateVolume01(double volume01) {
    if (!std::isfinite(volume01)) {
        return;
    }
    const double clamped = std::clamp(volume01, 0.0, 1.0);
    if (std::abs(clamped - m_volume) < 1e-6) {
        return;
    }
    m_volume = clamped;
    emitPropertiesChanged(QLatin1String(kPlayerInterface),
                          {{QStringLiteral("Volume"), m_volume}});
}

void Mpris2Service::updateRate(double rate) {
    if (!std::isfinite(rate)) {
        return;
    }
    const double clamped = std::clamp(rate, 0.5, 2.0);
    if (std::abs(clamped - m_rate) < 1e-6) {
        return;
    }
    m_rate = clamped;
    emitPropertiesChanged(QLatin1String(kPlayerInterface),
                          {{QStringLiteral("Rate"), m_rate}});
}

void Mpris2Service::updateQueueMode(QueueMode mode) {
    updateLoopAndShuffle(loopStatusString(mode), mode == QueueMode::Shuffle);
}

void Mpris2Service::updateLoopAndShuffle(const QString& loopStatus, bool shuffle) {
    QVariantMap changed;
    if (loopStatus != m_loopStatus) {
        m_loopStatus = loopStatus;
        changed.insert(QStringLiteral("LoopStatus"), m_loopStatus);
    }
    if (shuffle != m_shuffle) {
        m_shuffle = shuffle;
        changed.insert(QStringLiteral("Shuffle"), m_shuffle);
    }
    if (!changed.isEmpty()) {
        emitPropertiesChanged(QLatin1String(kPlayerInterface), changed);
    }
}

void Mpris2Service::updateCapabilities(bool canGoNext,
                                       bool canGoPrevious,
                                       bool canPlay,
                                       bool canPause,
                                       bool canSeek) {
    QVariantMap changed;
    if (canGoNext != m_canGoNext) {
        m_canGoNext = canGoNext;
        changed.insert(QStringLiteral("CanGoNext"), m_canGoNext);
    }
    if (canGoPrevious != m_canGoPrevious) {
        m_canGoPrevious = canGoPrevious;
        changed.insert(QStringLiteral("CanGoPrevious"), m_canGoPrevious);
    }
    if (canPlay != m_canPlay) {
        m_canPlay = canPlay;
        changed.insert(QStringLiteral("CanPlay"), m_canPlay);
    }
    if (canPause != m_canPause) {
        m_canPause = canPause;
        changed.insert(QStringLiteral("CanPause"), m_canPause);
    }
    if (canSeek != m_canSeek) {
        m_canSeek = canSeek;
        changed.insert(QStringLiteral("CanSeek"), m_canSeek);
    }
    if (!changed.isEmpty()) {
        emitPropertiesChanged(QLatin1String(kPlayerInterface), changed);
    }
}

void Mpris2Service::emitPropertiesChanged(const QString& interfaceName,
                                          const QVariantMap& changedProps) {
    if (!m_registered || changedProps.isEmpty()) {
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusMessage sig = QDBusMessage::createSignal(
        QLatin1String(kObjectPath),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    sig << interfaceName << changedProps << QStringList{};
    bus.send(sig);
}

void Mpris2Service::handleLoopStatusFromBus(const QString& status) {
    if (status != QLatin1String("None") &&
        status != QLatin1String("Track") &&
        status != QLatin1String("Playlist")) {
        return;
    }
    if (!isSignalConnected(QMetaMethod::fromSignal(&Mpris2Service::loopStatusRequested))) {
        if (status != m_loopStatus) {
            m_loopStatus = status;
            emitPropertiesChanged(QLatin1String(kPlayerInterface),
                                  {{QStringLiteral("LoopStatus"), m_loopStatus}});
        }
        return;
    }
    emit loopStatusRequested(status);
}

void Mpris2Service::handleRateFromBus(double rate) {
    if (!std::isfinite(rate)) {
        return;
    }
    const double clamped = std::clamp(rate, 0.5, 2.0);
    if (std::abs(clamped - m_rate) >= 1e-6) {
        m_rate = clamped;
        emitPropertiesChanged(QLatin1String(kPlayerInterface),
                              {{QStringLiteral("Rate"), m_rate}});
    }
    emit rateRequested(m_rate);
}

void Mpris2Service::handleShuffleFromBus(bool shuffle) {
    if (!isSignalConnected(QMetaMethod::fromSignal(&Mpris2Service::shuffleRequested))) {
        if (shuffle != m_shuffle) {
            m_shuffle = shuffle;
            emitPropertiesChanged(QLatin1String(kPlayerInterface),
                                  {{QStringLiteral("Shuffle"), m_shuffle}});
        }
        return;
    }
    emit shuffleRequested(shuffle);
}

void Mpris2Service::handleVolumeFromBus(double volume01) {
    if (!std::isfinite(volume01)) {
        return;
    }
    const double clamped = std::clamp(volume01, 0.0, 1.0);
    if (std::abs(clamped - m_volume) >= 1e-6) {
        m_volume = clamped;
        emitPropertiesChanged(QLatin1String(kPlayerInterface),
                              {{QStringLiteral("Volume"), m_volume}});
    }
    emit volumeRequested(m_volume);
}

void Mpris2Service::handleSetPositionFromBus(const QDBusObjectPath& trackId, qlonglong posUs) {
    if (m_currentTrackId.path().isEmpty() || trackId.path() != m_currentTrackId.path()) {
        return;
    }
    if (posUs < 0) {
        return;
    }
    emit setPositionUsRequested(posUs);
}

} // namespace arris
