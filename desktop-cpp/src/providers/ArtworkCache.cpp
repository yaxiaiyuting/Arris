#include "providers/ArtworkCache.hpp"
#include "core/SettingsStore.hpp"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMetaObject>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <vector>

namespace arris {

namespace {

constexpr int kDiskEvictWriteInterval = 32;
constexpr int kMaxUnscaledImageDim = 2048;

bool hostMatches(const QString& host, const QLatin1StringView suffix) {
    return host == suffix || host.endsWith(QLatin1Char('.') + suffix);
}

int64_t nowMsUtc() {
    return QDateTime::currentMSecsSinceEpoch();
}

QImage readScaledImage(QImageReader& reader, int targetSizePx) {
    reader.setAutoTransform(true);
    const QSize origSize = reader.size();
    if (origSize.isValid() && origSize.width() > 0 && origSize.height() > 0) {
        if (targetSizePx > 0) {
            if (origSize.width() > targetSizePx || origSize.height() > targetSizePx) {
                reader.setScaledSize(
                    origSize.scaled(targetSizePx, targetSizePx, Qt::KeepAspectRatioByExpanding));
            }
        } else if (origSize.width() > kMaxUnscaledImageDim ||
                   origSize.height() > kMaxUnscaledImageDim) {
            reader.setScaledSize(origSize.scaled(kMaxUnscaledImageDim, kMaxUnscaledImageDim,
                                                 Qt::KeepAspectRatio));
        }
    }

    QImage img = reader.read();
    if (img.isNull()) return {};

    if (targetSizePx > 0 && (img.width() > targetSizePx || img.height() > targetSizePx)) {
        img = img.scaled(targetSizePx, targetSizePx, Qt::KeepAspectRatioByExpanding,
                         Qt::SmoothTransformation);
    } else if (targetSizePx <= 0 &&
               (img.width() > kMaxUnscaledImageDim || img.height() > kMaxUnscaledImageDim)) {
        img = img.scaled(kMaxUnscaledImageDim, kMaxUnscaledImageDim, Qt::KeepAspectRatio,
                         Qt::SmoothTransformation);
    }
    return img;
}

bool writeDiskCacheFile(const QString& cacheDir, const QString& diskPath, const QByteArray& bytes) {
    if (bytes.isEmpty()) return false;
    QSaveFile file(diskPath);
    if (!file.open(QIODevice::WriteOnly)) {
        QDir().mkpath(cacheDir);
        if (!file.open(QIODevice::WriteOnly)) {
            return false;
        }
    }
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

} // namespace

ArtworkCache::ArtworkCache(QString cacheDir, QObject* parent)
    : QObject(parent)
    , cacheDir_(cacheDir.isEmpty() ? defaultCacheDir() : std::move(cacheDir))
    , memCache_(kDefaultMemoryBudgetBytes) {
    QDir().mkpath(cacheDir_);
    directNam_.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    decodePool_.setMaxThreadCount(3);
}

ArtworkCache::~ArtworkCache() {
    destroying_.store(true, std::memory_order_release);
    pendingHttpQueue_.clear();
    queuedHttpNormByFetch_.clear();
    inFlight_.clear();

    const auto replies = activeReplies_;
    activeReplies_.clear();
    for (QNetworkReply* reply : replies) {
        if (!reply) continue;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }

    decodePool_.clear();
    decodePool_.waitForDone();
}

QString ArtworkCache::defaultCacheDir() {
    return SettingsStore::cacheDir() + QStringLiteral("/artwork");
}

QString ArtworkCache::refererForUrl(const QString& url) {
    const QString host = QUrl(url).host().trimmed().toLower();
    if (host.isEmpty()) return {};
    if (hostMatches(host, QLatin1StringView("hdslb.com")) ||
        hostMatches(host, QLatin1StringView("bilibili.com"))) {
        return QStringLiteral("https://www.bilibili.com/");
    }
    if (hostMatches(host, QLatin1StringView("qq.com")) ||
        hostMatches(host, QLatin1StringView("gtimg.cn")) ||
        hostMatches(host, QLatin1StringView("qpic.cn"))) {
        return QStringLiteral("https://y.qq.com/");
    }
    if (hostMatches(host, QLatin1StringView("126.net")) ||
        hostMatches(host, QLatin1StringView("163.com"))) {
        return QStringLiteral("https://music.163.com/");
    }
    return {};
}

bool ArtworkCache::isCnMusicCdnHost(const QString& url) {
    const QString host = QUrl(url).host().trimmed().toLower();
    if (host.isEmpty()) return false;
    return hostMatches(host, QLatin1StringView("126.net")) ||
           hostMatches(host, QLatin1StringView("qq.com")) ||
           hostMatches(host, QLatin1StringView("gtimg.cn")) ||
           hostMatches(host, QLatin1StringView("qpic.cn")) ||
           hostMatches(host, QLatin1StringView("hdslb.com"));
}

QString ArtworkCache::diskFileNameForUrl(const QString& url) {
    const QByteArray digest = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toHex()) + QStringLiteral(".img");
}

QString ArtworkCache::normalizeUrl(const QString& raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return {};
    if (trimmed.startsWith(QStringLiteral("//"))) {
        return QStringLiteral("https:") + trimmed;
    }
    if (trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)) {
        return QStringLiteral("https://") + trimmed.mid(7);
    }
    return trimmed;
}

int ArtworkCache::bucketSizeForTarget(int targetSizePx) noexcept {
    if (targetSizePx <= 0 || targetSizePx > 600) return 0;
    if (targetSizePx <= 160) return 160;
    if (targetSizePx <= 300) return 300;
    return 512;
}

QString ArtworkCache::rewriteCdnUrl(const QString& normalizedUrl, int targetSizePx) {
    const int bucket = bucketSizeForTarget(targetSizePx);
    if (bucket <= 0) return normalizedUrl;

    QUrl u(normalizedUrl);
    if (!u.isValid()) return normalizedUrl;
    const QString host = u.host().trimmed().toLower();
    if (host.isEmpty()) return normalizedUrl;

    if (hostMatches(host, QLatin1StringView("126.net"))) {
        QUrlQuery q(u);
        if (!q.hasQueryItem(QStringLiteral("param"))) {
            q.addQueryItem(QStringLiteral("param"),
                           QStringLiteral("%1y%1").arg(bucket));
            u.setQuery(q);
            return u.toString();
        }
        return normalizedUrl;
    }

    if (hostMatches(host, QLatin1StringView("y.qq.com")) ||
        hostMatches(host, QLatin1StringView("y.gtimg.cn")) ||
        hostMatches(host, QLatin1StringView("gtimg.cn"))) {
        if (bucket <= 300) {
            const int qqBucket = (bucket <= 160) ? 150 : 300;
            QString path = u.path();
            const QString repl = QStringLiteral("R%1x%1").arg(qqBucket);
            if (path.contains(QStringLiteral("R500x500"))) {
                path.replace(QStringLiteral("R500x500"), repl);
                u.setPath(path);
                return u.toString();
            }
            if (path.contains(QStringLiteral("R800x800"))) {
                path.replace(QStringLiteral("R800x800"), repl);
                u.setPath(path);
                return u.toString();
            }
        }
        return normalizedUrl;
    }

    if (hostMatches(host, QLatin1StringView("hdslb.com"))) {
        QString path = u.path();
        if (!path.isEmpty() && !path.contains(QLatin1Char('@'))) {
            path += QStringLiteral("@%1w_%1h_1c.webp").arg(bucket);
            u.setPath(path);
            return u.toString();
        }
        return normalizedUrl;
    }

    return normalizedUrl;
}

QString ArtworkCache::memoryKey(const QString& url, int targetSizePx) {
    return url + QLatin1Char('#') + QString::number(std::max(0, targetSizePx));
}

int ArtworkCache::pixmapCostBytes(const QPixmap& pm) noexcept {
    if (pm.isNull()) return 1;
    const int64_t bytes = int64_t{pm.width()} * int64_t{pm.height()} * 4;
    return static_cast<int>(std::clamp<int64_t>(bytes, 1, kDefaultMemoryBudgetBytes));
}

QPixmap ArtworkCache::scalePixmap(const QPixmap& src, int targetSizePx) {
    if (src.isNull() || targetSizePx <= 0) return src;
    if (src.width() <= targetSizePx && src.height() <= targetSizePx) return src;
    return src.scaled(targetSizePx, targetSizePx, Qt::KeepAspectRatioByExpanding,
                      Qt::SmoothTransformation);
}

QImage ArtworkCache::decodeImageFromFile(const QString& path, int targetSizePx) {
    QImageReader reader(path);
    return readScaledImage(reader, targetSizePx);
}

QImage ArtworkCache::decodeImageFromBytes(const QByteArray& bytes, int targetSizePx) {
    if (bytes.isEmpty()) return {};
    QBuffer buf;
    buf.setData(bytes);
    if (!buf.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&buf);
    return readScaledImage(reader, targetSizePx);
}

QString ArtworkCache::diskPathForUrl(const QString& fetchUrl) const {
    return cacheDir_ + QLatin1Char('/') + diskFileNameForUrl(fetchUrl);
}

void ArtworkCache::insertMemCache(const QString& normUrl, int targetSizePx, const QPixmap& pm) {
    if (pm.isNull()) return;
    const int sz = std::max(0, targetSizePx);
    memCache_.insert(memoryKey(normUrl, sz), new QPixmap(pm), pixmapCostBytes(pm));
    auto& sizes = cachedSizesByUrl_[normUrl];
    if (!sizes.contains(sz)) {
        sizes.push_back(sz);
    }
}

QPixmap ArtworkCache::cachedPixmap(const QString& url, int targetSizePx) const {
    const QString norm = normalizeUrl(url);
    if (norm.isEmpty()) return {};

    const int reqSize = std::max(0, targetSizePx);
    if (const QPixmap* exact = memCache_.object(memoryKey(norm, reqSize))) {
        return *exact;
    }

    // Check any larger cached size for this URL in memory (O(1) bounded scan).
    const auto it = cachedSizesByUrl_.constFind(norm);
    if (it != cachedSizesByUrl_.constEnd()) {
        int bestSize = -1;
        const QPixmap* bestPm = nullptr;
        for (int sz : it.value()) {
            if (reqSize > 0 && sz > 0 && sz < reqSize) continue;
            if (reqSize == 0 && sz != 0) continue;
            const QPixmap* pm = memCache_.object(memoryKey(norm, sz));
            if (!pm) continue;
            if (!bestPm) {
                bestPm = pm;
                bestSize = sz;
            } else if (sz > 0 && (bestSize == 0 || sz < bestSize)) {
                bestPm = pm;
                bestSize = sz;
            }
        }
        if (bestPm) return *bestPm;
    }

    // Fallback check against standard bucket sizes in memory.
    if (reqSize > 0) {
        static constexpr int kBuckets[] = {160, 300, 512, 0};
        for (int b : kBuckets) {
            if (b != 0 && b < reqSize) continue;
            if (const QPixmap* pm = memCache_.object(memoryKey(norm, b))) {
                return *pm;
            }
        }
    }

    return {};
}

void ArtworkCache::markFailed(const QString& key) {
    failedUrls_[key] = nowMsUtc() + kNegativeCacheTtlMs;
}

bool ArtworkCache::isRecentlyFailed(const QString& key) {
    const auto it = failedUrls_.find(key);
    if (it == failedUrls_.end()) return false;
    if (nowMsUtc() < it.value()) return true;
    failedUrls_.erase(it);
    return false;
}

void ArtworkCache::deliverFailure(const QString& flightKey) {
    const auto it = inFlight_.find(flightKey);
    if (it == inFlight_.end()) return;
    auto waiters = std::move(it.value());
    inFlight_.erase(it);
    for (const auto& w : waiters) {
        if (w.callback) w.callback(QPixmap{});
    }
}

void ArtworkCache::deliverDecoded(const QString& flightKey,
                                  const QString& normUrl,
                                  const QHash<int, QImage>& decodedBySize,
                                  int baseSizeKey) {
    const auto it = inFlight_.find(flightKey);
    if (it == inFlight_.end()) return;
    auto waiters = std::move(it.value());
    inFlight_.erase(it);

    QHash<int, QPixmap> pixBySize;
    pixBySize.reserve(decodedBySize.size());
    for (auto dit = decodedBySize.constBegin(); dit != decodedBySize.constEnd(); ++dit) {
        if (!dit.value().isNull()) {
            QPixmap pm = QPixmap::fromImage(dit.value());
            if (!pm.isNull()) {
                insertMemCache(normUrl, dit.key(), pm);
                pixBySize.insert(dit.key(), std::move(pm));
            }
        }
    }

    const QPixmap basePm = pixBySize.value(baseSizeKey);
    for (const auto& w : waiters) {
        const int sz = std::max(0, w.targetSizePx);
        QPixmap out = pixBySize.value(sz);
        if (out.isNull() && !basePm.isNull()) {
            out = scalePixmap(basePm, sz);
            if (!out.isNull()) {
                insertMemCache(normUrl, sz, out);
                pixBySize.insert(sz, out);
            }
        }
        if (w.callback) w.callback(out);
    }
}

void ArtworkCache::loadImage(const QString& url, int targetSizePx, ImageCallback callback) {
    if (!callback || destroying_.load(std::memory_order_acquire)) return;
    const QString norm = normalizeUrl(url);
    if (norm.isEmpty()) {
        callback(QPixmap{});
        return;
    }

    const int reqSize = std::max(0, targetSizePx);
    const QString memKey = memoryKey(norm, reqSize);
    if (const QPixmap* cached = memCache_.object(memKey)) {
        callback(*cached);
        return;
    }

    // If a larger version is already in memory, scale once in RAM without touching disk/network.
    if (reqSize > 0) {
        const QPixmap larger = cachedPixmap(norm, reqSize);
        if (!larger.isNull() && (larger.width() >= reqSize || larger.height() >= reqSize)) {
            QPixmap scaled = scalePixmap(larger, reqSize);
            insertMemCache(norm, reqSize, scaled);
            callback(scaled);
            return;
        }
    }

    // Local file:// or absolute local cover path — decode strictly off the main thread.
    if (norm.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive) ||
        QFileInfo(norm).isAbsolute()) {
        const QString localPath = norm.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)
            ? QUrl(norm).toLocalFile()
            : norm;
        if (localPath.isEmpty()) {
            callback(QPixmap{});
            return;
        }
        const QString flightKey = QStringLiteral("local:") + localPath + QLatin1Char('#') +
                                  QString::number(bucketSizeForTarget(reqSize));
        if (isRecentlyFailed(flightKey)) {
            callback(QPixmap{});
            return;
        }

        auto& waiters = inFlight_[flightKey];
        const bool alreadyRunning = !waiters.empty();
        waiters.push_back(PendingRequest{reqSize, std::move(callback)});
        if (alreadyRunning) return;

        const int decodeTarget = (reqSize > 0) ? std::max(reqSize, bucketSizeForTarget(reqSize)) : 0;
        QPointer<ArtworkCache> self(this);
        decodePool_.start([this, self, flightKey, norm, localPath, reqSize, decodeTarget]() {
            if (destroying_.load(std::memory_order_acquire)) return;
            QImage base = decodeImageFromFile(localPath, decodeTarget);
            QHash<int, QImage> decoded;
            if (!base.isNull()) {
                if (reqSize > 0 && reqSize != decodeTarget) {
                    decoded.insert(reqSize, base.scaled(reqSize, reqSize,
                                                        Qt::KeepAspectRatioByExpanding,
                                                        Qt::SmoothTransformation));
                }
                decoded.insert(decodeTarget, std::move(base));
            }
            QMetaObject::invokeMethod(
                this,
                [self, flightKey, norm, decoded = std::move(decoded), decodeTarget]() {
                    if (!self || self->destroying_.load(std::memory_order_acquire)) return;
                    if (decoded.isEmpty()) {
                        self->markFailed(flightKey);
                        self->deliverFailure(flightKey);
                    } else {
                        self->deliverDecoded(flightKey, norm, decoded, decodeTarget);
                    }
                },
                Qt::QueuedConnection);
        });
        return;
    }

    if (!norm.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive) &&
        !norm.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)) {
        callback(QPixmap{});
        return;
    }

    const QString fetchUrl = rewriteCdnUrl(norm, reqSize);
    if (isRecentlyFailed(fetchUrl)) {
        callback(QPixmap{});
        return;
    }

    // Deduplicate in-flight requests (covering async disk check, HTTP queue, active HTTP, and decode).
    auto& waiters = inFlight_[fetchUrl];
    const bool alreadyRunning = !waiters.empty();
    waiters.push_back(PendingRequest{reqSize, std::move(callback)});
    if (alreadyRunning) {
        // If this URL is sitting in the pending HTTP queue, promote it to LIFO back (viewport priority).
        if (queuedHttpNormByFetch_.contains(fetchUrl)) {
            pendingHttpQueue_.push_back({fetchUrl, norm});
        }
        return;
    }

    // Async disk cache lookup & decode on decodePool_ (zero disk I/O on GUI thread).
    const QString diskPath = diskPathForUrl(fetchUrl);
    const int decodeTarget = (reqSize > 0) ? std::max(reqSize, bucketSizeForTarget(reqSize)) : 0;
    QPointer<ArtworkCache> self(this);
    decodePool_.start([this, self, fetchUrl, norm, diskPath, reqSize, decodeTarget]() {
        if (destroying_.load(std::memory_order_acquire)) return;

        bool diskHit = false;
        QHash<int, QImage> decoded;
        if (QFileInfo::exists(diskPath)) {
            QImage base = decodeImageFromFile(diskPath, decodeTarget);
            if (!base.isNull()) {
                diskHit = true;
                if (reqSize > 0 && reqSize != decodeTarget) {
                    decoded.insert(reqSize, base.scaled(reqSize, reqSize,
                                                        Qt::KeepAspectRatioByExpanding,
                                                        Qt::SmoothTransformation));
                }
                decoded.insert(decodeTarget, std::move(base));
            } else {
                // Corrupt disk cache entry — unlink off the GUI thread before network refetch.
                QFile::remove(diskPath);
            }
        }

        QMetaObject::invokeMethod(
            this,
            [self, fetchUrl, norm, diskHit, decoded = std::move(decoded), decodeTarget]() {
                if (!self || self->destroying_.load(std::memory_order_acquire)) return;
                if (diskHit) {
                    self->deliverDecoded(fetchUrl, norm, decoded, decodeTarget);
                } else {
                    self->enqueueHttpFetch(fetchUrl, norm);
                }
            },
            Qt::QueuedConnection);
    });
}

void ArtworkCache::enqueueHttpFetch(const QString& fetchUrl, const QString& normUrl) {
    if (destroying_.load(std::memory_order_acquire)) return;
    if (!inFlight_.contains(fetchUrl)) return;
    queuedHttpNormByFetch_.insert(fetchUrl, normUrl);
    pendingHttpQueue_.push_back({fetchUrl, normUrl});
    pumpHttpQueue();
}

void ArtworkCache::pumpHttpQueue() {
    while (!destroying_.load(std::memory_order_acquire) &&
           activeReplies_.size() < kMaxConcurrentHttp &&
           !pendingHttpQueue_.empty()) {
        // Pop from the back (LIFO) so freshly-scrolled viewport items load immediately.
        auto [fetchUrl, normUrl] = std::move(pendingHttpQueue_.back());
        pendingHttpQueue_.pop_back();

        if (!queuedHttpNormByFetch_.remove(fetchUrl)) {
            // Duplicate promotion entry already started or cancelled.
            continue;
        }
        if (!inFlight_.contains(fetchUrl)) {
            continue;
        }
        startHttpFetch(fetchUrl, normUrl);
    }
}

void ArtworkCache::startHttpFetch(const QString& fetchUrl, const QString& normUrl) {
    QNetworkRequest req{QUrl(fetchUrl)};
    req.setRawHeader("User-Agent", kUserAgent);
    const QString ref = refererForUrl(fetchUrl);
    if (!ref.isEmpty()) {
        req.setRawHeader("Referer", ref.toUtf8());
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    req.setTransferTimeout(15000);

    QNetworkAccessManager& mgr = (directCnConnection_ && isCnMusicCdnHost(fetchUrl))
        ? directNam_
        : nam_;
    QNetworkReply* reply = mgr.get(req);
    activeReplies_.insert(reply);

    auto buffer = std::make_shared<QByteArray>();
    auto oversized = std::make_shared<bool>(false);

    connect(reply, &QNetworkReply::metaDataChanged, this, [reply, oversized]() {
        const QVariant lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
        if (lenVar.isValid() && lenVar.toLongLong() > kMaxResponseBytes) {
            *oversized = true;
            reply->abort();
        }
    });

    connect(reply, &QNetworkReply::readyRead, this, [reply, buffer, oversized]() {
        if (*oversized) {
            reply->readAll();
            return;
        }
        const QByteArray chunk = reply->readAll();
        if (buffer->size() + chunk.size() > kMaxResponseBytes) {
            *oversized = true;
            buffer->clear();
            reply->abort();
            return;
        }
        buffer->append(chunk);
    });

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, fetchUrl, normUrl, buffer, oversized]() {
                activeReplies_.remove(reply);
                const bool httpOk = !(*oversized) && (reply->error() == QNetworkReply::NoError);
                if (httpOk) {
                    const QByteArray rem = reply->readAll();
                    if (buffer->size() + rem.size() <= kMaxResponseBytes) {
                        buffer->append(rem);
                    } else {
                        *oversized = true;
                        buffer->clear();
                    }
                }
                reply->deleteLater();

                if (destroying_.load(std::memory_order_acquire)) return;

                // Free the HTTP slot immediately so the next viewport row starts downloading.
                pumpHttpQueue();

                if (!httpOk || *oversized || buffer->isEmpty()) {
                    markFailed(fetchUrl);
                    deliverFailure(fetchUrl);
                    return;
                }

                // Collect distinct target sizes across all current waiters so we scale ONCE per size.
                QVarLengthArray<int, 8> distinctSizes;
                bool hasUnscaled = false;
                int maxTarget = 0;
                if (const auto it = inFlight_.constFind(fetchUrl); it != inFlight_.constEnd()) {
                    for (const auto& w : it.value()) {
                        const int sz = std::max(0, w.targetSizePx);
                        if (!distinctSizes.contains(sz)) {
                            distinctSizes.push_back(sz);
                        }
                        if (sz == 0) hasUnscaled = true;
                        else maxTarget = std::max(maxTarget, sz);
                    }
                }
                if (distinctSizes.isEmpty()) {
                    return;
                }

                const int baseSizeKey = hasUnscaled ? 0 : maxTarget;
                const QByteArray rawBytes = std::move(*buffer);
                const QString diskPath = diskPathForUrl(fetchUrl);
                const QString cacheDirCopy = cacheDir_;

                QPointer<ArtworkCache> self(this);
                decodePool_.start([this, self, fetchUrl, normUrl, rawBytes, distinctSizes,
                                   baseSizeKey, diskPath, cacheDirCopy]() {
                    if (destroying_.load(std::memory_order_acquire)) return;

                    QImage base = decodeImageFromBytes(rawBytes, baseSizeKey);
                    QHash<int, QImage> decoded;
                    bool wroteDisk = false;
                    if (!base.isNull()) {
                        wroteDisk = writeDiskCacheFile(cacheDirCopy, diskPath, rawBytes);
                        for (int sz : distinctSizes) {
                            if (sz == baseSizeKey) continue;
                            if (sz > 0 && (base.width() > sz || base.height() > sz)) {
                                decoded.insert(sz, base.scaled(sz, sz,
                                                               Qt::KeepAspectRatioByExpanding,
                                                               Qt::SmoothTransformation));
                            } else {
                                decoded.insert(sz, base);
                            }
                        }
                        decoded.insert(baseSizeKey, std::move(base));
                    }

                    QMetaObject::invokeMethod(
                        this,
                        [self, fetchUrl, normUrl, decoded = std::move(decoded),
                         baseSizeKey, wroteDisk]() {
                            if (!self || self->destroying_.load(std::memory_order_acquire)) return;
                            if (decoded.isEmpty()) {
                                self->markFailed(fetchUrl);
                                self->deliverFailure(fetchUrl);
                            } else {
                                self->deliverDecoded(fetchUrl, normUrl, decoded, baseSizeKey);
                                if (wroteDisk) {
                                    self->maybeScheduleDiskEviction();
                                }
                            }
                        },
                        Qt::QueuedConnection);
                });
            });
}

void ArtworkCache::maybeScheduleDiskEviction() {
    if (destroying_.load(std::memory_order_acquire)) return;
    if (diskWritesSinceEvict_.fetch_add(1, std::memory_order_relaxed) + 1 < kDiskEvictWriteInterval) {
        return;
    }
    diskWritesSinceEvict_.store(0, std::memory_order_relaxed);
    bool expected = false;
    if (!diskEvictionRunning_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }

    const QString dirCopy = cacheDir_;
    decodePool_.start([this, dirCopy]() {
        struct DiskFileEntry {
            QString path;
            int64_t size = 0;
            int64_t mtimeMs = 0;
        };
        std::vector<DiskFileEntry> files;
        int64_t total = 0;
        QDirIterator it(dirCopy, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            if (destroying_.load(std::memory_order_acquire)) break;
            const QString path = it.next();
            const QFileInfo fi = it.fileInfo();
            const int64_t sz = fi.size();
            total += sz;
            files.push_back(DiskFileEntry{path, sz, fi.lastModified().toMSecsSinceEpoch()});
        }

        if (!destroying_.load(std::memory_order_acquire) && total > kMaxDiskCacheBytes) {
            std::sort(files.begin(), files.end(),
                      [](const DiskFileEntry& a, const DiskFileEntry& b) {
                          return a.mtimeMs < b.mtimeMs;
                      });
            const int64_t targetBytes = (kMaxDiskCacheBytes * 85) / 100;
            for (const auto& f : files) {
                if (destroying_.load(std::memory_order_acquire) || total <= targetBytes) break;
                if (QFile::remove(f.path)) {
                    total -= f.size;
                }
            }
        }
        diskEvictionRunning_.store(false, std::memory_order_release);
    });
}

void ArtworkCache::clearMemoryCache() {
    memCache_.clear();
    cachedSizesByUrl_.clear();
    failedUrls_.clear();
}

void ArtworkCache::clearDiskCache() {
    failedUrls_.clear();
    QDir dir(cacheDir_);
    if (!dir.exists()) return;
    QDirIterator it(cacheDir_, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile::remove(it.next());
    }
}

int64_t ArtworkCache::diskUsageBytes() const {
    int64_t total = 0;
    QDirIterator it(cacheDir_, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

} // namespace arris
