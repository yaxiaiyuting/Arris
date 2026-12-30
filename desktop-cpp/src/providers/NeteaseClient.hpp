#pragma once

#include "core/Models.hpp"
#include "providers/ProviderTypes.hpp"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

class QNetworkAccessManager;
class QNetworkReply;

namespace arris {

class NeteaseClient : public QObject {
    Q_OBJECT
public:
    struct RawLyricsResult {
        LyricBundle bundle;
        QString rawLrc;
        QString rawTlyric;
        QString rawRomalrc;
        QString rawYrc;
        QString rawTtml;
        bool authoritative = false;
        QString error;
    };

    using SearchCallback = std::function<void(const SearchResult&)>;
    using SuggestCallback = std::function<void(const SearchSuggestResult&, const QString& err)>;
    using RecognizeCallback = std::function<void(const std::vector<RecognizeMatch>&, const QString& err)>;
    using SongsCallback = std::function<void(const std::vector<SongItem>&, const QString& error)>;
    using UrlCallback = std::function<void(const SongUrlResult&)>;
    using LyricCallback = std::function<void(const LyricBundle&, const QString& rawTtml, bool authoritative, const QString& error)>;
    using RawLyricCallback = std::function<void(const RawLyricsResult&)>;
    using HomeFeedCallback = std::function<void(const HomeFeed&)>;
    using PlaylistDetailCallback = std::function<void(const std::optional<Playlist>&, const std::vector<SongItem>&, const QString& error)>;
    using PlaylistsCallback = std::function<void(const std::vector<Playlist>&, const QString& error)>;
    using AlbumDetailCallback = std::function<void(const std::optional<AlbumDetail>&, const QString& error)>;
    using ArtistDetailCallback = std::function<void(const std::optional<ArtistDetail>&, const QString& error)>;
    using AccountCallback = std::function<void(const AccountProfile&)>;
    using QrSessionCallback = std::function<void(const QrSession&)>;
    using QrPollCallback = std::function<void(const QrSession&, const QString& sessionCookie)>;

    explicit NeteaseClient(QObject* parent = nullptr);

    void setDirectCnConnection(bool direct);
    bool directCnConnection() const;
    void setRealIp(const QString& ip);
    QString realIp() const;

    void setCookie(const QString& cookieStr);
    QString cookie() const;
    void setDeviceId(const QString& hex32);
    QString deviceId() const;
    void clearSession();

    bool isLoggedIn() const;
    QString csrfToken() const;

    // Async APIs (all callbacks guarded with QPointer<NeteaseClient>)
    void search(const QString& query, SearchType type, int page, int limit, SearchCallback callback);
    void fetchSearchSuggest(const QString& query, SuggestCallback callback);
    void recognizeAudio(const QString& audioFP, double durationSec, RecognizeCallback callback);
    void fetchSongDetails(const std::vector<int64_t>& ids, SongsCallback callback);
    void resolvePlayUrl(const SongItem& song, const QString& requestedLevel, bool sessionValid, UrlCallback callback);
    void fetchLyrics(int64_t songId, bool fetchTtml, bool ttmlFirst, LyricCallback callback);
    void fetchLyricsRaw(int64_t songId, bool fetchTtml, bool ttmlFirst, RawLyricCallback callback);
    void fetchHomeFeed(bool loggedIn, HomeFeedCallback callback);
    void fetchPersonalFm(SongsCallback callback);
    void fetchSimilarSongs(int64_t songId, SongsCallback callback);
    void fetchPlaylistDetail(int64_t playlistId, PlaylistDetailCallback callback);
    void fetchAlbumDetail(int64_t albumId, AlbumDetailCallback callback);
    void fetchArtistDetail(int64_t artistId, ArtistDetailCallback callback);
    void fetchUserPlaylists(int64_t uid, PlaylistsCallback callback);
    void fetchAccountProfile(AccountCallback callback);
    void startQrLogin(QrSessionCallback callback);
    void pollQrLogin(const QString& unikey, QrPollCallback callback);

    // Public static helpers for unit tests
    static bool isMusic163Host(const QUrl& url);
    static QString extractCsrfToken(const QString& rawCookie);
    static QString extractNmtid(const QList<QByteArray>& setCookies);
    static QString extractSessionCookieFromSetCookies(const QList<QByteArray>& setCookies);
    static QString buildCookieHeader(const QString& rawCookie,
                                     const QString& deviceId,
                                     bool allowNmtid,
                                     const QString& extraNmtid = {});
    static std::optional<SongItem> parseSongJson(const QJsonObject& obj);
    static std::optional<Playlist> parsePlaylistJson(const QJsonObject& obj, const QString& ownerId = {});
    static std::optional<AlbumDetail> parseAlbumJson(const QJsonObject& obj);
    static std::optional<ArtistDetail> parseArtistJson(const QJsonObject& obj);
    static ResolveFailureKind classifyUrlFailure(int itemCode,
                                                 int httpCode,
                                                 bool sessionValid,
                                                 const SongItem& song);
    static SongUrlResult parseSongUrlEntry(const QJsonObject& entry,
                                           const SongItem& song,
                                           const QString& requestedLevel,
                                           bool sessionValid);

private:
    enum class CookiePolicy : uint8_t {
        Default,      // strips NMTID
        AllowNmtid,   // keeps NMTID (QR login, refresh, account get)
        PcQrIdentity, // uses exact PC EAPI QR header cookie + optional NMTID
    };

    QNetworkAccessManager* namForUrl(const QUrl& url) const;
    QString nextRotatedRealIp();

    void postForm(const QUrl& url,
                  const QByteArray& body,
                  const QByteArray& userAgent,
                  CookiePolicy policy,
                  const QString& customCookieHeader,
                  std::function<void(int httpStatus, const QByteArray& body, const QList<QByteArray>& setCookies, const QString& error)> done,
                  int timeoutMs = 15000,
                  const QString& realIpOverride = {});
    void getRequest(const QUrl& url,
                    const QByteArray& userAgent,
                    bool sendCookies,
                    CookiePolicy policy,
                    std::function<void(int httpStatus, const QByteArray& body, const QString& error)> done,
                    int timeoutMs = -1,
                    const QString& realIpOverride = {});
    void postEapi(const QString& baseUrl,
                  const QString& eapiPath,
                  const QJsonObject& payload,
                  CookiePolicy policy,
                  std::function<void(int httpStatus, const QJsonObject& json, const QList<QByteArray>& setCookies, const QString& error)> done,
                  int timeoutMs = 15000,
                  const QString& realIpOverride = {});
    void fetchAmllTtml(int64_t songId,
                       int mirrorIndex,
                       std::function<void(const QString& ttml)> done);
    void resolvePlayUrlStep(const SongItem& song,
                            const QString& requestedLevel,
                            bool sessionValid,
                            const std::vector<std::string_view>& ladder,
                            size_t index,
                            std::optional<SongUrlResult> bestFallback,
                            std::optional<SongUrlResult> trialFallback,
                            UrlCallback callback);
    void retryPlayUrlRegionLocked(const SongItem& song,
                                  const QString& requestedLevel,
                                  const QString& tryLevel,
                                  const QJsonObject& basePayload,
                                  bool sessionValid,
                                  const std::vector<std::string_view>& ladder,
                                  size_t index,
                                  std::optional<SongUrlResult> bestFallback,
                                  std::optional<SongUrlResult> trialFallback,
                                  UrlCallback callback);
    void fetchPlaylistTracksConcurrent(const std::optional<Playlist>& playlist,
                                       const std::vector<int64_t>& allIds,
                                       QHash<int64_t, SongItem> songMap,
                                       std::vector<std::vector<int64_t>> chunks,
                                       PlaylistDetailCallback callback);

    QNetworkAccessManager* nam_ = nullptr;
    QNetworkAccessManager* externalNam_ = nullptr;
    bool directCnConnection_ = true;
    QString realIp_;
    size_t realIpIndex_ = 0;

    QString cookie_;
    QString deviceId_;
    QString nmtid_;

    QPointer<QNetworkReply> suggestWebReply_;
    QPointer<QNetworkReply> suggestKwReply_;
    uint64_t suggestGen_ = 0;
};

} // namespace arris
