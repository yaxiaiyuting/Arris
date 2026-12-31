#pragma once

#include "providers/ProviderTypes.hpp"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QWebSocket>

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <vector>

class QNetworkReply;

namespace arris {

enum class TogetherTransportMode : uint8_t {
    Relay = 0,
    Lan = 1,
};

// ---------------------------------------------------------------------------
// RoomClock: sliding-window low-RTT median clock offset estimator (max 8 samples, [0, 3000]ms)
// ---------------------------------------------------------------------------
class RoomClock {
public:
    static constexpr size_t kMaxSamples = 8;
    static constexpr int64_t kMaxRttMs = 3000;

    struct Sample {
        int64_t rttMs = 0;
        int64_t offsetMs = 0; // serverNow - localNow
    };

    /// Records a round-trip sample. Ignores invalid RTT (< 0 or > 3000 ms).
    bool recordSample(int64_t clientSendMs, int64_t serverMs, int64_t clientRecvMs);

    /// Records a sample using a monotonic RTT measurement and local wall-clock receive timestamp.
    bool recordSampleWithRtt(int64_t rttMs, int64_t serverMs, int64_t clientRecvEpochMs);

    void reset();
    bool hasOffset() const noexcept { return !samples_.empty(); }
    int64_t offsetMs() const noexcept { return bestOffsetMs_; }
    int64_t minRttMs() const noexcept { return bestRttMs_; }
    size_t sampleCount() const noexcept { return samples_.size(); }

    /// Estimates server wall-clock ms for a given local epoch ms.
    int64_t toServerMs(int64_t localMs) const noexcept { return localMs + bestOffsetMs_; }

private:
    void recompute();

    std::deque<Sample> samples_;
    int64_t bestOffsetMs_ = 0;
    int64_t bestRttMs_ = 0;
};

// ---------------------------------------------------------------------------
// PlayStateFilter: 2-confirmation play/pause debounce filter
// ---------------------------------------------------------------------------
class PlayStateFilter {
public:
    explicit PlayStateFilter(bool initialPlaying = false) noexcept
        : stablePlaying_(initialPlaying) {}

    /// Requires 2 consecutive matching observations before flipping state.
    /// Returns the new stable state when a transition commits, or std::nullopt otherwise.
    std::optional<bool> observe(bool rawPlaying) noexcept;

    bool stableState() const noexcept { return stablePlaying_; }
    void reset(bool playing) noexcept;

private:
    bool stablePlaying_ = false;
    std::optional<bool> pendingState_;
    int pendingCount_ = 0;
};

// ---------------------------------------------------------------------------
// TogetherClient: Qt6::WebSockets Listen-Together Relay Client
// ---------------------------------------------------------------------------
class TogetherClient : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kDefaultRelayBaseUrl = "https://arris.de5.net";
#if defined(Q_OS_IOS)
    static constexpr const char* kUserAgent = "Arris/1.0 (iOS; listen-together)";
#elif defined(Q_OS_MACOS)
    static constexpr const char* kUserAgent = "Arris/1.0 (macOS; listen-together)";
#elif defined(Q_OS_WIN)
    static constexpr const char* kUserAgent = "Arris/1.0 (Windows; listen-together)";
#else
    static constexpr const char* kUserAgent = "Arris/1.0 (Linux; listen-together)";
#endif
    static constexpr int kPingKeepaliveIntervalMs = 20'000;
    static constexpr int kMemberClockPingIntervalMs = 2'500;
    static constexpr int kConnectTimeoutMs = 10'000;
    static constexpr int kMaxDiagnosticsLines = 200;
    static constexpr qsizetype kMaxMessageBytes = 512 * 1024;
    static constexpr qsizetype kMaxRoomsResponseBytes = 2 * 1024 * 1024;

    using ScanRoomsCallback =
        std::function<void(const std::vector<TogetherRoomInfo>& rooms, const QString& error)>;
    using CreateRoomCallback =
        std::function<void(bool ok, const QString& roomId, const QString& error)>;

    explicit TogetherClient(QString relayBaseUrl = QString::fromLatin1(kDefaultRelayBaseUrl),
                            QObject* parent = nullptr);
    ~TogetherClient() override;

    void setRelayBaseUrl(const QString& url);
    QString relayBaseUrl() const { return relayBaseUrl_; }

    // Room lifecycle (Relay)
    void scanRooms(ScanRoomsCallback callback);
    void createRoom(const QString& nickname, CreateRoomCallback callback);
    void joinRoom(const QString& roomId, const QString& nickname);

    // Room lifecycle (LAN direct TCP, newline-delimited RoomWire JSON)
    QString createLanRoom(const QString& nickname = QStringLiteral("房主"), quint16 port = 0);
    bool joinLanRoom(const QString& address, const QString& nickname = QStringLiteral("成员"));

    void leaveRoom();
    void sendSnapshot(const TogetherSnapshot& snapshot);

    // State queries
    bool isInRoom() const noexcept { return inRoom_; }
    bool isHost() const noexcept { return isHost_; }
    TogetherTransportMode transportMode() const noexcept { return transportMode_; }
    QString roomId() const { return roomId_; }
    QString invitation() const;
    int memberCount() const noexcept { return memberCount_; }
    bool hasClockOffset() const noexcept { return clock_.hasOffset(); }
    int64_t clockOffsetMs() const noexcept { return clock_.offsetMs(); }
    int64_t estimatedServerNowMs() const;
    QString statusText() const { return statusText_; }
    void setStatusNote(const QString& text);
    QStringList diagnosticsLog() const { return diagnostics_; }

    // Pure helpers (unit-testable offline)
    static QString generateSecret();
    static QString deriveRoomId(const QString& secret);
    static QString normalizeBaseUrl(const QString& baseUrl);
    static QString preferredLanAddress(const QStringList& ipv4s);
    static QString friendlyCloseReason(int code, const QString& rawReason);
    static QUrl toWebSocketUrl(const QString& baseUrl,
                               const QString& roomId,
                               const QString& role,
                               const QString& nickname);
    static QJsonObject serializeSnapshot(const TogetherSnapshot& snapshot);
    static std::optional<TogetherSnapshot> parseSnapshot(const QJsonObject& obj);
    static std::vector<TogetherRoomInfo> parseRoomsResponse(const QByteArray& jsonBody);

signals:
    void sessionChanged(bool inRoom, bool isHost, const QString& roomId);
    void roomStateChanged();
    void memberJoined(const QString& nickname);
    void statusTextChanged(const QString& text);
    void snapshotReceived(const arris::TogetherSnapshot& snapshot);
    void roomClosed(const QString& reason);
    void logAppended(const QString& line);

private:
    void connectSocket(const QUrl& wsUrl, const QString& bearerSecret, uint64_t gen);
    void handleTextMessage(const QString& message);
    void handleLanPeerReadyRead(QTcpSocket* peer);
    void handleLanPeerDisconnected(QTcpSocket* peer);
    void handleLanClientReadyRead();
    void sendRawJson(const QByteArray& compactJson);
    void sendClockPing();
    void appendLog(const QString& line);
    void resetRoomState();
    void failPendingCreate(const QString& reason);
    void closeLanResources(bool notifyPeersHostLeft);
    void setStatusTextInternal(const QString& text);
    QStringList localIpv4Addresses() const;

    QString relayBaseUrl_;
    QNetworkAccessManager nam_;
    QSet<QNetworkReply*> activeReplies_;
    QWebSocket socket_;
    QTcpServer* lanServer_ = nullptr;
    QTcpSocket* lanClientSocket_ = nullptr;
    QSet<QTcpSocket*> lanPeers_;
    QHash<QTcpSocket*, QByteArray> lanPeerBuffers_;
    QByteArray lanClientBuffer_;
    QHash<QTcpSocket*, QString> lanPeerNames_;
    QTimer keepaliveTimer_;
    QTimer clockPingTimer_;
    QTimer connectTimeoutTimer_;
    QElapsedTimer monoTimer_;
    QHash<int64_t, qint64> pendingPingMonoMs_;

    RoomClock clock_;
    uint64_t connGen_ = 0;
    TogetherTransportMode transportMode_ = TogetherTransportMode::Relay;
    QString roomId_;
    QString lanInvitation_;
    QString hostNickname_;
    QString hostSecret_;
    QString statusText_;
    bool inRoom_ = false;
    bool isHost_ = false;
    int memberCount_ = 0;
    bool manualLeave_ = false;
    bool destroying_ = false;
    int64_t lastSnapLogAtMs_ = 0;
    QString lastSnapLogTrackId_;
    QStringList diagnostics_;
    CreateRoomCallback pendingCreateCallback_;
};

} // namespace arris
