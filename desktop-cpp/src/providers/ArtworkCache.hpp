#pragma once

#include <QCache>
#include <QHash>
#include <QImage>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <QVarLengthArray>

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <vector>

class QNetworkReply;

namespace arris {

class ArtworkCache : public QObject {
    Q_OBJECT
public:
    static constexpr int kDefaultMemoryEntries = 200;
    static constexpr int kDefaultMemoryBudgetBytes = 32 * 1024 * 1024;
    static constexpr int64_t kMaxDiskCacheBytes = 256LL * 1024 * 1024;
    static constexpr qint64 kMaxResponseBytes = 10LL * 1024 * 1024;
    static constexpr int kMaxConcurrentHttp = 6;
    static constexpr int64_t kNegativeCacheTtlMs = 2LL * 60 * 1000;
    static constexpr const char* kUserAgent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";

    using ImageCallback = std::function<void(const QPixmap&)>;

    explicit ArtworkCache(QString cacheDir = {}, QObject* parent = nullptr);
    ~ArtworkCache() override;

    static QString defaultCacheDir();
    static QString refererForUrl(const QString& url);
    static QString diskFileNameForUrl(const QString& url);

    QString cacheDir() const { return cacheDir_; }

    /// Direct connection (bypass system proxy) for CN music image CDNs. Default true.
    void setDirectCnConnection(bool enabled) noexcept { directCnConnection_ = enabled; }
    bool directCnConnection() const noexcept { return directCnConnection_; }

    /// Pure O(1) memory-only lookup for virtualized delegates.
    /// Checks exact (url, targetSizePx) key first, then larger cached buckets in memory.
    /// Performs ZERO disk I/O and ZERO network activity.
    QPixmap cachedPixmap(const QString& url, int targetSizePx) const;

    /// Async image load. Handles `file://` local covers, in-memory byte-budgeted QCache LRU,
    /// async XDG disk cache, and bounded LIFO HTTP(S) fetches with CDN resize & host Referer.
    void loadImage(const QString& url, int targetSizePx, ImageCallback callback);

    void clearMemoryCache();
    void clearDiskCache();
    int64_t diskUsageBytes() const;

private:
    struct PendingRequest {
        int targetSizePx = 0;
        ImageCallback callback;
    };

    static QString normalizeUrl(const QString& raw);
    static int bucketSizeForTarget(int targetSizePx) noexcept;
    static QString rewriteCdnUrl(const QString& normalizedUrl, int targetSizePx);
    static bool isCnMusicCdnHost(const QString& url);
    static QString memoryKey(const QString& url, int targetSizePx);
    static int pixmapCostBytes(const QPixmap& pm) noexcept;
    static QPixmap scalePixmap(const QPixmap& src, int targetSizePx);
    static QImage decodeImageFromFile(const QString& path, int targetSizePx);
    static QImage decodeImageFromBytes(const QByteArray& bytes, int targetSizePx);

    QString diskPathForUrl(const QString& fetchUrl) const;
    void insertMemCache(const QString& normUrl, int targetSizePx, const QPixmap& pm);
    void enqueueHttpFetch(const QString& fetchUrl, const QString& normUrl);
    void pumpHttpQueue();
    void startHttpFetch(const QString& fetchUrl, const QString& normUrl);
    void deliverDecoded(const QString& flightKey,
                        const QString& normUrl,
                        const QHash<int, QImage>& decodedBySize,
                        int baseSizeKey);
    void deliverFailure(const QString& flightKey);
    void markFailed(const QString& key);
    bool isRecentlyFailed(const QString& key);
    void maybeScheduleDiskEviction();

    QString cacheDir_;
    mutable QCache<QString, QPixmap> memCache_;
    QHash<QString, QVarLengthArray<int, 6>> cachedSizesByUrl_;

    // Keyed by fetchKey (local path key or CDN-rewritten URL)
    QHash<QString, std::vector<PendingRequest>> inFlight_;
    // Pending HTTP downloads waiting for a concurrency slot (LIFO viewport priority)
    std::deque<std::pair<QString, QString>> pendingHttpQueue_; // (fetchUrl, normUrl)
    QHash<QString, QString> queuedHttpNormByFetch_;
    QSet<QNetworkReply*> activeReplies_;

    // Negative cache: fetchKey -> expiry timestamp (epoch ms)
    QHash<QString, int64_t> failedUrls_;

    QNetworkAccessManager nam_;
    QNetworkAccessManager directNam_;
    QThreadPool decodePool_;

    bool directCnConnection_ = true;
    std::atomic<bool> destroying_{false};
    std::atomic<int> diskWritesSinceEvict_{0};
    std::atomic<bool> diskEvictionRunning_{false};
};

} // namespace arris
