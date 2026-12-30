#pragma once

#include "core/Models.hpp"
#include "providers/ProviderTypes.hpp"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QWebSocket;

namespace arris {

class QqClient : public QObject {
    Q_OBJECT
public:
    enum class FileType : uint8_t {
        M500 = 0, // 128k mp3
        M800 = 1, // 320k mp3
        C400 = 2, // AAC m4a
        F000 = 3, // FLAC lossless
        RS01 = 4, // Hi-Res FLAC
        AI00 = 5, // Master FLAC
        Q000 = 6, // Spatial FLAC
        Q001 = 7, // Dolby / top tier
    };

    struct ParsedCookie {
        QHash<QString, QString> fields;
        int64_t uin = 0;
        QString musicKey;
        bool isLoggedIn() const noexcept { return uin > 0 && !musicKey.isEmpty(); }
    };

    struct PtuiCb {
        int code = -1;
        QString url;
        QString message;
        QrLoginState state = QrLoginState::Failed;
    };

    struct RawLyricsResult {
        LyricBundle bundle;
        QString rawLyric;
        QString rawTrans;
        QString rawRoma;
        bool isQrc = false;
        bool authoritative = false;
        QString error;
    };

    using SearchCallback = std::function<void(const SearchResult&)>;
    using SuggestCallback = std::function<void(const SearchSuggestResult&, const QString& err)>;
    using UrlCallback = std::function<void(const SongUrlResult&)>;
    using LyricCallback = std::function<void(const LyricBundle&, bool authoritative, const QString& error)>;
    using RawLyricCallback = std::function<void(const RawLyricsResult&)>;
    using PlaylistsCallback = std::function<void(const std::vector<Playlist>&, const QString& error)>;
    using PlaylistDetailCallback = std::function<void(const std::optional<Playlist>&, const std::vector<SongItem>&, const QString& error)>;
    using AlbumDetailCallback = std::function<void(const std::optional<AlbumDetail>&, const QString& error)>;
    using ArtistDetailCallback = std::function<void(const std::optional<ArtistDetail>&, const QString& error)>;
    using AccountCallback = std::function<void(const AccountProfile&)>;
    using QrSessionCallback = std::function<void(const QrSession&)>;
    using QrPollCallback = std::function<void(const QrSession&, const QString& redirectOrCookie)>;
    using AppQrEventCallback = std::function<void(const QrSession&, const QString& sessionCookie)>;

    explicit QqClient(QObject* parent = nullptr);
    ~QqClient() override;

    void setDirectCnConnection(bool direct);
    bool directCnConnection() const;

    void setCookie(const QString& cookieStr);
    QString cookie() const;
    void clearSession();
    void setDeviceId(const QString& hex16);
    QString deviceId() const;

    bool isLoggedIn() const;
    int64_t uin() const;
    QString musicKey() const;
    QString encryptUin() const;

    // Async APIs (all guarded with QPointer<QqClient>)
    void search(const QString& query, SearchType type, int page, int limit, SearchCallback callback);
    void fetchSearchSuggest(const QString& query, SuggestCallback callback);
    void resolvePlayUrl(const SongItem& song, const QString& requestedLevel, UrlCallback callback);
    void fetchLyrics(const SongItem& song, LyricCallback callback);
    void fetchLyricsRaw(const SongItem& song, RawLyricCallback callback);
    void fetchUserPlaylists(PlaylistsCallback callback);
    void fetchPlaylistDetail(int64_t tid, int64_t dirId, PlaylistDetailCallback callback);
    void fetchAlbumDetail(const QString& albumMid, AlbumDetailCallback callback);
    void fetchArtistDetail(const QString& singerMid, ArtistDetailCallback callback);
    void fetchAccountProfile(AccountCallback callback);

    void startWebQrLogin(QrSessionCallback callback);
    void pollWebQrLogin(const QString& qrsig, QrPollCallback callback);

    void startAppQrLogin(QrSessionCallback callback);
    void listenAppQrMqtt(const QString& qrCodeId, AppQrEventCallback callback);
    void cancelAppQrMqtt();

    // Public static helpers for unit tests
    static ParsedCookie parseCookieHeader(const QString& cookieStr);
    static QString mergeCookies(const QString& oldCookie, const QString& newCookie);
    static QString filterRequestCookie(const QString& cookieStr);

    static int64_t ptqrHash33(const QString& qrsig);
    static std::optional<PtuiCb> parsePtuiCb(const QString& body);

    static QString filePrefix(FileType t);
    static QString fileExt(FileType t);
    static std::string_view ncrustLevelOf(FileType t) noexcept;
    static int64_t knownBitrateOf(FileType t) noexcept;
    static std::optional<FileType> fileTypeOfFileName(const QString& fileName);
    static std::vector<FileType> vkeyAttemptsFor(std::string_view requestedLevel);
    static QStringList buildVkeyFilenames(const QString& mediaMid, std::string_view requestedLevel);

    static std::optional<SongItem> parseSongJson(const QJsonObject& obj);
    static std::optional<Playlist> parsePlaylistJson(const QJsonObject& obj,
                                                     const QString& ownerId,
                                                     bool owned);
    static SongUrlResult parseVkeyResponse(const QJsonObject& reqObj,
                                           const SongItem& song,
                                           const QString& requestedLevel,
                                           bool loggedIn);

private:
    QJsonObject buildAppComm(std::optional<int> tmeLoginType = std::nullopt) const;
    QJsonObject buildWebComm() const;
    QString guid() const;
    QString qimei36() const;

    void postMusicu(const QJsonObject& requestObj,
                    bool appIdentity,
                    bool sendCookie,
                    std::optional<int> tmeLoginType,
                    std::function<void(int httpStatus, const QJsonObject& reqObj, const QString& error)> done,
                    int timeoutMs = 15000);
    void postMusicuEnvelope(const QJsonObject& envelope,
                            const QString& moduleName,
                            bool appIdentity,
                            std::function<void(int httpStatus, const QJsonObject& reqObj, const QString& error)> done,
                            int timeoutMs = 8000);
    void legacyGet(const QUrl& url,
                   std::function<void(int httpStatus, const QJsonObject& json, const QString& error)> done,
                   int timeoutMs = 8000);

    void searchLegacy(const QString& query,
                      SearchType type,
                      int page,
                      int limit,
                      SearchCallback callback);
    void fetchPlaylistDetailPage(int64_t tid,
                                 int64_t dirId,
                                 int offset,
                                 std::optional<Playlist> meta,
                                 std::vector<SongItem> accumulated,
                                 PlaylistDetailCallback callback);

    void connectMqttWs(const QString& wsUrl, const QString& qrCodeId, const QString& clientId, int redirects);
    void handleMqttBinary(const QByteArray& data);
    void handleMqttPacket(uint8_t type, uint8_t flags, const QByteArray& body);
    void exchangeScanLogin(const QString& qrCodeId, const QString& uin, const QString& token);

    QNetworkAccessManager* nam_ = nullptr;
    bool directCnConnection_ = true;
    QString cookie_;
    QString deviceId_;
    QString encryptUin_;
    QString lastSip_;
    uint64_t searchCounter_ = 0;

    QPointer<QNetworkReply> suggestReply_;
    uint64_t suggestGen_ = 0;

    // App QR MQTT-5-over-WSS state
    QWebSocket* mqttWs_ = nullptr;
    QTimer* mqttPingTimer_ = nullptr;
    QString mqttQrCodeId_;
    QString mqttClientId_;
    QString mqttCurrentPath_;
    int mqttRedirects_ = 0;
    bool mqttSubscribed_ = false;
    bool mqttDone_ = false;
    AppQrEventCallback mqttCallback_;
};

} // namespace arris
