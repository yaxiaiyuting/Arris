#include "providers/TogetherClient.hpp"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace arris {

namespace {

constexpr size_t kMaxSnapshotMembers = 500;
constexpr size_t kMaxSnapshotQueue = 5000;
constexpr size_t kMaxPendingPings = 16;

int64_t nowMsUtc() {
    return QDateTime::currentMSecsSinceEpoch();
}

} // namespace

// ---------------------------------------------------------------------------
// RoomClock
// ---------------------------------------------------------------------------
bool RoomClock::recordSample(int64_t clientSendMs, int64_t serverMs, int64_t clientRecvMs) {
    const int64_t rtt = clientRecvMs - clientSendMs;
    return recordSampleWithRtt(rtt, serverMs, clientRecvMs);
}

bool RoomClock::recordSampleWithRtt(int64_t rttMs, int64_t serverMs, int64_t clientRecvEpochMs) {
    if (rttMs < 0 || rttMs > kMaxRttMs) return false;
    const int64_t midpoint = clientRecvEpochMs - (rttMs / 2);
    const int64_t offset = serverMs - midpoint;

    // Detect sudden wall-clock step: if the two newest consecutive samples agree closely with
    // each other while differing sharply from the current estimate, drop stale pre-step samples
    // instead of remaining pinned to an old min-RTT entry.
    if (samples_.size() >= 2) {
        const Sample& prev = samples_.back();
        const int64_t stepFromBest = std::abs(offset - bestOffsetMs_);
        const int64_t prevFromBest = std::abs(prev.offsetMs - bestOffsetMs_);
        const int64_t pairAgreement = std::abs(offset - prev.offsetMs);
        if (stepFromBest > 1500 && prevFromBest > 1500 && pairAgreement < 300) {
            Sample keptPrev = prev;
            samples_.clear();
            samples_.push_back(keptPrev);
        }
    }

    samples_.push_back(Sample{rttMs, offset});
    while (samples_.size() > kMaxSamples) {
        samples_.pop_front();
    }

    recompute();
    return true;
}

void RoomClock::recompute() {
    if (samples_.empty()) {
        bestOffsetMs_ = 0;
        bestRttMs_ = 0;
        return;
    }

    int64_t minRtt = samples_.front().rttMs;
    for (const auto& s : samples_) {
        if (s.rttMs < minRtt) minRtt = s.rttMs;
    }
    bestRttMs_ = minRtt;

    if (samples_.size() == 1) {
        bestOffsetMs_ = samples_[0].offsetMs;
        return;
    }
    if (samples_.size() == 2) {
        // Pick lower-RTT sample; break ties in favor of the more recent sample.
        bestOffsetMs_ = (samples_[1].rttMs <= samples_[0].rttMs)
            ? samples_[1].offsetMs
            : samples_[0].offsetMs;
        return;
    }

    // For >= 3 samples, take the median offset of the lowest-RTT subset (3 for 3..5, 5 for 6..8),
    // breaking RTT ties in favor of more recent samples.
    struct IndexedSample {
        int64_t rttMs;
        size_t idx;
        int64_t offsetMs;
    };
    std::vector<IndexedSample> ranked;
    ranked.reserve(samples_.size());
    for (size_t i = 0; i < samples_.size(); ++i) {
        ranked.push_back(IndexedSample{samples_[i].rttMs, i, samples_[i].offsetMs});
    }
    std::sort(ranked.begin(), ranked.end(), [](const IndexedSample& a, const IndexedSample& b) {
        if (a.rttMs != b.rttMs) return a.rttMs < b.rttMs;
        return a.idx > b.idx;
    });

    const size_t k = (ranked.size() >= 6) ? 5 : 3;
    std::vector<int64_t> offsets;
    offsets.reserve(k);
    for (size_t i = 0; i < k; ++i) {
        offsets.push_back(ranked[i].offsetMs);
    }
    std::sort(offsets.begin(), offsets.end());
    bestOffsetMs_ = offsets[k / 2];
}

void RoomClock::reset() {
    samples_.clear();
    bestOffsetMs_ = 0;
    bestRttMs_ = 0;
}

// ---------------------------------------------------------------------------
// PlayStateFilter
// ---------------------------------------------------------------------------
std::optional<bool> PlayStateFilter::observe(bool rawPlaying) noexcept {
    if (rawPlaying == stablePlaying_) {
        pendingState_.reset();
        pendingCount_ = 0;
        return std::nullopt;
    }
    if (pendingState_ && *pendingState_ == rawPlaying) {
        ++pendingCount_;
    } else {
        pendingState_ = rawPlaying;
        pendingCount_ = 1;
    }
    if (pendingCount_ >= 2) {
        stablePlaying_ = rawPlaying;
        pendingState_.reset();
        pendingCount_ = 0;
        return stablePlaying_;
    }
    return std::nullopt;
}

void PlayStateFilter::reset(bool playing) noexcept {
    stablePlaying_ = playing;
    pendingState_.reset();
    pendingCount_ = 0;
}

// ---------------------------------------------------------------------------
// TogetherClient
// ---------------------------------------------------------------------------
TogetherClient::TogetherClient(QString relayBaseUrl, QObject* parent)
    : QObject(parent)
    , relayBaseUrl_(normalizeBaseUrl(relayBaseUrl.isEmpty()
                                         ? QString::fromLatin1(kDefaultRelayBaseUrl)
                                         : relayBaseUrl)) {
    monoTimer_.start();

    keepaliveTimer_.setInterval(kPingKeepaliveIntervalMs);
    keepaliveTimer_.setSingleShot(false);
    connect(&keepaliveTimer_, &QTimer::timeout, this, [this]() {
        if (!destroying_ && transportMode_ == TogetherTransportMode::Relay &&
            socket_.state() == QAbstractSocket::ConnectedState) {
            socket_.ping();
        }
    });

    clockPingTimer_.setInterval(kMemberClockPingIntervalMs);
    clockPingTimer_.setSingleShot(false);
    connect(&clockPingTimer_, &QTimer::timeout, this, [this]() {
        if (destroying_ || isHost_) return;
        const bool wsReady = (transportMode_ == TogetherTransportMode::Relay &&
                              socket_.state() == QAbstractSocket::ConnectedState);
        const bool lanReady = (transportMode_ == TogetherTransportMode::Lan &&
                               lanClientSocket_ &&
                               lanClientSocket_->state() == QAbstractSocket::ConnectedState);
        if (wsReady || lanReady) {
            sendClockPing();
        }
    });

    connectTimeoutTimer_.setInterval(kConnectTimeoutMs);
    connectTimeoutTimer_.setSingleShot(true);
}

TogetherClient::~TogetherClient() {
    destroying_ = true;
    manualLeave_ = true;
    ++connGen_;
    keepaliveTimer_.stop();
    clockPingTimer_.stop();
    connectTimeoutTimer_.stop();
    pendingCreateCallback_ = nullptr;

    socket_.disconnect(this);
    nam_.disconnect(this);
    closeLanResources(/*notifyPeersHostLeft=*/false);

    const auto replies = activeReplies_;
    activeReplies_.clear();
    for (QNetworkReply* reply : replies) {
        if (!reply) continue;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }

    socket_.abort();
}

void TogetherClient::setRelayBaseUrl(const QString& url) {
    relayBaseUrl_ = normalizeBaseUrl(url.isEmpty()
                                         ? QString::fromLatin1(kDefaultRelayBaseUrl)
                                         : url);
}

QString TogetherClient::normalizeBaseUrl(const QString& baseUrl) {
    QString s = baseUrl.trimmed();
    if (s.isEmpty()) return QString::fromLatin1(kDefaultRelayBaseUrl);

    if (!s.contains(QStringLiteral("://"))) {
        s = QStringLiteral("https://") + s;
    }

    QUrl u(s);
    const QString scheme = u.scheme().trimmed().toLower();
    if (scheme == QStringLiteral("wss")) {
        u.setScheme(QStringLiteral("https"));
    } else if (scheme == QStringLiteral("ws")) {
        u.setScheme(QStringLiteral("http"));
    } else if (scheme != QStringLiteral("https") && scheme != QStringLiteral("http")) {
        return QString::fromLatin1(kDefaultRelayBaseUrl);
    }

    if (!u.isValid() || u.host().trimmed().isEmpty()) {
        return QString::fromLatin1(kDefaultRelayBaseUrl);
    }

    u.setQuery(QString{});
    u.setFragment(QString{});
    QString path = u.path();
    while (path.endsWith(QLatin1Char('/'))) path.chop(1);
    u.setPath(path);

    QString normalized = u.toString(QUrl::RemoveQuery | QUrl::RemoveFragment);
    while (normalized.endsWith(QLatin1Char('/'))) normalized.chop(1);
    return normalized.isEmpty() ? QString::fromLatin1(kDefaultRelayBaseUrl) : normalized;
}

QString TogetherClient::generateSecret() {
    QByteArray bytes(16, Qt::Uninitialized);
    auto* rng = QRandomGenerator::system();
    for (int i = 0; i < 4; ++i) {
        const quint32 v = rng->generate();
        bytes[i * 4 + 0] = static_cast<char>((v >> 24) & 0xFF);
        bytes[i * 4 + 1] = static_cast<char>((v >> 16) & 0xFF);
        bytes[i * 4 + 2] = static_cast<char>((v >> 8) & 0xFF);
        bytes[i * 4 + 3] = static_cast<char>(v & 0xFF);
    }
    return QString::fromLatin1(bytes.toHex()); // 32 lowercase hex chars
}

QString TogetherClient::deriveRoomId(const QString& secret) {
    const QByteArray digest =
        QCryptographicHash::hash(secret.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toHex().left(24));
}

QUrl TogetherClient::toWebSocketUrl(const QString& baseUrl,
                                    const QString& roomId,
                                    const QString& role,
                                    const QString& nickname) {
    QUrl url(normalizeBaseUrl(baseUrl));
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("https")) url.setScheme(QStringLiteral("wss"));
    else if (scheme == QStringLiteral("http")) url.setScheme(QStringLiteral("ws"));
    else url.setScheme(QStringLiteral("wss"));

    const QString basePath = url.path(QUrl::FullyEncoded);
    const QString encodedRoomId = QString::fromUtf8(QUrl::toPercentEncoding(roomId.trimmed()));
    url.setPath(basePath + QStringLiteral("/room/") + encodedRoomId, QUrl::StrictMode);

    QUrlQuery q;
    q.addQueryItem(QStringLiteral("role"), role);
    q.addQueryItem(QStringLiteral("name"), nickname);
    url.setQuery(q);
    return url;
}

int64_t TogetherClient::estimatedServerNowMs() const {
    return clock_.toServerMs(nowMsUtc());
}

void TogetherClient::scanRooms(ScanRoomsCallback callback) {
    if (destroying_) {
        if (callback) callback({}, QStringLiteral("cancelled"));
        return;
    }
    const QUrl url(normalizeBaseUrl(relayBaseUrl_) + QStringLiteral("/rooms"));
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(3);
    req.setTransferTimeout(10000);

    auto* reply = nam_.get(req);
    activeReplies_.insert(reply);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, callback = std::move(callback)]() {
                activeReplies_.remove(reply);
                const bool ok = (reply->error() == QNetworkReply::NoError);
                const QString err = reply->errorString();
                const QByteArray body = ok ? reply->read(kMaxRoomsResponseBytes + 1) : QByteArray{};
                reply->deleteLater();
                if (destroying_) return;

                if (!ok) {
                    appendLog(QStringLiteral("scanRooms failed: %1").arg(err));
                    if (callback) callback({}, err);
                    return;
                }
                if (body.size() > kMaxRoomsResponseBytes) {
                    const QString tooLarge = QStringLiteral("rooms response too large");
                    appendLog(QStringLiteral("scanRooms failed: %1").arg(tooLarge));
                    if (callback) callback({}, tooLarge);
                    return;
                }
                const auto rooms = parseRoomsResponse(body);
                appendLog(QStringLiteral("scanRooms ok count=%1").arg(rooms.size()));
                if (callback) callback(rooms, {});
            });
}

void TogetherClient::failPendingCreate(const QString& reason) {
    if (!pendingCreateCallback_) return;
    auto cb = std::move(pendingCreateCallback_);
    pendingCreateCallback_ = nullptr;
    cb(false, {}, reason);
}

QString TogetherClient::preferredLanAddress(const QStringList& ipv4s) {
    // Match Android RoomLink.Lan.preferredAddress: prefer Tailscale 100.64.0.0/10,
    // then RFC1918 LAN IPv4 addresses.
    for (const QString& ip : ipv4s) {
        const auto parts = ip.split(QLatin1Char('.'));
        if (parts.size() != 4) continue;
        bool okA = false, okB = false;
        const int a = parts[0].toInt(&okA);
        const int b = parts[1].toInt(&okB);
        if (okA && okB && a == 100 && b >= 64 && b <= 127) {
            return ip;
        }
    }
    for (const QString& ip : ipv4s) {
        if (ip.startsWith(QStringLiteral("192.168.")) || ip.startsWith(QStringLiteral("10."))) {
            return ip;
        }
        const auto parts = ip.split(QLatin1Char('.'));
        if (parts.size() == 4) {
            bool okA = false, okB = false;
            const int a = parts[0].toInt(&okA);
            const int b = parts[1].toInt(&okB);
            if (okA && okB && a == 172 && b >= 16 && b <= 31) {
                return ip;
            }
        }
    }
    return {};
}

QString TogetherClient::friendlyCloseReason(int code, const QString& rawReason) {
    const QString r = rawReason.trimmed();
    if (code == -1) return QStringLiteral("连不上中继（网络被重置或超时）");
    if (code == 1000) return QStringLiteral("已退出房间");
    if (r == QStringLiteral("host-left") || r == QStringLiteral("host_left") || code == 404) return QStringLiteral("房主已离开或房间不存在");
    if (code == 403) return QStringLiteral("房主凭据无效，请重新建房");
    if (code == 409) return QStringLiteral("该房间已有房主");
    if (code == 429 || code == 4001) return QStringLiteral("房间已满");
    if (r.isEmpty()) return QStringLiteral("连接已断开");
    return QStringLiteral("断开（%1）").arg(r.left(48));
}

QStringList TogetherClient::localIpv4Addresses() const {
    QStringList out;
    const auto ifaces = QNetworkInterface::allInterfaces();
    for (const auto& iface : ifaces) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || flags.testFlag(QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const auto& entry : iface.addressEntries()) {
            const auto ip = entry.ip();
            if (ip.protocol() == QAbstractSocket::IPv4Protocol && !ip.isLoopback()) {
                out.push_back(ip.toString());
            }
        }
    }
    return out;
}

QString TogetherClient::invitation() const {
    if (!inRoom_) return {};
    if (transportMode_ == TogetherTransportMode::Lan) {
        return lanInvitation_;
    }
    return roomId_;
}

void TogetherClient::setStatusNote(const QString& text) {
    setStatusTextInternal(text);
}

void TogetherClient::setStatusTextInternal(const QString& text) {
    if (statusText_ == text) return;
    statusText_ = text;
    if (!destroying_) {
        emit statusTextChanged(statusText_);
    }
}

void TogetherClient::closeLanResources(bool notifyPeersHostLeft) {
    if (!lanPeers_.isEmpty()) {
        const QByteArray closedMsg = QByteArrayLiteral("{\"t\":\"closed\",\"reason\":\"host-left\"}\n");
        const auto peers = lanPeers_;
        lanPeers_.clear();
        lanPeerBuffers_.clear();
        lanPeerNames_.clear();
        for (QTcpSocket* peer : peers) {
            if (!peer) continue;
            peer->disconnect(this);
            if (notifyPeersHostLeft && peer->state() == QAbstractSocket::ConnectedState) {
                peer->write(closedMsg);
                peer->flush();
            }
            peer->disconnectFromHost();
            peer->deleteLater();
        }
    } else {
        lanPeerBuffers_.clear();
        lanPeerNames_.clear();
    }

    if (lanServer_) {
        lanServer_->disconnect(this);
        lanServer_->close();
        lanServer_->deleteLater();
        lanServer_ = nullptr;
    }

    if (lanClientSocket_) {
        lanClientSocket_->disconnect(this);
        lanClientSocket_->abort();
        lanClientSocket_->deleteLater();
        lanClientSocket_ = nullptr;
    }
    lanClientBuffer_.clear();
}

void TogetherClient::createRoom(const QString& nickname, CreateRoomCallback callback) {
    leaveRoom();
    const uint64_t gen = ++connGen_;
    manualLeave_ = false;
    transportMode_ = TogetherTransportMode::Relay;
    hostSecret_ = generateSecret();
    roomId_ = deriveRoomId(hostSecret_);
    lanInvitation_.clear();
    hostNickname_ = nickname.trimmed().isEmpty() ? QStringLiteral("房主") : nickname.trimmed();
    isHost_ = true;
    memberCount_ = 1;
    clock_.reset();
    pendingPingMonoMs_.clear();
    pendingCreateCallback_ = std::move(callback);

    setStatusTextInternal(QStringLiteral("连接中…"));
    const QUrl wsUrl = toWebSocketUrl(relayBaseUrl_, roomId_, QStringLiteral("host"), hostNickname_);
    appendLog(QStringLiteral("creating room=%1").arg(roomId_));
    connectSocket(wsUrl, hostSecret_, gen);
}

void TogetherClient::joinRoom(const QString& roomId, const QString& nickname) {
    const QString cleanedId = roomId.trimmed();
    if (cleanedId.isEmpty()) {
        appendLog(QStringLiteral("joinRoom ignored: empty roomId"));
        return;
    }
    leaveRoom();
    const uint64_t gen = ++connGen_;
    manualLeave_ = false;
    transportMode_ = TogetherTransportMode::Relay;
    hostSecret_.clear();
    roomId_ = cleanedId;
    lanInvitation_.clear();
    isHost_ = false;
    memberCount_ = 0;
    clock_.reset();
    pendingPingMonoMs_.clear();

    setStatusTextInternal(QStringLiteral("连接中…"));
    const QString nick = nickname.trimmed().isEmpty() ? QStringLiteral("成员") : nickname.trimmed();
    const QUrl wsUrl = toWebSocketUrl(relayBaseUrl_, roomId_, QStringLiteral("member"), nick);
    appendLog(QStringLiteral("joining room=%1").arg(roomId_));
    connectSocket(wsUrl, {}, gen);
}

QString TogetherClient::createLanRoom(const QString& nickname, quint16 port) {
    leaveRoom();
    ++connGen_;
    manualLeave_ = false;
    transportMode_ = TogetherTransportMode::Lan;
    hostSecret_.clear();
    hostNickname_ = nickname.trimmed().isEmpty() ? QStringLiteral("房主") : nickname.trimmed();
    clock_.reset();
    pendingPingMonoMs_.clear();

    auto* server = new QTcpServer(this);
    if (!server->listen(QHostAddress::AnyIPv4, port)) {
        const QString err = server->errorString();
        server->deleteLater();
        appendLog(QStringLiteral("LAN create failed: %1").arg(err));
        setStatusTextInternal(QStringLiteral("局域网房间启动失败：%1").arg(err));
        return {};
    }

    lanServer_ = server;
    const quint16 boundPort = server->serverPort();
    QString hostIp = preferredLanAddress(localIpv4Addresses());
    if (hostIp.isEmpty()) {
        hostIp = QStringLiteral("127.0.0.1");
    }
    lanInvitation_ = QStringLiteral("%1:%2").arg(hostIp).arg(boundPort);
    roomId_ = QStringLiteral("LAN");
    isHost_ = true;
    inRoom_ = true;
    memberCount_ = 1;

    connect(server, &QTcpServer::newConnection, this, [this]() {
        if (destroying_ || !lanServer_) return;
        while (QTcpSocket* peer = lanServer_->nextPendingConnection()) {
            lanPeers_.insert(peer);
            lanPeerBuffers_.insert(peer, {});
            memberCount_ = 1 + static_cast<int>(lanPeers_.size());
            appendLog(QStringLiteral("LAN peer connected (%1:%2) members=%3")
                          .arg(peer->peerAddress().toString())
                          .arg(peer->peerPort())
                          .arg(memberCount_));

            QJsonObject presence;
            presence[QStringLiteral("t")] = QStringLiteral("presence");
            presence[QStringLiteral("role")] = QStringLiteral("host");
            presence[QStringLiteral("name")] = hostNickname_;
            presence[QStringLiteral("members")] = memberCount_;
            const QByteArray line = QJsonDocument(presence).toJson(QJsonDocument::Compact) + '\n';
            peer->write(line);
            peer->flush();

            connect(peer, &QTcpSocket::readyRead, this, [this, peer]() {
                handleLanPeerReadyRead(peer);
            });
            connect(peer, &QTcpSocket::disconnected, this, [this, peer]() {
                handleLanPeerDisconnected(peer);
            });

            emit roomStateChanged();
            emit memberJoined(QStringLiteral("成员"));
        }
    });

    appendLog(QStringLiteral("LAN room created %1").arg(lanInvitation_));
    setStatusTextInternal(QStringLiteral("局域网房间：%1（同一 Wi-Fi / 热点可加入）").arg(lanInvitation_));
    emit sessionChanged(true, true, roomId_);
    emit roomStateChanged();
    return lanInvitation_;
}

bool TogetherClient::joinLanRoom(const QString& address, const QString& nickname) {
    const QString trimmed = address.trimmed();
    const int colonIdx = trimmed.lastIndexOf(QLatin1Char(':'));
    if (colonIdx <= 0 || colonIdx + 1 >= trimmed.size()) {
        setStatusTextInternal(QStringLiteral("地址格式应为 IP:端口"));
        return false;
    }
    const QString host = trimmed.left(colonIdx).trimmed();
    bool portOk = false;
    const quint16 port = trimmed.mid(colonIdx + 1).trimmed().toUShort(&portOk);
    if (host.isEmpty() || !portOk || port == 0) {
        setStatusTextInternal(QStringLiteral("地址格式应为 IP:端口"));
        return false;
    }

    leaveRoom();
    const uint64_t gen = ++connGen_;
    manualLeave_ = false;
    transportMode_ = TogetherTransportMode::Lan;
    hostSecret_.clear();
    roomId_ = QStringLiteral("LAN");
    lanInvitation_ = QStringLiteral("%1:%2").arg(host).arg(port);
    isHost_ = false;
    memberCount_ = 0;
    clock_.reset();
    pendingPingMonoMs_.clear();

    auto* client = new QTcpSocket(this);
    lanClientSocket_ = client;
    lanClientBuffer_.clear();

    setStatusTextInternal(QStringLiteral("连接 %1 …").arg(lanInvitation_));
    appendLog(QStringLiteral("joining LAN room %1").arg(lanInvitation_));

    connectTimeoutTimer_.disconnect(this);
    connect(&connectTimeoutTimer_, &QTimer::timeout, this, [this, gen]() {
        if (destroying_ || gen != connGen_ || inRoom_) return;
        const QString err = QStringLiteral("连接局域网房间超时");
        appendLog(QStringLiteral("ws error: %1").arg(err));
        ++connGen_;
        closeLanResources(false);
        const bool hadState = inRoom_ || !roomId_.isEmpty() || isHost_ || memberCount_ != 0;
        resetRoomState();
        setStatusTextInternal(err);
        if (hadState) emit roomStateChanged();
    });

    connect(client, &QTcpSocket::connected, this, [this, gen, nickname]() {
        if (destroying_ || gen != connGen_) return;
        connectTimeoutTimer_.stop();
        const bool wasInRoom = inRoom_;
        inRoom_ = true;
        const QString nick = nickname.trimmed().isEmpty() ? QStringLiteral("成员") : nickname.trimmed();
        QJsonObject hello;
        hello[QStringLiteral("t")] = QStringLiteral("presence");
        hello[QStringLiteral("role")] = QStringLiteral("member");
        hello[QStringLiteral("name")] = nick;
        hello[QStringLiteral("members")] = 1;
        sendRawJson(QJsonDocument(hello).toJson(QJsonDocument::Compact));

        sendClockPing();
        clockPingTimer_.start();
        setStatusTextInternal(QStringLiteral("已加入局域网 %1").arg(lanInvitation_));
        appendLog(QStringLiteral("LAN connected %1").arg(lanInvitation_));
        if (!wasInRoom) {
            emit sessionChanged(true, false, roomId_);
        }
        emit roomStateChanged();
    });

    connect(client, &QTcpSocket::readyRead, this, [this, gen]() {
        if (destroying_ || gen != connGen_) return;
        handleLanClientReadyRead();
    });

    connect(client, &QTcpSocket::errorOccurred, this, [this, gen](QAbstractSocket::SocketError) {
        if (destroying_ || gen != connGen_ || !lanClientSocket_) return;
        const QString err = lanClientSocket_->errorString();
        appendLog(QStringLiteral("ws error: %1").arg(err));
        if (!inRoom_) {
            connectTimeoutTimer_.stop();
            closeLanResources(false);
            resetRoomState();
            setStatusTextInternal(friendlyCloseReason(-1, err));
            emit roomStateChanged();
        }
    });

    connect(client, &QTcpSocket::disconnected, this, [this, gen]() {
        if (destroying_ || gen != connGen_) return;
        const bool wasInRoom = inRoom_;
        const bool wasManual = manualLeave_;
        const QString reason = friendlyCloseReason(0, QStringLiteral("disconnected"));
        clockPingTimer_.stop();
        connectTimeoutTimer_.stop();
        pendingPingMonoMs_.clear();
        closeLanResources(false);
        resetRoomState();
        appendLog(QStringLiteral("LAN disconnected"));
        if (!wasManual) setStatusTextInternal(reason);
        if (wasInRoom) emit sessionChanged(false, false, {});
        emit roomStateChanged();
        if (wasInRoom && !wasManual) emit roomClosed(reason);
    });

    connectTimeoutTimer_.start();
    client->connectToHost(host, port);
    return true;
}

void TogetherClient::leaveRoom() {
    ++connGen_;
    manualLeave_ = true;
    keepaliveTimer_.stop();
    clockPingTimer_.stop();
    connectTimeoutTimer_.stop();
    pendingPingMonoMs_.clear();

    const bool wasInRoom = inRoom_;
    const bool notifyHostLeft = (transportMode_ == TogetherTransportMode::Lan && isHost_);
    closeLanResources(notifyHostLeft);

    socket_.disconnect(this);
    if (socket_.state() != QAbstractSocket::UnconnectedState) {
        socket_.close();
    }

    const bool changed = inRoom_ || !roomId_.isEmpty() || isHost_ || memberCount_ != 0;
    resetRoomState();
    failPendingCreate(QStringLiteral("cancelled"));
    if (changed && !destroying_) {
        appendLog(QStringLiteral("left room"));
        setStatusTextInternal({});
        if (wasInRoom) {
            emit sessionChanged(false, false, {});
        }
        emit roomStateChanged();
    }
}

void TogetherClient::sendRawJson(const QByteArray& compactJson) {
    if (destroying_) return;
    if (transportMode_ == TogetherTransportMode::Relay) {
        if (socket_.state() == QAbstractSocket::ConnectedState) {
            socket_.sendTextMessage(QString::fromUtf8(compactJson));
        }
        return;
    }
    // LAN mode: newline-delimited JSON
    QByteArray line = compactJson;
    line.append('\n');
    if (isHost_) {
        const auto peers = lanPeers_;
        for (QTcpSocket* peer : peers) {
            if (peer && peer->state() == QAbstractSocket::ConnectedState) {
                peer->write(line);
                peer->flush();
            }
        }
    } else if (lanClientSocket_ && lanClientSocket_->state() == QAbstractSocket::ConnectedState) {
        lanClientSocket_->write(line);
        lanClientSocket_->flush();
    }
}

void TogetherClient::sendSnapshot(const TogetherSnapshot& snapshot) {
    if (destroying_ || !inRoom_) return;
    QJsonObject msg;
    msg[QStringLiteral("t")] = QStringLiteral("snapshot");
    msg[QStringLiteral("state")] = serializeSnapshot(snapshot);
    sendRawJson(QJsonDocument(msg).toJson(QJsonDocument::Compact));
}

void TogetherClient::connectSocket(const QUrl& wsUrl, const QString& bearerSecret, uint64_t gen) {
    socket_.disconnect(this);
    connectTimeoutTimer_.disconnect(this);
    if (socket_.state() != QAbstractSocket::UnconnectedState) {
        socket_.abort();
    }

    connect(&connectTimeoutTimer_, &QTimer::timeout, this, [this, gen]() {
        if (destroying_ || gen != connGen_ || inRoom_) return;
        const QString err = friendlyCloseReason(-1, QStringLiteral("connection timeout"));
        appendLog(QStringLiteral("ws error: %1").arg(err));
        ++connGen_;
        socket_.disconnect(this);
        socket_.abort();
        const bool hadState = inRoom_ || !roomId_.isEmpty() || isHost_ || memberCount_ != 0;
        resetRoomState();
        setStatusTextInternal(err);
        failPendingCreate(err);
        if (hadState) {
            emit roomStateChanged();
        }
    });

    connect(&socket_, &QWebSocket::connected, this, [this, gen]() {
        if (destroying_ || gen != connGen_) return;
        connectTimeoutTimer_.stop();
        const bool wasInRoom = inRoom_;
        inRoom_ = true;
        keepaliveTimer_.start();
        if (!isHost_) {
            sendClockPing();
            clockPingTimer_.start();
            setStatusTextInternal(QStringLiteral("已加入房间 %1").arg(roomId_));
        } else {
            setStatusTextInternal(QStringLiteral("已创建房间 %1").arg(roomId_));
        }
        appendLog(QStringLiteral("connected room=%1 role=%2")
                      .arg(roomId_, isHost_ ? QStringLiteral("host") : QStringLiteral("member")));
        if (pendingCreateCallback_) {
            auto cb = std::move(pendingCreateCallback_);
            pendingCreateCallback_ = nullptr;
            cb(true, roomId_, {});
        }
        if (!wasInRoom) {
            emit sessionChanged(true, isHost_, roomId_);
        }
        emit roomStateChanged();
    });

    connect(&socket_, &QWebSocket::disconnected, this, [this, gen]() {
        if (destroying_ || gen != connGen_) return;
        const bool wasInRoom = inRoom_;
        const bool wasManual = manualLeave_;
        const bool hadState = inRoom_ || !roomId_.isEmpty() || isHost_ || memberCount_ != 0;
        const int closeCode = static_cast<int>(socket_.closeCode());
        const QString rawReason = socket_.closeReason();
        const QString reason = friendlyCloseReason(closeCode == 0 ? -1 : closeCode, rawReason);
        keepaliveTimer_.stop();
        clockPingTimer_.stop();
        connectTimeoutTimer_.stop();
        pendingPingMonoMs_.clear();
        resetRoomState();
        if (!wasManual) setStatusTextInternal(reason);
        failPendingCreate(reason);
        appendLog(QStringLiteral("disconnected code=%1 reason=%2").arg(closeCode).arg(rawReason));
        if (wasInRoom) {
            emit sessionChanged(false, false, {});
        }
        if (hadState) {
            emit roomStateChanged();
        }
        if (wasInRoom && !wasManual) {
            emit roomClosed(reason);
        }
    });

    connect(&socket_, &QWebSocket::textMessageReceived, this,
            [this, gen](const QString& message) {
                if (destroying_ || gen != connGen_) return;
                handleTextMessage(message);
            });

    connect(&socket_, &QWebSocket::errorOccurred, this,
            [this, gen](QAbstractSocket::SocketError) {
                if (destroying_ || gen != connGen_) return;
                const QString err = socket_.errorString();
                appendLog(QStringLiteral("ws error: %1").arg(err));
                if (!inRoom_) {
                    connectTimeoutTimer_.stop();
                    setStatusTextInternal(friendlyCloseReason(-1, err));
                    failPendingCreate(err);
                }
            });

    QNetworkRequest req(wsUrl);
    req.setRawHeader("User-Agent", kUserAgent);
    if (!bearerSecret.isEmpty()) {
        req.setRawHeader("Authorization", (QStringLiteral("Bearer ") + bearerSecret).toUtf8());
    }
    connectTimeoutTimer_.start();
    socket_.open(req);
}

void TogetherClient::handleLanPeerReadyRead(QTcpSocket* peer) {
    if (destroying_ || !peer) return;
    QByteArray& buf = lanPeerBuffers_[peer];
    buf.append(peer->readAll());
    if (buf.size() > kMaxMessageBytes) {
        buf.clear();
        return;
    }
    while (true) {
        const qsizetype nl = buf.indexOf('\n');
        if (nl < 0) break;
        const QByteArray line = buf.left(nl).trimmed();
        buf.remove(0, nl + 1);
        if (line.isEmpty()) continue;

        // If this is a ping or presence, handle directly so pong goes back to the requesting peer.
        QJsonParseError err{};
        const auto doc = QJsonDocument::fromJson(line, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) continue;
        const auto obj = doc.object();
        const QString type = obj.value(QStringLiteral("t")).toString(obj.value(QStringLiteral("type")).toString());
        if (type == QStringLiteral("ping") && isHost_) {
            const int64_t t0 = obj.value(QStringLiteral("t0")).toInteger(-1);
            if (t0 > 0 && peer->state() == QAbstractSocket::ConnectedState) {
                QJsonObject pong;
                pong[QStringLiteral("t")] = QStringLiteral("pong");
                pong[QStringLiteral("t0")] = static_cast<qint64>(t0);
                pong[QStringLiteral("tr")] = static_cast<qint64>(nowMsUtc());
                peer->write(QJsonDocument(pong).toJson(QJsonDocument::Compact) + '\n');
                peer->flush();
            }
            continue;
        }
        if (type == QStringLiteral("presence") && !obj.value(QStringLiteral("left")).toBool(false)) {
            const QString name = obj.value(QStringLiteral("name")).toString();
            if (!name.isEmpty()) {
                lanPeerNames_[peer] = name;
            }
            const int count = 1 + static_cast<int>(lanPeers_.size());
            memberCount_ = count;
            QJsonObject broadcast;
            broadcast[QStringLiteral("t")] = QStringLiteral("presence");
            broadcast[QStringLiteral("role")] = QStringLiteral("member");
            broadcast[QStringLiteral("name")] = name;
            broadcast[QStringLiteral("members")] = count;
            sendRawJson(QJsonDocument(broadcast).toJson(QJsonDocument::Compact));
            emit roomStateChanged();
            emit memberJoined(name);
            continue;
        }
        handleTextMessage(QString::fromUtf8(line));
    }
}

void TogetherClient::handleLanPeerDisconnected(QTcpSocket* peer) {
    if (!peer) return;
    const QString name = lanPeerNames_.take(peer);
    lanPeers_.remove(peer);
    lanPeerBuffers_.remove(peer);
    peer->disconnect(this);
    peer->deleteLater();
    if (destroying_) return;

    memberCount_ = 1 + static_cast<int>(lanPeers_.size());
    appendLog(QStringLiteral("LAN peer left members=%1").arg(memberCount_));
    QJsonObject presence;
    presence[QStringLiteral("t")] = QStringLiteral("presence");
    presence[QStringLiteral("role")] = QStringLiteral("member");
    presence[QStringLiteral("name")] = name;
    presence[QStringLiteral("members")] = memberCount_;
    presence[QStringLiteral("left")] = true;
    sendRawJson(QJsonDocument(presence).toJson(QJsonDocument::Compact));
    emit roomStateChanged();
}

void TogetherClient::handleLanClientReadyRead() {
    if (destroying_ || !lanClientSocket_) return;
    lanClientBuffer_.append(lanClientSocket_->readAll());
    if (lanClientBuffer_.size() > kMaxMessageBytes) {
        lanClientBuffer_.clear();
        return;
    }
    while (true) {
        const qsizetype nl = lanClientBuffer_.indexOf('\n');
        if (nl < 0) break;
        const QByteArray line = lanClientBuffer_.left(nl).trimmed();
        lanClientBuffer_.remove(0, nl + 1);
        if (!line.isEmpty()) {
            handleTextMessage(QString::fromUtf8(line));
        }
    }
}

void TogetherClient::sendClockPing() {
    if (destroying_ || !inRoom_) return;
    const int64_t t0 = nowMsUtc();
    if (pendingPingMonoMs_.size() >= static_cast<qsizetype>(kMaxPendingPings)) {
        pendingPingMonoMs_.clear();
    }
    pendingPingMonoMs_.insert(t0, monoTimer_.elapsed());

    QJsonObject msg;
    msg[QStringLiteral("t")] = QStringLiteral("ping");
    msg[QStringLiteral("t0")] = static_cast<qint64>(t0);
    sendRawJson(QJsonDocument(msg).toJson(QJsonDocument::Compact));
}

void TogetherClient::handleTextMessage(const QString& message) {
    if (message.size() > kMaxMessageBytes) {
        appendLog(QStringLiteral("ignored oversized ws message (%1 chars)").arg(message.size()));
        return;
    }
    const QByteArray utf8 = message.toUtf8();
    if (utf8.size() > kMaxMessageBytes) {
        appendLog(QStringLiteral("ignored oversized ws message (%1 bytes)").arg(utf8.size()));
        return;
    }

    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(utf8, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return;
    const auto obj = doc.object();
    const QString type = obj.value(QStringLiteral("t")).toString(
        obj.value(QStringLiteral("type")).toString());

    if (type == QStringLiteral("ping")) {
        if (!isHost_) return;
        const int64_t t0 = obj.value(QStringLiteral("t0")).toInteger(-1);
        if (t0 > 0) {
            QJsonObject pong;
            pong[QStringLiteral("t")] = QStringLiteral("pong");
            pong[QStringLiteral("t0")] = static_cast<qint64>(t0);
            pong[QStringLiteral("tr")] = static_cast<qint64>(nowMsUtc());
            sendRawJson(QJsonDocument(pong).toJson(QJsonDocument::Compact));
        }
        return;
    }

    if (type == QStringLiteral("pong")) {
        if (isHost_) return;
        const int64_t t0 = obj.value(QStringLiteral("t0")).toInteger(-1);
        const int64_t serverMs = obj.value(QStringLiteral("tr"))
                                     .toInteger(obj.value(QStringLiteral("serverMs"))
                                                    .toInteger(obj.value(QStringLiteral("ts")).toInteger(-1)));
        const int64_t t1Epoch = nowMsUtc();
        const int64_t prevOffset = clock_.offsetMs();
        const bool hadPrev = clock_.hasOffset();
        bool recorded = false;
        if (t0 > 0 && serverMs > 0) {
            const auto monoIt = pendingPingMonoMs_.find(t0);
            if (monoIt != pendingPingMonoMs_.end()) {
                const int64_t rttMs = monoTimer_.elapsed() - monoIt.value();
                pendingPingMonoMs_.erase(monoIt);
                recorded = clock_.recordSampleWithRtt(rttMs, serverMs, t1Epoch);
            } else {
                recorded = clock_.recordSample(t0, serverMs, t1Epoch);
            }
            if (recorded) {
                appendLog(QStringLiteral("clock offset=%1ms rtt=%2ms samples=%3")
                              .arg(clock_.offsetMs())
                              .arg(clock_.minRttMs())
                              .arg(clock_.sampleCount()));
                if (!hadPrev || clock_.offsetMs() != prevOffset) {
                    emit roomStateChanged();
                }
            }
        }
        return;
    }

    if (type == QStringLiteral("snapshot")) {
        QJsonValue snapVal;
        if (obj.contains(QStringLiteral("state"))) {
            snapVal = obj.value(QStringLiteral("state"));
        } else if (obj.contains(QStringLiteral("snapshot"))) {
            snapVal = obj.value(QStringLiteral("snapshot"));
        } else {
            snapVal = QJsonValue(obj);
        }
        if (!snapVal.isObject()) return;
        if (auto snap = parseSnapshot(snapVal.toObject())) {
            if (!snap->members.empty()) {
                const int newCount = static_cast<int>(snap->members.size());
                if (newCount != memberCount_) {
                    memberCount_ = newCount;
                    emit roomStateChanged();
                }
            }
            const int64_t nowMs = nowMsUtc();
            if (snap->currentRoomTrackId != lastSnapLogTrackId_ || nowMs - lastSnapLogAtMs_ >= 10'000) {
                lastSnapLogTrackId_ = snap->currentRoomTrackId;
                lastSnapLogAtMs_ = nowMs;
                appendLog(QStringLiteral("recv snapshot seq=%1 playing=%2 pos=%3ms track=%4")
                              .arg(snap->seq)
                              .arg(snap->playing ? 1 : 0)
                              .arg(snap->positionMs)
                              .arg(snap->currentRoomTrackId));
            }
            emit snapshotReceived(*snap);
        }
        return;
    }

    if (type == QStringLiteral("presence") ||
        type == QStringLiteral("room_state") ||
        type == QStringLiteral("members")) {
        if (obj.contains(QStringLiteral("members"))) {
            const auto v = obj.value(QStringLiteral("members"));
            const int parsedCount = v.isArray()
                ? static_cast<int>(v.toArray().size())
                : v.toInt(memberCount_);
            const int newCount = std::max(0, parsedCount);
            if (newCount != memberCount_) {
                memberCount_ = newCount;
                emit roomStateChanged();
            }
        }
        const bool left = obj.value(QStringLiteral("left")).toBool(false);
        const QString role = obj.value(QStringLiteral("role")).toString();
        const QString name = obj.value(QStringLiteral("name")).toString();
        if (isHost_ && !left && role != QStringLiteral("host")) {
            appendLog(QStringLiteral("member joined: %1 (members=%2)").arg(name).arg(memberCount_));
            emit memberJoined(name);
        }
        return;
    }

    if (type == QStringLiteral("closed") || type == QStringLiteral("room_closed")) {
        const QString rawReason = obj.value(QStringLiteral("reason")).toString(QStringLiteral("room closed"));
        const QString friendly = friendlyCloseReason(4001, rawReason);
        appendLog(QStringLiteral("room closed by relay: %1").arg(rawReason));
        leaveRoom();
        setStatusTextInternal(friendly);
        emit roomClosed(friendly);
        return;
    }
}

void TogetherClient::appendLog(const QString& line) {
    const QString stamped = QStringLiteral("[%1] %2")
                                .arg(QDateTime::currentDateTimeUtc().toString(QStringLiteral("hh:mm:ss")),
                                     line);
    diagnostics_.push_back(stamped);
    while (diagnostics_.size() > kMaxDiagnosticsLines) {
        diagnostics_.removeFirst();
    }
    emit logAppended(stamped);
}

void TogetherClient::resetRoomState() {
    inRoom_ = false;
    isHost_ = false;
    roomId_.clear();
    lanInvitation_.clear();
    hostSecret_.clear();
    memberCount_ = 0;
    lastSnapLogAtMs_ = 0;
    lastSnapLogTrackId_.clear();
    clock_.reset();
}

// ---------------------------------------------------------------------------
// JSON Serialization / Parsing (canonical Android RoomWire format)
// ---------------------------------------------------------------------------
QJsonObject TogetherClient::serializeSnapshot(const TogetherSnapshot& snapshot) {
    QJsonObject obj;
    obj[QStringLiteral("protocolVersion")] = snapshot.protocolVersion;
    obj[QStringLiteral("roomId")] = snapshot.roomId;
    obj[QStringLiteral("epoch")] = static_cast<qint64>(snapshot.epoch);
    obj[QStringLiteral("seq")] = static_cast<qint64>(snapshot.seq);
    obj[QStringLiteral("hostUserId")] = snapshot.hostUserId;

    QJsonArray membersArr;
    for (const auto& m : snapshot.members) {
        QJsonObject mo;
        mo[QStringLiteral("userId")] = m.userId;
        mo[QStringLiteral("nickname")] = m.nickname;
        mo[QStringLiteral("joinedAtMs")] = static_cast<qint64>(m.joinedAtMs);
        mo[QStringLiteral("isHost")] = m.isHost;
        membersArr.push_back(mo);
    }
    obj[QStringLiteral("members")] = membersArr;

    QJsonArray queueArr;
    for (const auto& t : snapshot.queue) {
        QJsonObject to;
        to[QStringLiteral("roomTrackId")] = t.roomTrackId;
        to[QStringLiteral("title")] = t.title;
        to[QStringLiteral("artist")] = t.artist;
        to[QStringLiteral("album")] = t.album;
        to[QStringLiteral("durationMs")] = static_cast<qint64>(t.durationMs);
        to[QStringLiteral("editionKinds")] = QJsonArray{};
        QJsonObject publicIds;
        if (!t.songId.isEmpty()) {
            publicIds[QStringLiteral("songId")] = t.songId;
        }
        if (!t.sourceKey.isEmpty()) {
            publicIds[QStringLiteral("source")] = t.sourceKey;
        }
        if (!t.sourceId.isEmpty()) {
            publicIds[QStringLiteral("sourceId")] = t.sourceId;
        }
        if (!t.mediaId.isEmpty()) {
            publicIds[QStringLiteral("mediaId")] = t.mediaId;
        }
        to[QStringLiteral("publicIds")] = publicIds;
        queueArr.push_back(to);
    }
    obj[QStringLiteral("queue")] = queueArr;

    obj[QStringLiteral("currentRoomTrackId")] = snapshot.currentRoomTrackId.isEmpty()
        ? QJsonValue(QJsonValue::Null)
        : QJsonValue(snapshot.currentRoomTrackId);

    QJsonObject transport;
    transport[QStringLiteral("playing")] = snapshot.playing;
    transport[QStringLiteral("positionMs")] = static_cast<qint64>(snapshot.positionMs);
    transport[QStringLiteral("rate")] = snapshot.rate;
    obj[QStringLiteral("transport")] = transport;
    obj[QStringLiteral("stampedAtMs")] = static_cast<qint64>(snapshot.stampedAtMs);
    return obj;
}

std::optional<TogetherSnapshot> TogetherClient::parseSnapshot(const QJsonObject& obj) {
    if (obj.isEmpty()) return std::nullopt;
    if (!obj.contains(QStringLiteral("roomId")) &&
        !obj.contains(QStringLiteral("queue")) &&
        !obj.contains(QStringLiteral("transport")) &&
        !obj.contains(QStringLiteral("playing"))) {
        return std::nullopt;
    }

    TogetherSnapshot s;
    s.protocolVersion = std::max(1, obj.value(QStringLiteral("protocolVersion")).toInt(1));
    s.roomId = obj.value(QStringLiteral("roomId")).toString();
    s.epoch = std::max<int64_t>(0, obj.value(QStringLiteral("epoch")).toInteger(0));
    s.seq = std::max<int64_t>(0, obj.value(QStringLiteral("seq")).toInteger(0));
    s.hostUserId = obj.value(QStringLiteral("hostUserId")).toString();

    if (obj.value(QStringLiteral("members")).isArray()) {
        const auto membersArr = obj.value(QStringLiteral("members")).toArray();
        for (const auto& v : membersArr) {
            if (!v.isObject()) continue;
            if (s.members.size() >= kMaxSnapshotMembers) break;
            const auto mo = v.toObject();
            TogetherMember m;
            m.userId = mo.value(QStringLiteral("userId")).toString();
            m.nickname = mo.value(QStringLiteral("nickname")).toString();
            m.joinedAtMs = std::max<int64_t>(0, mo.value(QStringLiteral("joinedAtMs")).toInteger(0));
            m.isHost = mo.value(QStringLiteral("isHost")).toBool(false);
            s.members.push_back(std::move(m));
        }
    }

    if (obj.value(QStringLiteral("queue")).isArray()) {
        const auto queueArr = obj.value(QStringLiteral("queue")).toArray();
        for (const auto& v : queueArr) {
            if (!v.isObject()) continue;
            if (s.queue.size() >= kMaxSnapshotQueue) break;
            const auto to = v.toObject();
            TogetherTrack t;
            t.roomTrackId = to.value(QStringLiteral("roomTrackId")).toString();
            t.title = to.value(QStringLiteral("title")).toString();
            t.artist = to.value(QStringLiteral("artist")).toString();
            t.album = to.value(QStringLiteral("album")).toString();
            t.durationMs = std::max<int64_t>(0, to.value(QStringLiteral("durationMs")).toInteger(0));

            const auto pub = to.value(QStringLiteral("publicIds")).toObject();
            if (!pub.isEmpty()) {
                t.songId = pub.value(QStringLiteral("songId")).toString();
                t.sourceKey = pub.value(QStringLiteral("source")).toString(
                    pub.value(QStringLiteral("sourceKey")).toString());
                t.sourceId = pub.value(QStringLiteral("sourceId")).toString();
                t.mediaId = pub.value(QStringLiteral("mediaId")).toString();
            }
            if (t.songId.isEmpty()) t.songId = to.value(QStringLiteral("songId")).toString();
            if (t.sourceKey.isEmpty()) t.sourceKey = to.value(QStringLiteral("sourceKey")).toString();
            if (t.sourceId.isEmpty()) t.sourceId = to.value(QStringLiteral("sourceId")).toString();
            if (t.mediaId.isEmpty()) t.mediaId = to.value(QStringLiteral("mediaId")).toString();
            s.queue.push_back(std::move(t));
        }
    }

    const QJsonValue curIdVal = obj.value(QStringLiteral("currentRoomTrackId"));
    s.currentRoomTrackId = curIdVal.isNull() ? QString{} : curIdVal.toString();

    double rawRate = 1.0;
    if (obj.value(QStringLiteral("transport")).isObject()) {
        const auto tr = obj.value(QStringLiteral("transport")).toObject();
        s.playing = tr.value(QStringLiteral("playing")).toBool(false);
        s.positionMs = std::max<int64_t>(0, tr.value(QStringLiteral("positionMs")).toInteger(0));
        rawRate = tr.value(QStringLiteral("rate")).toDouble(1.0);
    } else {
        s.playing = obj.value(QStringLiteral("playing")).toBool(false);
        s.positionMs = std::max<int64_t>(0, obj.value(QStringLiteral("positionMs")).toInteger(0));
        rawRate = obj.value(QStringLiteral("rate")).toDouble(1.0);
    }
    s.rate = (std::isfinite(rawRate) && rawRate > 0.0 && rawRate <= 4.0) ? rawRate : 1.0;
    s.stampedAtMs = std::max<int64_t>(0, obj.value(QStringLiteral("stampedAtMs")).toInteger(0));
    return s;
}

std::vector<TogetherRoomInfo> TogetherClient::parseRoomsResponse(const QByteArray& jsonBody) {
    std::vector<TogetherRoomInfo> out;
    if (jsonBody.isEmpty() || jsonBody.size() > kMaxRoomsResponseBytes) return out;
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(jsonBody, &err);
    if (err.error != QJsonParseError::NoError) return out;

    QJsonArray arr;
    if (doc.isArray()) {
        arr = doc.array();
    } else if (doc.isObject()) {
        const QJsonValue roomsVal = doc.object().value(QStringLiteral("rooms"));
        if (!roomsVal.isArray()) return out;
        arr = roomsVal.toArray();
    } else {
        return out;
    }

    for (const auto& v : arr) {
        if (!v.isObject()) continue;
        const auto o = v.toObject();
        TogetherRoomInfo info;
        info.roomId = o.value(QStringLiteral("roomId")).toString().trimmed();
        if (info.roomId.isEmpty()) info.roomId = o.value(QStringLiteral("id")).toString().trimmed();
        if (info.roomId.isEmpty()) continue;
        info.host = o.value(QStringLiteral("host")).toString();
        info.members = std::max(0, o.value(QStringLiteral("members")).toInt(0));
        info.title = o.value(QStringLiteral("title")).toString();
        info.seenAtMs = std::max<int64_t>(0, o.value(QStringLiteral("seenAtMs")).toInteger(0));
        out.push_back(std::move(info));
    }
    return out;
}

} // namespace arris
