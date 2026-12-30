#pragma once

#include "core/Models.hpp"

#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QTimer>

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace arris {

struct CachedAudioEntry {
    QString cacheKey;
    QString fileName;
    int64_t sizeBytes = 0;
    int64_t lastAccessMs = 0;
    int64_t brBps = 0;
    QString level;
    QString ext;
    bool isTrial = false;
    int64_t trialStartMs = 0;
    int64_t trialEndMs = 0;
    SongItem song;
};

struct CachedAudioHit {
    QString localPath;
    CachedAudioEntry metadata;
};

class OfflineAudioCache : public QObject {
    Q_OBJECT
public:
    static constexpr int kMinLimitMb = 64;
    static constexpr int kMaxLimitMb = 16384;
    static constexpr int kDefaultLimitMb = 1024;
    static constexpr int kMaxIndexEntries = 300;
    static constexpr int kSaveIndexDebounceMs = 2000;
    static constexpr const char* kDefaultUserAgent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";

    using ProgressCallback = std::function<void(int64_t received, int64_t total)>;
    using DoneCallback = std::function<void(bool ok, const QString& localPath, const QString& error)>;

    /// Stores files under `cacheDir` (default `<AppDataLocation>/offline/audio`).
    explicit OfflineAudioCache(QString cacheDir = {},
                               int limitMb = kDefaultLimitMb,
                               QObject* parent = nullptr);
    ~OfflineAudioCache() override;

    static QString defaultCacheDir();
    static int clampLimitMb(int limitMb) noexcept;

    // Key builders matching Arris conventions
    static QString songKey(int64_t songId, const std::string& level);
    static QString trialSuffix(int64_t startMs, int64_t endMs);
    static QString trialSongKey(int64_t songId,
                                const std::string& level,
                                int64_t startMs,
                                int64_t endMs);
    static QString biliKeyFromUrl(const QString& url);
    static QString cacheKeyFor(const SongItem& song, const SongUrlResult& urlResult);
    static QString safeFileNameForKey(const QString& cacheKey, const QString& ext);

    QString cacheDir() const { return cacheDir_; }
    QString indexPath() const;
    int limitMb() const noexcept { return limitMb_; }
    void setLimitMb(int limitMb);
    /// Sets exact byte limit (intended for unit testing LRU eviction without multi-GB files).
    void setLimitBytes(int64_t bytes);
    int64_t limitBytes() const noexcept { return limitBytes_; }

    /// Looks up a cached audio file for `song` (prefers exact `preferredLevel`, falls back to
    /// highest cached quality for the same track; skips trial entries unless `allowTrial` is true).
    std::optional<CachedAudioHit> findCachedPath(const SongItem& song,
                                                 const std::string& preferredLevel = {},
                                                 bool allowTrial = false);

    /// Downloads a resolved track to a `.pending` staging file and atomically renames on commit.
    void downloadTrack(const SongItem& song,
                       const SongUrlResult& urlResult,
                       ProgressCallback onProgress,
                       DoneCallback onDone);

    /// Commits a caller-staged `.pending` file atomically into the cache and enforces LRU limit.
    bool commitPendingFile(const QString& cacheKey,
                           const SongItem& song,
                           const std::string& level,
                           bool isTrial,
                           int64_t trialStartMs,
                           int64_t trialEndMs,
                           const QString& ext,
                           const QString& pendingFilePath,
                           int64_t brBps = 0,
                           int64_t nowMs = -1);

    /// Removes all cached files & index entries matching `trackKey`.
    int removeSong(const TrackKey& trackKey);

    /// Deletes all cached audio files, pending files, and persisted index entries.
    void clearAll();

    int64_t totalBytes() const;
    std::vector<CachedAudioEntry> cachedTracks() const;

    bool loadIndex();
    bool saveIndex() const;

signals:
    void cacheChanged();

private:
    struct DownloadJob {
        SongItem song;
        SongUrlResult urlResult;
        QString cacheKey;
        QString ext;
        std::vector<ProgressCallback> progressCallbacks;
        std::vector<DoneCallback> doneCallbacks;
    };

    static QString defaultRefererFor(const SongItem& song, const QUrl& url);
    static bool isRejectedContentType(const QString& contentType);

    void scheduleSaveIndex();
    void flushPendingIndexSave();
    void startNextDownload();
    int evictIfNeeded(const QString& protectedKey = {});
    void removeEntryFile(const CachedAudioEntry& entry) const;
    void pruneMissingEntries();
    void abortActiveDownload(std::vector<DoneCallback>* outCallbacks = nullptr);

    QString cacheDir_;
    int limitMb_ = kDefaultLimitMb;
    int64_t limitBytes_ = int64_t{kDefaultLimitMb} * 1024 * 1024;
    std::vector<CachedAudioEntry> entries_;

    QNetworkAccessManager nam_;
    std::deque<DownloadJob> queue_;
    QNetworkReply* activeReply_ = nullptr;
    std::shared_ptr<QFile> activeFile_;
    QString activePendingPath_;
    std::optional<DownloadJob> activeJob_;

    QTimer saveIndexTimer_;
    mutable bool indexDirty_ = false;
    bool destroying_ = false;
};

} // namespace arris
