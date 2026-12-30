#pragma once

#include "core/Models.hpp"
#include "providers/ProviderTypes.hpp"

#include <QNetworkRequest>
#include <QObject>
#include <QString>
#include <QStringList>

#include <array>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QNetworkAccessManager;

namespace arris {

// ---------------------------------------------------------------------------
// Bilibili WBI Signing (pure logic, Qt6::Core MD5 — zero OpenSSL coupling)
// ---------------------------------------------------------------------------
namespace BiliWbi {

inline constexpr int kMixinKeyLen = 32;
inline constexpr std::array<int, 64> kMixinKeyEncTab = {
    46, 47, 18, 2,  53, 8,  23, 32, 15, 50, 10, 31, 58, 3,  45, 35,
    27, 43, 5,  49, 33, 9,  42, 19, 29, 28, 14, 39, 12, 38, 41, 13,
    37, 48, 7,  16, 24, 55, 40, 61, 26, 17, 0,  1,  60, 51, 30, 4,
    22, 25, 54, 21, 56, 59, 6,  63, 57, 62, 11, 36, 20, 34, 44, 52,
};

/// Extracts filename stem from a WBI key URL (or returns bare key unchanged).
QString fileStem(const QString& urlOrKey);

/// Derives the 32-char WBI mixin key from imgKey/subKey (bare stems or full URLs).
QString deriveMixinKey(const QString& imgKey, const QString& subKey);

/// Strips the WAF-sensitive characters `!'()*` prior to form-URL-encoding.
QString filterValue(const QString& value);

/// Form-URL-encodes UTF-8 text using `+` for spaces (matches urllib quote_plus / Java URLEncoder).
QString formUrlEncode(const QString& value);

/// Lowercase hex MD5 digest via QCryptographicHash::Md5.
QString md5Hex(const QString& text);

/// Produces signed query string (no leading `?`) with `wts` and `w_rid`.
/// If `mixinKey` is empty, returns the sorted unsigned query so server errors stay visible.
QString signParams(const std::map<QString, QString>& params,
                   const QString& mixinKey,
                   int64_t unixSec);

} // namespace BiliWbi

// ---------------------------------------------------------------------------
// Bilibili Data Structures
// ---------------------------------------------------------------------------
enum class BiliAudioKind : uint8_t {
    Aac = 0,
    Dolby = 1,
    Flac = 2,
};

struct BiliStream {
    QString url;
    int64_t expiresAtMs = 0;
    QString qualityLabel;
    int64_t brBps = 0;
    QString container; // "flac", "mp4", "m4a", "mp3"
    BiliAudioKind kind = BiliAudioKind::Aac;
    int streamId = 0;
    int actualQn = -1;
    QStringList backupUrls;
};

struct BiliSubtitleCue {
    int64_t fromMs = 0;
    int64_t toMs = 0;
    QString text;
    double music = 0.0;
};

struct BiliSubtitleTrack {
    QString lan;
    QString lanDoc;
    QString url;
    bool isAi = false;
};

struct BiliQrPollResult {
    QrLoginState state = QrLoginState::Failed;
    QString cookieHeader; // raw non-URL-decoded SESSDATA/bili_jct/DedeUserID/DedeUserID__ckMd5/sid
    QString message;
    int64_t timestampMs = 0;
};

// ---------------------------------------------------------------------------
// BiliClient: dedicated QNetworkAccessManager for Bilibili API & media rules
// ---------------------------------------------------------------------------
class BiliClient : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kReferer = "https://www.bilibili.com/";
    static constexpr const char* kOrigin = "https://www.bilibili.com";
    static constexpr const char* kUserAgent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";

    static constexpr size_t kLearnedHostLimit = 64;
    static constexpr int64_t kExpirySafetyMarginMs = 60'000;
    static constexpr int64_t kDefaultTtlMs = 30LL * 60 * 1000;
    static constexpr int64_t kWbiKeyTtlMs = 6LL * 60 * 60 * 1000;
    static constexpr int kLyricCueMin = 3;
    static constexpr int kLyricCueMax = 1200;
    static constexpr double kLyricRatioMin = 0.5;
    static constexpr double kMusicConfidenceMin = 0.5;

    using SearchCallback = std::function<void(const std::vector<SongItem>& songs, const QString& error)>;
    using PlayUrlCallback = std::function<void(const SongUrlResult& result)>;
    using LyricsCallback = std::function<void(const std::optional<LyricBundle>& bundle, const QString& error)>;
    using QrStartCallback = std::function<void(const QrSession& session)>;
    using QrPollCallback = std::function<void(const BiliQrPollResult& result)>;
    using ProfileCallback = std::function<void(const AccountProfile& profile, const QString& error)>;

    explicit BiliClient(QObject* parent = nullptr);
    ~BiliClient() override;

    void setDirectCnConnection(bool direct);
    bool directCnConnection() const;

    // Session cookie management (sent ONLY to *.bilibili.com)
    void setCookie(const QString& cookieStr);
    QString cookie() const;
    bool hasSession() const;
    void clearSession();

    // CDN / host helpers
    static bool isBiliApiHost(const QString& host);
    static bool isBiliRefererHost(const QString& host);
    static bool isBiliMediaHost(const QString& host);
    static void markStreamUrl(const QString& url);
    static void clearLearnedHosts();
    static size_t learnedHostCount();
    /// Media headers for audio/CDN requests (Referer + desktop Chrome UA, NO Cookie).
    static std::vector<std::pair<std::string, std::string>> mediaHeaders();

    // Pure parsing / selection helpers (unit-testable offline)
    static std::optional<int64_t> parseAuidKeyword(const QString& keyword);
    static QString cleanHtmlTitle(const QString& raw);
    static int64_t parseDurationMs(const QString& raw);
    static QString normalizeCoverUrl(const QString& raw);
    static std::optional<int64_t> deadlineOfUrl(const QString& url);
    static int64_t expiryFromUrl(const QString& url,
                                 std::optional<int64_t> timeoutSeconds,
                                 int64_t nowMs);

    struct ParsedSourceId {
        std::optional<int64_t> auid;
        QString bvid;
        std::optional<int64_t> cid;
        bool isAudioZone() const noexcept { return auid.has_value(); }
    };
    static std::optional<ParsedSourceId> parseSourceId(const std::optional<std::string>& sourceId);

    static std::vector<SongItem> parseSearchResponse(const QByteArray& jsonBody, int limit = 30);
    static std::optional<SongItem> parseAudioInfoResponse(const QByteArray& jsonBody);
    static std::optional<int64_t> parseCidResponse(const QByteArray& jsonBody);
    static std::vector<BiliStream> parseDashAudios(const QByteArray& jsonBody, int64_t nowMs);
    static std::optional<BiliStream> selectDashStream(const std::vector<BiliStream>& candidates,
                                                      const std::string& requestedLevel,
                                                      bool preferFlac);
    static std::optional<BiliStream> parseAudioStreamResponse(const QByteArray& jsonBody,
                                                              int64_t nowMs);
    static QString qualityLabelFromFileName(const QString& url);
    static QString containerFromUrl(const QString& url);
    static std::vector<int> audioQualityFallbackLadder(const std::string& requestedLevel);

    // Subtitle -> LRC helpers
    static std::vector<BiliSubtitleTrack> parseSubtitleTracks(const QByteArray& jsonBody);
    static std::optional<BiliSubtitleTrack> pickSubtitleTrack(
        const std::vector<BiliSubtitleTrack>& tracks,
        const QStringList& preferredTags = {QStringLiteral("zh-CN"),
                                            QStringLiteral("zh-Hans"),
                                            QStringLiteral("zh"),
                                            QStringLiteral("en-US"),
                                            QStringLiteral("en")},
        bool allowAi = true);
    static QString normalizeSubtitleUrl(const QString& raw);
    static std::vector<BiliSubtitleCue> parseSubtitleCues(const QByteArray& jsonBody);
    static bool isLyricCue(const BiliSubtitleCue& cue) noexcept;
    static std::vector<BiliSubtitleCue> filterLyricCues(const std::vector<BiliSubtitleCue>& cues);
    static QString cuesToLrc(const std::vector<BiliSubtitleCue>& cues);
    static std::optional<QString> parseAudioLyricResponse(const QByteArray& jsonBody);
    static bool looksLikeUrl(const QString& value);

    // Auth / nav parsing helpers
    static std::optional<QrSession> parseQrGenerateResponse(const QByteArray& jsonBody);
    static BiliQrPollResult parseQrPollResponse(const QByteArray& jsonBody,
                                                const QList<QByteArray>& rawSetCookieHeaders);
    static QString extractCookiesFromSetCookie(const QList<QByteArray>& rawSetCookieHeaders);
    static QString extractCookiesFromUrl(const QString& url);
    static QString mergeCookieStrings(const QString& baseCookie, const QString& extraCookie);
    static AccountProfile parseNavResponse(const QByteArray& jsonBody,
                                           QString* wbiImgUrlOut = nullptr,
                                           QString* wbiSubUrlOut = nullptr,
                                           int* apiCodeOut = nullptr);

    // Async API operations
    void searchVideos(const QString& keyword, int limit, SearchCallback callback);
    void resolvePlayUrl(const SongItem& song,
                        const std::string& requestedLevel,
                        bool preferFlac,
                        PlayUrlCallback callback);
    void fetchLyrics(const SongItem& song, LyricsCallback callback);
    void startQrLogin(QrStartCallback callback);
    void pollQrLogin(const QString& qrcodeKey, QrPollCallback callback);
    void fetchAccountProfile(ProfileCallback callback);

private:
    QNetworkRequest makeRequest(const QUrl& url,
                                bool includeCookie = true,
                                bool includeOrigin = true,
                                int timeoutMs = 15000) const;
    QString extractDedeUserId() const;
    void ensureWbiKeys(bool forceRefresh,
                       std::function<void(const QString& imgUrl, const QString& subUrl)> callback,
                       int timeoutMs = 15000);
    void ensureBuvid3(std::function<void(const QString& buvid3)> callback,
                      int timeoutMs = 15000);
    void searchVideosSigned(const QString& keyword,
                            int limit,
                            bool allowRefresh,
                            SearchCallback callback);
    void resolveAudioZoneStream(int64_t auid,
                                const std::string& requestedLevel,
                                std::vector<int> qnLadder,
                                size_t idx,
                                PlayUrlCallback callback);
    void resolveVideoDashStream(const QString& bvid,
                                int64_t cid,
                                const std::string& requestedLevel,
                                bool preferFlac,
                                PlayUrlCallback callback);
    void fetchVideoDashLegacy(const QString& bvid,
                              int64_t cid,
                              const std::string& requestedLevel,
                              bool preferFlac,
                              PlayUrlCallback callback);
    void fetchAudioZoneLyric(int64_t auid, LyricsCallback callback);
    void fetchVideoSubtitleLyric(const QString& bvid, int64_t cid, LyricsCallback callback);
    void fetchPlainLrcUrl(const QString& url, LyricsCallback callback);

    QNetworkAccessManager* nam_ = nullptr;
    bool directCnConnection_ = true;
    QString cookie_;
    QString wbiImgUrl_;
    QString wbiSubUrl_;
    int64_t wbiFetchedAtMs_ = 0;
    QString buvid3_;
    QString buvid4_;
};

} // namespace arris
