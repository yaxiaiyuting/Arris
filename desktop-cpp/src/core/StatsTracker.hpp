#pragma once

#include "Models.hpp"

#include <QHash>
#include <QMap>
#include <QString>
#include <QTimeZone>

#include <cstdint>
#include <vector>

namespace arris {

namespace StatsLimits {

inline constexpr int kMaxSongs = 500;
inline constexpr int kMaxDayBuckets = 400;
inline constexpr int kTopSongs = 20;

} // namespace StatsLimits

struct DaySlice {
    QString dayKey;
    int64_t ms = 0;
};

struct DayPoint {
    QString dayKey;
    QString label;
    int64_t ms = 0;
};

struct SourceShare {
    QString sourceKey;
    int64_t ms = 0;
    int64_t plays = 0;
    int percent = 0;
};

struct SongStat {
    QString key;
    QString name;
    QString artist;
    int64_t ms = 0;
    int64_t plays = 0;
    int64_t lastAtMs = 0;
    int64_t durationMs = 0;
};

struct StatsSnapshot {
    int64_t totalMs = 0;
    int64_t totalPlays = 0;
    QString firstDayKey;
    QMap<QString, int64_t> byDay;
    QMap<QString, int64_t> bySource;
    QMap<QString, int64_t> playsBySource;
    QHash<QString, SongStat> songs;

    int activeDays() const noexcept { return static_cast<int>(byDay.size()); }
    bool isEmpty() const noexcept { return totalMs <= 0 && songs.isEmpty(); }
};

namespace StatsMath {

inline constexpr int64_t kWallToleranceMs = 1000;
inline constexpr int64_t kMaxCountableDeltaMs = 10000;
inline constexpr int64_t kMinPlayMs = 30000;
inline constexpr int64_t kPlayRatioNum = 8;
inline constexpr int64_t kPlayRatioDen = 10;
inline constexpr int64_t kRestartBackMs = 3000;
inline constexpr int kMaxDaySlices = 400;

int64_t wallDeltaOf(int64_t prevNowMs, int64_t nowMs) noexcept;

int64_t listenDelta(bool playing,
                    int64_t prevPosMs,
                    int64_t posMs,
                    int64_t prevNowMs,
                    int64_t nowMs,
                    int64_t toleranceMs = kWallToleranceMs,
                    int64_t maxCountableMs = kMaxCountableDeltaMs) noexcept;

bool countsAsPlay(int64_t listenedMs,
                  int64_t durationMs,
                  int64_t minPlayMs = kMinPlayMs) noexcept;

bool isLoopRestart(int64_t prevPosMs, int64_t posMs, int64_t durationMs) noexcept;

QString dayKey(int64_t epochMs, const QTimeZone& timeZone = QTimeZone::systemTimeZone());

std::vector<DaySlice> splitAcrossDays(int64_t startMs,
                                      int64_t endMs,
                                      const QTimeZone& timeZone = QTimeZone::systemTimeZone());

QString dayAxisLabel(const QString& dayKey);

int sharePercent(int64_t value, int64_t total) noexcept;

int64_t averagePerActiveDay(int64_t totalMs, int activeDays) noexcept;

} // namespace StatsMath

class StatsTracker {
public:
    explicit StatsTracker(QString filePath = {},
                          QTimeZone timeZone = QTimeZone::systemTimeZone());

    const QString& filePath() const noexcept { return m_filePath; }

    void recordSample(const SongItem& song,
                      bool playing,
                      int64_t posMs,
                      int64_t durationMs,
                      int64_t nowMs = 0);

    void closeCurrentSession(int64_t nowMs = 0);
    void clear();

    void prune(int maxSongs = StatsLimits::kMaxSongs,
               int maxDayBuckets = StatsLimits::kMaxDayBuckets);

    bool save();
    bool load();

    StatsSnapshot snapshot() const { return m_snapshot; }
    int64_t totalMs() const noexcept { return m_snapshot.totalMs; }
    int64_t totalPlays() const noexcept { return m_snapshot.totalPlays; }
    int activeDays() const noexcept { return m_snapshot.activeDays(); }
    QString firstDayKey() const { return m_snapshot.firstDayKey; }

    std::vector<SongStat> topSongs(int n = StatsLimits::kTopSongs) const;
    std::vector<SourceShare> sourceShares() const;
    int64_t dailyAverageMs() const noexcept;
    std::vector<DayPoint> recentDaySeries(int days = 14, int64_t todayEpochMs = 0) const;

private:
    struct Session {
        QString key;
        QString sourceKey;
        QString name;
        QString artist;
        int64_t durationMs = 0;
        int64_t lastPosMs = 0;
        int64_t lastNowMs = 0;
        int64_t listenedMs = 0;
        bool hasSample = false;
        bool playCounted = false;
    };

    void addListen(const std::vector<DaySlice>& slices,
                   const QString& songKey,
                   const QString& srcKey,
                   const QString& name,
                   const QString& artist,
                   int64_t durationMs,
                   int64_t nowMs);
    void addPlay(const QString& songKey, const QString& srcKey);
    void finalizeSessionPlay();

    QString m_filePath;
    QTimeZone m_timeZone;
    StatsSnapshot m_snapshot;
    Session m_session;
};

} // namespace arris
