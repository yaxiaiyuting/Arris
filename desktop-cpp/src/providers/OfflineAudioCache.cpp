#include "providers/OfflineAudioCache.hpp"
#include "core/SettingsStore.hpp"

#include "core/QualityLadder.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QUrl>

#include <algorithm>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <cstdio>
#endif

namespace arris {

namespace {

int64_t nowMsUtc() {
    return QDateTime::currentMSecsSinceEpoch();
}

bool hostMatches(const QString& host, const QLatin1StringView suffix) {
    return host == suffix || host.endsWith(QLatin1Char('.') + suffix);
}

QString normalizeExt(const QString& rawExt) {
    QString e = rawExt.trimmed().toLower();
    if (e.startsWith(QLatin1Char('.'))) e.remove(0, 1);
    if (e.isEmpty()) return QStringLiteral("audio");
    QString clean;
    clean.reserve(e.size());
    for (QChar ch : e) {
        if (ch.isLetterOrNumber()) clean.append(ch);
    }
    return clean.isEmpty() ? QStringLiteral("audio") : clean;
}

QString extFromUrlOrResult(const SongUrlResult& urlResult) {
    if (!urlResult.type.empty()) {
        return normalizeExt(QString::fromStdString(urlResult.type));
    }
    const QString url = QString::fromStdString(urlResult.url);
    const QString path = url.section(QLatin1Char('?'), 0, 0);
    const QString file = path.section(QLatin1Char('/'), -1);
    const qsizetype dot = file.lastIndexOf(QLatin1Char('.'));
    if (dot >= 0 && dot + 1 < file.size()) {
        return normalizeExt(file.mid(dot + 1));
    }
    return QStringLiteral("mp3");
}

void invokeDoneList(const std::vector<OfflineAudioCache::DoneCallback>& callbacks,
                    bool ok,
                    const QString& localPath,
                    const QString& error) {
    for (const auto& cb : callbacks) {
        if (cb) cb(ok, localPath, error);
    }
}

} // namespace

OfflineAudioCache::OfflineAudioCache(QString cacheDir, int limitMb, QObject* parent)
    : QObject(parent)
    , cacheDir_(cacheDir.isEmpty() ? defaultCacheDir() : std::move(cacheDir))
    , limitMb_(clampLimitMb(limitMb))
    , limitBytes_(int64_t{limitMb_} * 1024 * 1024) {
    saveIndexTimer_.setSingleShot(true);
    saveIndexTimer_.setInterval(kSaveIndexDebounceMs);
    connect(&saveIndexTimer_, &QTimer::timeout, this, &OfflineAudioCache::flushPendingIndexSave);

    QDir().mkpath(cacheDir_);
    loadIndex();
    pruneMissingEntries();
}

OfflineAudioCache::~OfflineAudioCache() {
    destroying_ = true;
    saveIndexTimer_.stop();
    if (indexDirty_) {
        indexDirty_ = false;
        saveIndex();
    }
    queue_.clear();
    abortActiveDownload(nullptr);
}

QString OfflineAudioCache::defaultCacheDir() {
    return SettingsStore::dataDir() + QStringLiteral("/offline/audio");
}

int OfflineAudioCache::clampLimitMb(int limitMb) noexcept {
    return std::clamp(limitMb, kMinLimitMb, kMaxLimitMb);
}

QString OfflineAudioCache::songKey(int64_t songId, const std::string& level) {
    const QString lvl = level.empty()
        ? QStringLiteral("exhigh")
        : QString::fromStdString(level);
    return QStringLiteral("song:%1:%2").arg(songId).arg(lvl);
}

QString OfflineAudioCache::trialSuffix(int64_t startMs, int64_t endMs) {
    return QStringLiteral("~trial_%1_%2").arg(startMs).arg(endMs);
}

QString OfflineAudioCache::trialSongKey(int64_t songId,
                                        const std::string& level,
                                        int64_t startMs,
                                        int64_t endMs) {
    return songKey(songId, level) + trialSuffix(startMs, endMs);
}

QString OfflineAudioCache::biliKeyFromUrl(const QString& url) {
    const QString path = url.section(QLatin1Char('?'), 0, 0);
    const QString base = path.section(QLatin1Char('/'), -1).trimmed();
    if (base.isEmpty()) return {};
    return QStringLiteral("bili:") + base;
}

QString OfflineAudioCache::cacheKeyFor(const SongItem& song, const SongUrlResult& urlResult) {
    if (!urlResult.cacheKey.empty()) {
        QString key = QString::fromStdString(urlResult.cacheKey);
        if (urlResult.isTrial && !key.contains(QStringLiteral("~trial_"))) {
            key += trialSuffix(urlResult.trialStartMs, urlResult.trialEndMs);
        }
        return key;
    }
    if (song.resolvedSource() == MusicSource::Bilibili) {
        const QString bKey = biliKeyFromUrl(QString::fromStdString(urlResult.url));
        if (!bKey.isEmpty()) {
            return urlResult.isTrial
                ? bKey + trialSuffix(urlResult.trialStartMs, urlResult.trialEndMs)
                : bKey;
        }
    }
    const std::string level = !urlResult.actualLevel.empty()
        ? urlResult.actualLevel
        : (!urlResult.requestedLevel.empty() ? urlResult.requestedLevel : "exhigh");
    if (urlResult.isTrial) {
        return trialSongKey(song.id, level, urlResult.trialStartMs, urlResult.trialEndMs);
    }
    return songKey(song.id, level);
}

QString OfflineAudioCache::safeFileNameForKey(const QString& cacheKey, const QString& ext) {
    const QByteArray hash =
        QCryptographicHash::hash(cacheKey.toUtf8(), QCryptographicHash::Sha256).toHex();
    QString prefix;
    prefix.reserve(std::min<qsizetype>(cacheKey.size(), 40));
    for (QChar ch : cacheKey) {
        if (prefix.size() >= 40) break;
        if (ch.isLetterOrNumber() || ch == QLatin1Char('-') || ch == QLatin1Char('_') ||
            ch == QLatin1Char('.')) {
            prefix.append(ch);
        } else {
            prefix.append(QLatin1Char('_'));
        }
    }
    return prefix + QLatin1Char('_') + QString::fromLatin1(hash.left(12)) +
           QLatin1Char('.') + normalizeExt(ext);
}

QString OfflineAudioCache::defaultRefererFor(const SongItem& song, const QUrl& url) {
    const QString host = url.host().trimmed().toLower();
    if (hostMatches(host, QLatin1StringView("126.net")) ||
        hostMatches(host, QLatin1StringView("163.com"))) {
        return QStringLiteral("https://music.163.com/");
    }
    if (hostMatches(host, QLatin1StringView("qq.com")) ||
        hostMatches(host, QLatin1StringView("gtimg.cn")) ||
        hostMatches(host, QLatin1StringView("qpic.cn"))) {
        return QStringLiteral("https://y.qq.com/");
    }
    if (hostMatches(host, QLatin1StringView("bilivideo.com")) ||
        hostMatches(host, QLatin1StringView("hdslb.com")) ||
        hostMatches(host, QLatin1StringView("bilibili.com"))) {
        return QStringLiteral("https://www.bilibili.com/");
    }
    switch (song.resolvedSource()) {
        case MusicSource::Netease:  return QStringLiteral("https://music.163.com/");
        case MusicSource::QqMusic:  return QStringLiteral("https://y.qq.com/");
        case MusicSource::Bilibili: return QStringLiteral("https://www.bilibili.com/");
        case MusicSource::Local:    return {};
    }
    return {};
}

bool OfflineAudioCache::isRejectedContentType(const QString& contentType) {
    const QString ct = contentType.trimmed().toLower();
    if (ct.isEmpty()) return false;
    return ct.startsWith(QStringLiteral("text/html")) ||
           ct.startsWith(QStringLiteral("application/json")) ||
           ct.startsWith(QStringLiteral("text/json")) ||
           ct.startsWith(QStringLiteral("text/plain")) ||
           ct.startsWith(QStringLiteral("application/xml")) ||
           ct.startsWith(QStringLiteral("text/xml"));
}

QString OfflineAudioCache::indexPath() const {
    return cacheDir_ + QStringLiteral("/index.json");
}

void OfflineAudioCache::scheduleSaveIndex() {
    indexDirty_ = true;
    if (!destroying_ && !saveIndexTimer_.isActive()) {
        saveIndexTimer_.start();
    }
}

void OfflineAudioCache::flushPendingIndexSave() {
    if (!indexDirty_) return;
    indexDirty_ = false;
    saveIndex();
}

void OfflineAudioCache::setLimitMb(int limitMb) {
    const int clamped = clampLimitMb(limitMb);
    const int64_t newBytes = int64_t{clamped} * 1024 * 1024;
    if (clamped == limitMb_ && newBytes == limitBytes_) return;
    limitMb_ = clamped;
    limitBytes_ = newBytes;
    const int evicted = evictIfNeeded();
    if (evicted > 0) {
        saveIndex();
        emit cacheChanged();
    }
}

void OfflineAudioCache::setLimitBytes(int64_t bytes) {
    const int64_t clampedBytes = std::max<int64_t>(0, bytes);
    const int newMb = clampLimitMb(static_cast<int>(clampedBytes / (1024 * 1024)));
    if (clampedBytes == limitBytes_ && newMb == limitMb_) return;
    limitBytes_ = clampedBytes;
    limitMb_ = newMb;
    const int evicted = evictIfNeeded();
    if (evicted > 0) {
        saveIndex();
        emit cacheChanged();
    }
}

std::optional<CachedAudioHit> OfflineAudioCache::findCachedPath(
    const SongItem& song,
    const std::string& preferredLevel,
    bool allowTrial) {
    const TrackKey target = song.trackKey();
    int bestIdx = -1;
    bool bestExact = false;
    int bestQualityIdx = -2;
    bool bestIsTrial = true;

    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        if (e.song.trackKey() != target) continue;
        if (e.isTrial && !allowTrial) continue;
        const QString fullPath = cacheDir_ + QLatin1Char('/') + e.fileName;
        if (!QFileInfo::exists(fullPath)) continue;

        const bool exact = !preferredLevel.empty() &&
                           e.level.toStdString() == preferredLevel;
        const int qIdx = QualityLadder::indexForQuality(e.level.toStdString());

        bool better = false;
        if (bestIdx < 0) {
            better = true;
        } else if (!e.isTrial && bestIsTrial) {
            better = true;
        } else if (e.isTrial == bestIsTrial) {
            if (exact && !bestExact) {
                better = true;
            } else if (exact == bestExact && qIdx > bestQualityIdx) {
                better = true;
            }
        }
        if (better) {
            bestIdx = static_cast<int>(i);
            bestExact = exact;
            bestQualityIdx = qIdx;
            bestIsTrial = e.isTrial;
        }
    }

    if (bestIdx < 0) return std::nullopt;
    auto& hitEntry = entries_[static_cast<size_t>(bestIdx)];
    hitEntry.lastAccessMs = nowMsUtc();
    scheduleSaveIndex();

    CachedAudioHit hit;
    hit.localPath = cacheDir_ + QLatin1Char('/') + hitEntry.fileName;
    hit.metadata = hitEntry;
    return hit;
}

void OfflineAudioCache::downloadTrack(const SongItem& song,
                                      const SongUrlResult& urlResult,
                                      ProgressCallback onProgress,
                                      DoneCallback onDone) {
    if (destroying_) {
        if (onDone) onDone(false, {}, QStringLiteral("已取消"));
        return;
    }
    if (!urlResult.ok || urlResult.url.empty()) {
        if (onDone) onDone(false, {}, QStringLiteral("无效的播放地址"));
        return;
    }

    const QString key = cacheKeyFor(song, urlResult);

    // Deduplicate against currently active download.
    if (activeJob_ && activeJob_->cacheKey == key) {
        if (onProgress) activeJob_->progressCallbacks.push_back(std::move(onProgress));
        if (onDone) activeJob_->doneCallbacks.push_back(std::move(onDone));
        return;
    }

    // Deduplicate against already-queued downloads.
    for (auto& existing : queue_) {
        if (existing.cacheKey == key) {
            if (onProgress) existing.progressCallbacks.push_back(std::move(onProgress));
            if (onDone) existing.doneCallbacks.push_back(std::move(onDone));
            return;
        }
    }

    DownloadJob job;
    job.song = song;
    job.urlResult = urlResult;
    job.cacheKey = key;
    job.ext = extFromUrlOrResult(urlResult);
    if (onProgress) job.progressCallbacks.push_back(std::move(onProgress));
    if (onDone) job.doneCallbacks.push_back(std::move(onDone));
    queue_.push_back(std::move(job));
    if (!activeReply_) {
        startNextDownload();
    }
}

void OfflineAudioCache::abortActiveDownload(std::vector<DoneCallback>* outCallbacks) {
    if (activeReply_) {
        activeReply_->disconnect(this);
        activeReply_->abort();
        activeReply_->deleteLater();
        activeReply_ = nullptr;
    }
    if (activeFile_) {
        if (activeFile_->isOpen()) {
            activeFile_->close();
        }
        activeFile_.reset();
    }
    if (!activePendingPath_.isEmpty()) {
        QFile::remove(activePendingPath_);
        activePendingPath_.clear();
    }
    if (activeJob_) {
        if (outCallbacks) {
            for (auto& cb : activeJob_->doneCallbacks) {
                if (cb) outCallbacks->push_back(std::move(cb));
            }
        }
        activeJob_.reset();
    }
}

void OfflineAudioCache::startNextDownload() {
    if (destroying_ || queue_.empty() || activeReply_) return;
    DownloadJob job = std::move(queue_.front());
    queue_.pop_front();

    QDir().mkpath(cacheDir_);
    const QString finalName = safeFileNameForKey(job.cacheKey, job.ext);
    const QString finalPath = cacheDir_ + QLatin1Char('/') + finalName;
    const QString pendingPath = finalPath + QStringLiteral(".pending");

    QFile::remove(pendingPath);
    auto file = std::make_shared<QFile>(pendingPath);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        invokeDoneList(job.doneCallbacks, false, {}, QStringLiteral("无法创建临时缓存文件"));
        startNextDownload();
        return;
    }

    const QUrl reqUrl(QString::fromStdString(job.urlResult.url));
    QNetworkRequest req(reqUrl);
    bool hasUa = false;
    bool hasRef = false;
    for (const auto& [k, v] : job.urlResult.httpHeaders) {
        const QByteArray keyBytes = QByteArray::fromStdString(k);
        const QByteArray lowerKey = keyBytes.trimmed().toLower();
        if (lowerKey == "user-agent") hasUa = true;
        if (lowerKey == "referer") hasRef = true;
        req.setRawHeader(keyBytes, QByteArray::fromStdString(v));
    }
    if (!hasUa) {
        req.setRawHeader("User-Agent", kDefaultUserAgent);
    }
    if (!hasRef) {
        const QString defRef = defaultRefererFor(job.song, reqUrl);
        if (!defRef.isEmpty()) {
            req.setRawHeader("Referer", defRef.toUtf8());
        }
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    req.setTransferTimeout(60000);

    QNetworkReply* reply = nam_.get(req);
    activeReply_ = reply;
    activeFile_ = file;
    activePendingPath_ = pendingPath;
    activeJob_ = std::move(job);

    auto abortReason = std::make_shared<QString>();

    connect(reply, &QNetworkReply::metaDataChanged, this, [reply, abortReason]() {
        if (!abortReason->isEmpty()) return;
        const QVariant statusVar = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        if (statusVar.isValid()) {
            const int status = statusVar.toInt();
            if (status >= 400) {
                *abortReason = QStringLiteral("HTTP %1").arg(status);
                reply->abort();
                return;
            }
        }
        const QString ct = reply->header(QNetworkRequest::ContentTypeHeader).toString();
        if (isRejectedContentType(ct)) {
            *abortReason = QStringLiteral("无效的音频内容类型: %1").arg(ct);
            reply->abort();
        }
    });

    connect(reply, &QNetworkReply::readyRead, this, [reply, file, abortReason]() {
        if (!abortReason->isEmpty()) {
            reply->readAll();
            return;
        }
        if (!file->isOpen()) return;
        const QByteArray chunk = reply->readAll();
        if (chunk.isEmpty()) return;
        const qint64 written = file->write(chunk);
        if (written != chunk.size() || file->error() != QFile::NoError) {
            *abortReason = QStringLiteral("写入缓存文件失败");
            reply->abort();
        }
    });

    connect(reply, &QNetworkReply::downloadProgress, this,
            [this, reply](qint64 received, qint64 total) {
                if (destroying_ || activeReply_ != reply || !activeJob_) return;
                const auto cbs = activeJob_->progressCallbacks;
                for (const auto& cb : cbs) {
                    if (cb) cb(received, total);
                }
            });

    QPointer<OfflineAudioCache> self(this);
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, file, pendingPath, finalPath, abortReason]() {
                if (!self || self->destroying_) {
                    if (file->isOpen()) file->close();
                    reply->deleteLater();
                    return;
                }
                if (self->activeReply_ != reply || !self->activeJob_) {
                    if (file->isOpen()) file->close();
                    reply->deleteLater();
                    return;
                }

                DownloadJob job = std::move(*self->activeJob_);
                self->activeJob_.reset();
                self->activeReply_ = nullptr;
                self->activeFile_.reset();
                self->activePendingPath_.clear();

                if (file->isOpen()) {
                    if (abortReason->isEmpty()) {
                        const QByteArray rem = reply->readAll();
                        if (!rem.isEmpty()) {
                            const qint64 written = file->write(rem);
                            if (written != rem.size() || file->error() != QFile::NoError) {
                                *abortReason = QStringLiteral("写入缓存文件失败");
                            }
                        }
                    }
                    if (!file->flush() || file->error() != QFile::NoError) {
                        if (abortReason->isEmpty()) {
                            *abortReason = QStringLiteral("写入缓存文件失败");
                        }
                    }
                    file->close();
                }

                const QVariant statusVar = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
                const int httpStatus = statusVar.isValid() ? statusVar.toInt() : 200;
                const QString ct = reply->header(QNetworkRequest::ContentTypeHeader).toString();
                const bool replyOk = (reply->error() == QNetworkReply::NoError);
                const QString netErr = reply->errorString();
                reply->deleteLater();

                QString errStr = *abortReason;
                if (errStr.isEmpty() && !replyOk) {
                    errStr = netErr;
                } else if (errStr.isEmpty() && (httpStatus < 200 || httpStatus >= 300)) {
                    errStr = QStringLiteral("HTTP %1").arg(httpStatus);
                } else if (errStr.isEmpty() && isRejectedContentType(ct)) {
                    errStr = QStringLiteral("无效的音频内容类型: %1").arg(ct);
                } else if (errStr.isEmpty() && QFileInfo(pendingPath).size() <= 0) {
                    errStr = QStringLiteral("下载音频为空文件");
                }

                if (!errStr.isEmpty()) {
                    QFile::remove(pendingPath);
                    invokeDoneList(job.doneCallbacks, false, {}, errStr);
                    if (self && !self->destroying_) self->startNextDownload();
                    return;
                }

                const std::string level = !job.urlResult.actualLevel.empty()
                    ? job.urlResult.actualLevel
                    : (!job.urlResult.requestedLevel.empty() ? job.urlResult.requestedLevel : "exhigh");
                const bool committed = self->commitPendingFile(
                    job.cacheKey,
                    job.song,
                    level,
                    job.urlResult.isTrial,
                    job.urlResult.trialStartMs,
                    job.urlResult.trialEndMs,
                    job.ext,
                    pendingPath,
                    job.urlResult.br);

                if (committed) {
                    invokeDoneList(job.doneCallbacks, true, finalPath, {});
                } else {
                    QFile::remove(pendingPath);
                    invokeDoneList(job.doneCallbacks, false, {}, QStringLiteral("提交缓存文件失败"));
                }
                if (self && !self->destroying_) self->startNextDownload();
            });
}

bool OfflineAudioCache::commitPendingFile(const QString& cacheKey,
                                          const SongItem& song,
                                          const std::string& level,
                                          bool isTrial,
                                          int64_t trialStartMs,
                                          int64_t trialEndMs,
                                          const QString& ext,
                                          const QString& pendingFilePath,
                                          int64_t brBps,
                                          int64_t nowMs) {
    if (cacheKey.isEmpty()) return false;
    const QFileInfo pendingInfo(pendingFilePath);
    if (!pendingInfo.exists() || !pendingInfo.isFile()) return false;

    const int64_t fileSize = pendingInfo.size();
    if (fileSize <= 0) return false;
    if (limitBytes_ >= 0 && fileSize > limitBytes_) {
        // Single file exceeds the configured cache limit; do not commit and then self-evict.
        return false;
    }

    QDir().mkpath(cacheDir_);

    const QString finalName = safeFileNameForKey(cacheKey, ext);
    const QString finalPath = cacheDir_ + QLatin1Char('/') + finalName;

    // Replace in place. Never delete a good cache entry before the move succeeds.
#ifdef Q_OS_WIN
    const auto source = QDir::toNativeSeparators(pendingFilePath).toStdWString();
    const auto target = QDir::toNativeSeparators(finalPath).toStdWString();
    if (!MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        return false;
    }
#else
    const QByteArray srcEnc = QFile::encodeName(pendingFilePath);
    const QByteArray dstEnc = QFile::encodeName(finalPath);
    if (::rename(srcEnc.constData(), dstEnc.constData()) != 0) {
        return false;
    }
#endif

    const int64_t ts = (nowMs >= 0) ? nowMs : nowMsUtc();

    // Remove previous entry for the same cacheKey, unlinking old file if extension changed.
    auto it = entries_.begin();
    while (it != entries_.end()) {
        if (it->cacheKey == cacheKey) {
            if (it->fileName != finalName) {
                removeEntryFile(*it);
            }
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }

    CachedAudioEntry entry;
    entry.cacheKey = cacheKey;
    entry.fileName = finalName;
    entry.sizeBytes = fileSize;
    entry.lastAccessMs = ts;
    entry.brBps = brBps;
    entry.level = QString::fromStdString(level);
    entry.ext = normalizeExt(ext);
    entry.isTrial = isTrial;
    entry.trialStartMs = trialStartMs;
    entry.trialEndMs = trialEndMs;
    entry.song = song;
    entries_.push_back(std::move(entry));

    evictIfNeeded(cacheKey);
    saveIndex();
    emit cacheChanged();
    return true;
}

int OfflineAudioCache::removeSong(const TrackKey& trackKey) {
    std::vector<DoneCallback> cancelledCallbacks;

    // Cancel any matching queued downloads.
    auto qIt = queue_.begin();
    while (qIt != queue_.end()) {
        if (qIt->song.trackKey() == trackKey) {
            for (auto& cb : qIt->doneCallbacks) {
                if (cb) cancelledCallbacks.push_back(std::move(cb));
            }
            qIt = queue_.erase(qIt);
        } else {
            ++qIt;
        }
    }

    // Cancel active download if it matches trackKey.
    bool cancelledActive = false;
    if (activeJob_ && activeJob_->song.trackKey() == trackKey) {
        abortActiveDownload(&cancelledCallbacks);
        cancelledActive = true;
    }

    int removed = 0;
    auto it = entries_.begin();
    while (it != entries_.end()) {
        if (it->song.trackKey() == trackKey) {
            removeEntryFile(*it);
            it = entries_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    if (removed > 0) {
        saveIndex();
        emit cacheChanged();
    }

    QPointer<OfflineAudioCache> self(this);
    invokeDoneList(cancelledCallbacks, false, {}, QStringLiteral("已取消"));
    if (cancelledActive && self && !self->destroying_) {
        self->startNextDownload();
    }
    return removed;
}

void OfflineAudioCache::clearAll() {
    // Move queue aside and clear FIRST to avoid re-entrancy when aborting or notifying callbacks.
    std::deque<DownloadJob> queuedJobs = std::move(queue_);
    queue_.clear();

    std::vector<DoneCallback> cancelledCallbacks;
    abortActiveDownload(&cancelledCallbacks);
    for (auto& job : queuedJobs) {
        for (auto& cb : job.doneCallbacks) {
            if (cb) cancelledCallbacks.push_back(std::move(cb));
        }
    }

    entries_.clear();
    saveIndexTimer_.stop();
    indexDirty_ = false;

    QDir dir(cacheDir_);
    if (dir.exists()) {
        QDirIterator it(cacheDir_, QDir::Files | QDir::NoDotAndDotDot);
        while (it.hasNext()) {
            QFile::remove(it.next());
        }
    }
    saveIndex();
    emit cacheChanged();

    invokeDoneList(cancelledCallbacks, false, {}, QStringLiteral("已取消"));
}

int64_t OfflineAudioCache::totalBytes() const {
    int64_t sum = 0;
    for (const auto& e : entries_) {
        sum += std::max<int64_t>(0, e.sizeBytes);
    }
    return sum;
}

std::vector<CachedAudioEntry> OfflineAudioCache::cachedTracks() const {
    return entries_;
}

void OfflineAudioCache::removeEntryFile(const CachedAudioEntry& entry) const {
    const QString fullPath = cacheDir_ + QLatin1Char('/') + entry.fileName;
    QFile::remove(fullPath);
    QFile::remove(fullPath + QStringLiteral(".pending"));
}

void OfflineAudioCache::pruneMissingEntries() {
    const size_t before = entries_.size();
    entries_.erase(
        std::remove_if(entries_.begin(), entries_.end(),
                       [this](const CachedAudioEntry& e) {
                           const QString path = cacheDir_ + QLatin1Char('/') + e.fileName;
                           return !QFileInfo::exists(path);
                       }),
        entries_.end());
    if (entries_.size() != before) {
        saveIndex();
    }
}

int OfflineAudioCache::evictIfNeeded(const QString& protectedKey) {
    int evicted = 0;
    auto needsEvict = [&]() {
        return static_cast<int>(entries_.size()) > kMaxIndexEntries ||
               (limitBytes_ >= 0 && totalBytes() > limitBytes_ && !entries_.empty());
    };
    while (needsEvict()) {
        auto victim = entries_.end();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (!protectedKey.isEmpty() && it->cacheKey == protectedKey) continue;
            if (victim == entries_.end() || it->lastAccessMs < victim->lastAccessMs) {
                victim = it;
            }
        }
        if (victim == entries_.end()) break;
        removeEntryFile(*victim);
        entries_.erase(victim);
        ++evicted;
    }
    return evicted;
}

bool OfflineAudioCache::loadIndex() {
    entries_.clear();
    QFile f(indexPath());
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return false;

    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;

    const auto arr = doc.object().value(QStringLiteral("entries")).toArray();
    entries_.reserve(static_cast<size_t>(std::min<qsizetype>(arr.size(), kMaxIndexEntries)));
    for (const auto& v : arr) {
        if (static_cast<int>(entries_.size()) >= kMaxIndexEntries) break;
        if (!v.isObject()) continue;
        const auto obj = v.toObject();
        CachedAudioEntry e;
        e.cacheKey = obj.value(QStringLiteral("cacheKey")).toString();
        e.fileName = obj.value(QStringLiteral("fileName")).toString();
        if (e.cacheKey.isEmpty() || e.fileName.isEmpty()) continue;
        e.sizeBytes = obj.value(QStringLiteral("sizeBytes")).toInteger(0);
        e.lastAccessMs = obj.value(QStringLiteral("lastAccessMs")).toInteger(0);
        e.brBps = obj.value(QStringLiteral("brBps")).toInteger(0);
        e.level = obj.value(QStringLiteral("level")).toString();
        e.ext = obj.value(QStringLiteral("ext")).toString();
        e.isTrial = obj.value(QStringLiteral("isTrial")).toBool(false);
        e.trialStartMs = obj.value(QStringLiteral("trialStartMs")).toInteger(0);
        e.trialEndMs = obj.value(QStringLiteral("trialEndMs")).toInteger(0);
        e.song = SongItem::fromJson(obj.value(QStringLiteral("song")).toObject());
        entries_.push_back(std::move(e));
    }
    return true;
}

bool OfflineAudioCache::saveIndex() const {
    indexDirty_ = false;
    QDir().mkpath(cacheDir_);
    QJsonArray arr;
    for (const auto& e : entries_) {
        QJsonObject obj;
        obj[QStringLiteral("cacheKey")] = e.cacheKey;
        obj[QStringLiteral("fileName")] = e.fileName;
        obj[QStringLiteral("sizeBytes")] = static_cast<qint64>(e.sizeBytes);
        obj[QStringLiteral("lastAccessMs")] = static_cast<qint64>(e.lastAccessMs);
        obj[QStringLiteral("brBps")] = static_cast<qint64>(e.brBps);
        obj[QStringLiteral("level")] = e.level;
        obj[QStringLiteral("ext")] = e.ext;
        obj[QStringLiteral("isTrial")] = e.isTrial;
        obj[QStringLiteral("trialStartMs")] = static_cast<qint64>(e.trialStartMs);
        obj[QStringLiteral("trialEndMs")] = static_cast<qint64>(e.trialEndMs);
        obj[QStringLiteral("song")] = e.song.toJson();
        arr.push_back(obj);
    }
    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("entries")] = arr;

    QSaveFile file(indexPath());
    if (!file.open(QIODevice::WriteOnly)) return false;
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (file.write(payload) != payload.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

} // namespace arris
