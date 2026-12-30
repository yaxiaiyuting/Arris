#include "StatsTracker.hpp"
#include "SettingsStore.hpp"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTime>

#include <algorithm>

namespace arris {

namespace {

int64_t effectiveNow(int64_t nowMs) {
    return nowMs > 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
}

QString formatDateKey(const QDate& date) {
    return QStringLiteral("%1-%2-%3")
        .arg(date.year(), 4, 10, QLatin1Char('0'))
        .arg(date.month(), 2, 10, QLatin1Char('0'))
        .arg(date.day(), 2, 10, QLatin1Char('0'));
}

} // namespace

// ===========================================================================
// StatsMath
// ===========================================================================
namespace StatsMath {

int64_t wallDeltaOf(int64_t prevNowMs, int64_t nowMs) noexcept {
    return nowMs > prevNowMs ? (nowMs - prevNowMs) : 0;
}

int64_t listenDelta(bool playing,
                    int64_t prevPosMs,
                    int64_t posMs,
                    int64_t prevNowMs,
                    int64_t nowMs,
                    int64_t toleranceMs,
                    int64_t maxCountableMs) noexcept {
    if (!playing) return 0;
    const int64_t delta = posMs - prevPosMs;
    if (delta <= 0) return 0;
    if (delta > maxCountableMs) return 0;
    const int64_t wallDelta = wallDeltaOf(prevNowMs, nowMs);
    if (delta > wallDelta + toleranceMs) return 0;
    return delta;
}

bool countsAsPlay(int64_t listenedMs,
                  int64_t durationMs,
                  int64_t minPlayMs) noexcept {
    if (listenedMs <= 0) return false;
    if (listenedMs >= minPlayMs) return true;
    if (durationMs <= 0) return false;
    return listenedMs * kPlayRatioDen >= durationMs * kPlayRatioNum;
}

bool isLoopRestart(int64_t prevPosMs, int64_t posMs, int64_t durationMs) noexcept {
    if (durationMs <= 0) return false;
    if (posMs < 0 || posMs >= prevPosMs - kRestartBackMs) return false;
    if (posMs * 100 >= durationMs * 15) return false;
    return prevPosMs * 10 >= durationMs * 9;
}

QString dayKey(int64_t epochMs, const QTimeZone& timeZone) {
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(epochMs, timeZone);
    return formatDateKey(dt.date());
}

std::vector<DaySlice> splitAcrossDays(int64_t startMs,
                                      int64_t endMs,
                                      const QTimeZone& timeZone) {
    if (endMs <= startMs) {
        return {DaySlice{dayKey(startMs, timeZone), 0}};
    }

    std::vector<DaySlice> out;
    out.reserve(2);

    int64_t cursor = startMs;
    while (cursor < endMs) {
        const QDateTime curDt = QDateTime::fromMSecsSinceEpoch(cursor, timeZone);
        const QString key = formatDateKey(curDt.date());
        const QDate nextDate = curDt.date().addDays(1);
        const QDateTime nextStartDt = nextDate.startOfDay(timeZone);
        const int64_t nextDayStart = nextStartDt.toMSecsSinceEpoch();

        const bool atLimit = static_cast<int>(out.size()) >= kMaxDaySlices - 1;
        int64_t sliceEnd = endMs;
        if (!atLimit && nextDayStart > cursor && nextDayStart < endMs) {
            sliceEnd = nextDayStart;
        }
        const int64_t ms = sliceEnd - cursor;
        if (ms > 0) {
            out.push_back(DaySlice{key, ms});
        }
        if (sliceEnd <= cursor) break;
        cursor = sliceEnd;
    }

    return out;
}

QString dayAxisLabel(const QString& dayKey) {
    const qsizetype dash = dayKey.lastIndexOf(QLatin1Char('-'));
    QString day = (dash >= 0) ? dayKey.mid(dash + 1) : dayKey;
    while (day.startsWith(QLatin1Char('0')) && day.size() > 1) {
        day.remove(0, 1);
    }
    return day.isEmpty() ? QStringLiteral("0") : day;
}

int sharePercent(int64_t value, int64_t total) noexcept {
    if (total <= 0 || value <= 0) return 0;
    const int pct = static_cast<int>(static_cast<double>(value) * 100.0 / static_cast<double>(total));
    return std::clamp(pct, 0, 100);
}

int64_t averagePerActiveDay(int64_t totalMs, int activeDays) noexcept {
    if (activeDays <= 0 || totalMs <= 0) return 0;
    return totalMs / activeDays;
}

} // namespace StatsMath

// ===========================================================================
// StatsTracker
// ===========================================================================
StatsTracker::StatsTracker(QString filePath, QTimeZone timeZone)
    : m_filePath(filePath.isEmpty()
                     ? SettingsStore::dataDir() + QStringLiteral("/stats.json")
                     : std::move(filePath))
    , m_timeZone(timeZone.isValid() ? std::move(timeZone) : QTimeZone::systemTimeZone()) {}

void StatsTracker::addListen(const std::vector<DaySlice>& slices,
                             const QString& songKey,
                             const QString& srcKey,
                             const QString& name,
                             const QString& artist,
                             int64_t durationMs,
                             int64_t nowMs) {
    int64_t added = 0;
    for (const auto& slice : slices) {
        if (slice.ms <= 0) continue;
        m_snapshot.byDay[slice.dayKey] += slice.ms;
        added += slice.ms;
        if (m_snapshot.firstDayKey.isEmpty() || slice.dayKey < m_snapshot.firstDayKey) {
            m_snapshot.firstDayKey = slice.dayKey;
        }
    }
    if (added <= 0) return;

    m_snapshot.totalMs += added;
    m_snapshot.bySource[srcKey] += added;

    auto it = m_snapshot.songs.find(songKey);
    if (it == m_snapshot.songs.end()) {
        SongStat st;
        st.key = songKey;
        st.name = name;
        st.artist = artist;
        st.ms = added;
        st.plays = 0;
        st.lastAtMs = nowMs;
        st.durationMs = durationMs > 0 ? durationMs : 0;
        m_snapshot.songs.insert(songKey, std::move(st));
    } else {
        auto& st = it.value();
        if (!name.isEmpty()) st.name = name;
        if (!artist.isEmpty()) st.artist = artist;
        st.ms += added;
        st.lastAtMs = nowMs;
        if (durationMs > 0) st.durationMs = durationMs;
    }
}

void StatsTracker::addPlay(const QString& songKey, const QString& srcKey) {
    m_snapshot.totalPlays += 1;
    m_snapshot.playsBySource[srcKey] += 1;
    auto it = m_snapshot.songs.find(songKey);
    if (it != m_snapshot.songs.end()) {
        it.value().plays += 1;
    }
}

void StatsTracker::finalizeSessionPlay() {
    if (m_session.key.isEmpty() || m_session.playCounted) return;
    if (StatsMath::countsAsPlay(m_session.listenedMs, m_session.durationMs)) {
        addPlay(m_session.key, m_session.sourceKey);
        m_session.playCounted = true;
    }
}

void StatsTracker::recordSample(const SongItem& song,
                                bool playing,
                                int64_t posMs,
                                int64_t durationMs,
                                int64_t nowMs) {
    if (song.id <= 0) return;
    const int64_t now = effectiveNow(nowMs);
    const QString songKey = song.trackKey().tagQ();
    const QString srcKey = sourceKeyQ(song.resolvedSource());
    const QString name = song.nameQ();
    const QString artist = song.artistDisplay();
    const int64_t effDur = durationMs > 0 ? durationMs : (song.durationMs ? *song.durationMs : 0);

    if (m_session.key != songKey) {
        finalizeSessionPlay();
        m_session = Session{};
        m_session.key = songKey;
        m_session.sourceKey = srcKey;
        m_session.name = name;
        m_session.artist = artist;
        m_session.durationMs = effDur;
        m_session.lastPosMs = posMs;
        m_session.lastNowMs = now;
        m_session.hasSample = playing;
        return;
    }

    if (!name.isEmpty()) m_session.name = name;
    if (!artist.isEmpty()) m_session.artist = artist;
    if (effDur > 0) m_session.durationMs = effDur;

    if (!playing) {
        // Flush the final playing tick on pause/stop so short tracks are not under-counted.
        if (m_session.hasSample) {
            const int64_t delta = StatsMath::listenDelta(true, m_session.lastPosMs, posMs, m_session.lastNowMs, now);
            if (delta > 0) {
                const auto slices = StatsMath::splitAcrossDays(now - delta, now, m_timeZone);
                addListen(slices, songKey, srcKey, m_session.name, m_session.artist, m_session.durationMs, now);
                m_session.listenedMs += delta;
                if (!m_session.playCounted && StatsMath::countsAsPlay(m_session.listenedMs, m_session.durationMs)) {
                    addPlay(songKey, srcKey);
                    m_session.playCounted = true;
                }
            }
        }
        m_session.hasSample = false;
        m_session.lastPosMs = posMs;
        m_session.lastNowMs = now;
        return;
    }

    if (!m_session.hasSample) {
        m_session.hasSample = true;
        m_session.lastPosMs = posMs;
        m_session.lastNowMs = now;
        return;
    }

    // Single-track loop restart detection
    if (StatsMath::isLoopRestart(m_session.lastPosMs, posMs, m_session.durationMs)) {
        finalizeSessionPlay();
        m_session.listenedMs = 0;
        m_session.playCounted = false;
        m_session.lastPosMs = posMs;
        m_session.lastNowMs = now;
        return;
    }

    const int64_t delta = StatsMath::listenDelta(true, m_session.lastPosMs, posMs, m_session.lastNowMs, now);
    if (delta > 0) {
        const auto slices = StatsMath::splitAcrossDays(now - delta, now, m_timeZone);
        addListen(slices, songKey, srcKey, m_session.name, m_session.artist, m_session.durationMs, now);
        m_session.listenedMs += delta;
        if (!m_session.playCounted && StatsMath::countsAsPlay(m_session.listenedMs, m_session.durationMs)) {
            addPlay(songKey, srcKey);
            m_session.playCounted = true;
        }
    }

    m_session.lastPosMs = posMs;
    m_session.lastNowMs = now;
}

void StatsTracker::closeCurrentSession(int64_t /*nowMs*/) {
    finalizeSessionPlay();
    m_session = Session{};
}

void StatsTracker::clear() {
    m_snapshot = StatsSnapshot{};
    m_session = Session{};
}

void StatsTracker::prune(int maxSongs, int maxDayBuckets) {
    if (maxSongs >= 0 && m_snapshot.songs.size() > maxSongs) {
        std::vector<SongStat> list;
        list.reserve(static_cast<size_t>(m_snapshot.songs.size()));
        for (const auto& st : m_snapshot.songs) {
            list.push_back(st);
        }
        std::stable_sort(list.begin(), list.end(),
                         [](const SongStat& a, const SongStat& b) {
                             return a.lastAtMs > b.lastAtMs;
                         });
        m_snapshot.songs.clear();
        const size_t keep = static_cast<size_t>(maxSongs);
        for (size_t i = 0; i < keep && i < list.size(); ++i) {
            m_snapshot.songs.insert(list[i].key, std::move(list[i]));
        }
    }

    if (maxDayBuckets >= 0 && m_snapshot.byDay.size() > maxDayBuckets) {
        // QMap keeps keys sorted ascending (ISO YYYY-MM-DD lexicographical == chronological)
        while (m_snapshot.byDay.size() > maxDayBuckets) {
            m_snapshot.byDay.erase(m_snapshot.byDay.begin());
        }
    }
}

bool StatsTracker::save() {
    prune();

    QJsonObject root;
    root[QStringLiteral("totalMs")] = static_cast<qint64>(m_snapshot.totalMs);
    root[QStringLiteral("totalPlays")] = static_cast<qint64>(m_snapshot.totalPlays);
    if (!m_snapshot.firstDayKey.isEmpty()) {
        root[QStringLiteral("firstDayKey")] = m_snapshot.firstDayKey;
    }

    QJsonObject byDayObj;
    for (auto it = m_snapshot.byDay.constBegin(); it != m_snapshot.byDay.constEnd(); ++it) {
        byDayObj[it.key()] = static_cast<qint64>(it.value());
    }
    root[QStringLiteral("byDay")] = byDayObj;

    QJsonObject bySrcObj;
    for (auto it = m_snapshot.bySource.constBegin(); it != m_snapshot.bySource.constEnd(); ++it) {
        bySrcObj[it.key()] = static_cast<qint64>(it.value());
    }
    root[QStringLiteral("bySource")] = bySrcObj;

    QJsonObject playsBySrcObj;
    for (auto it = m_snapshot.playsBySource.constBegin();
         it != m_snapshot.playsBySource.constEnd(); ++it) {
        playsBySrcObj[it.key()] = static_cast<qint64>(it.value());
    }
    root[QStringLiteral("playsBySource")] = playsBySrcObj;

    QJsonArray songsArr;
    for (const auto& st : m_snapshot.songs) {
        QJsonObject so;
        so[QStringLiteral("key")] = st.key;
        so[QStringLiteral("name")] = st.name;
        so[QStringLiteral("artist")] = st.artist;
        so[QStringLiteral("ms")] = static_cast<qint64>(st.ms);
        so[QStringLiteral("plays")] = static_cast<qint64>(st.plays);
        so[QStringLiteral("lastAtMs")] = static_cast<qint64>(st.lastAtMs);
        so[QStringLiteral("durationMs")] = static_cast<qint64>(st.durationMs);
        songsArr.push_back(so);
    }
    root[QStringLiteral("songs")] = songsArr;

    const QFileInfo fi(m_filePath);
    if (!QDir().mkpath(fi.absolutePath())) {
        return false;
    }
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

bool StatsTracker::load() {
    QFile file(m_filePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return false;
    }

    const QJsonObject root = doc.object();
    StatsSnapshot snap;
    snap.totalMs = std::max<int64_t>(0, root.value(QStringLiteral("totalMs")).toInteger(0));
    snap.totalPlays = std::max<int64_t>(0, root.value(QStringLiteral("totalPlays")).toInteger(0));
    snap.firstDayKey = root.value(QStringLiteral("firstDayKey")).toString();

    const QJsonObject byDayObj = root.value(QStringLiteral("byDay")).toObject();
    for (auto it = byDayObj.constBegin(); it != byDayObj.constEnd(); ++it) {
        const int64_t v = it.value().toInteger(0);
        if (v > 0) snap.byDay[it.key()] = v;
    }

    const QJsonObject bySrcObj = root.value(QStringLiteral("bySource")).toObject();
    for (auto it = bySrcObj.constBegin(); it != bySrcObj.constEnd(); ++it) {
        const int64_t v = it.value().toInteger(0);
        if (v > 0) snap.bySource[it.key()] = v;
    }

    const QJsonObject playsBySrcObj = root.value(QStringLiteral("playsBySource")).toObject();
    for (auto it = playsBySrcObj.constBegin(); it != playsBySrcObj.constEnd(); ++it) {
        const int64_t v = it.value().toInteger(0);
        if (v > 0) snap.playsBySource[it.key()] = v;
    }

    const QJsonArray songsArr = root.value(QStringLiteral("songs")).toArray();
    for (const auto& v : songsArr) {
        if (!v.isObject()) continue;
        const QJsonObject so = v.toObject();
        SongStat st;
        st.key = so.value(QStringLiteral("key")).toString();
        if (st.key.isEmpty()) continue;
        st.name = so.value(QStringLiteral("name")).toString();
        st.artist = so.value(QStringLiteral("artist")).toString();
        st.ms = std::max<int64_t>(0, so.value(QStringLiteral("ms")).toInteger(0));
        st.plays = std::max<int64_t>(0, so.value(QStringLiteral("plays")).toInteger(0));
        st.lastAtMs = std::max<int64_t>(0, so.value(QStringLiteral("lastAtMs")).toInteger(0));
        st.durationMs = std::max<int64_t>(0, so.value(QStringLiteral("durationMs")).toInteger(0));
        if (st.ms > 0 || st.plays > 0) {
            snap.songs.insert(st.key, std::move(st));
        }
    }

    m_snapshot = std::move(snap);
    prune();
    return true;
}

std::vector<SongStat> StatsTracker::topSongs(int n) const {
    if (n <= 0) return {};
    std::vector<SongStat> out;
    out.reserve(static_cast<size_t>(m_snapshot.songs.size()));
    for (const auto& st : m_snapshot.songs) {
        out.push_back(st);
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const SongStat& a, const SongStat& b) { return a.ms > b.ms; });
    if (static_cast<int>(out.size()) > n) {
        out.resize(static_cast<size_t>(n));
    }
    return out;
}

std::vector<SourceShare> StatsTracker::sourceShares() const {
    std::vector<SourceShare> out;
    for (auto it = m_snapshot.bySource.constBegin(); it != m_snapshot.bySource.constEnd(); ++it) {
        SourceShare share;
        share.sourceKey = it.key();
        share.ms = it.value();
        share.plays = m_snapshot.playsBySource.value(it.key(), 0);
        share.percent = StatsMath::sharePercent(share.ms, m_snapshot.totalMs);
        out.push_back(std::move(share));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const SourceShare& a, const SourceShare& b) { return a.ms > b.ms; });
    return out;
}

int64_t StatsTracker::dailyAverageMs() const noexcept {
    const int days = m_snapshot.activeDays();
    if (days <= 0) return 0;
    int64_t windowTotalMs = 0;
    for (auto it = m_snapshot.byDay.constBegin(); it != m_snapshot.byDay.constEnd(); ++it) {
        windowTotalMs += it.value();
    }
    return StatsMath::averagePerActiveDay(windowTotalMs, days);
}

std::vector<DayPoint> StatsTracker::recentDaySeries(int days, int64_t todayEpochMs) const {
    if (days <= 0) return {};
    const int64_t now = effectiveNow(todayEpochMs);
    const QDate today = QDateTime::fromMSecsSinceEpoch(now, m_timeZone).date();

    std::vector<DayPoint> out;
    out.reserve(static_cast<size_t>(days));
    for (int i = days - 1; i >= 0; --i) {
        const QDate d = today.addDays(-i);
        const QString key = formatDateKey(d);
        DayPoint pt;
        pt.dayKey = key;
        pt.label = StatsMath::dayAxisLabel(key);
        pt.ms = m_snapshot.byDay.value(key, 0);
        out.push_back(std::move(pt));
    }
    return out;
}

} // namespace arris
