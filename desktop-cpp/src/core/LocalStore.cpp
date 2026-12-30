#include "LocalStore.hpp"
#include "SettingsStore.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

namespace arris {

namespace {

int64_t effectiveNow(int64_t nowMs) {
    return nowMs > 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
}

int64_t tombstoneOrderTimestamp(const LocalPlaylistTrack& t) noexcept {
    return t.tombstonedAt > 0 ? t.tombstonedAt : t.addedAt;
}

bool writeJsonAtomic(const QString& filePath, const QJsonDocument& doc) {
    const QFileInfo fi(filePath);
    if (!QDir().mkpath(fi.absolutePath())) {
        return false;
    }
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray bytes = doc.toJson(QJsonDocument::Compact);
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

std::optional<QJsonDocument> readJsonDoc(const QString& filePath) {
    QFile file(filePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError) {
        return std::nullopt;
    }
    return doc;
}

QJsonObject playlistKeyToJson(const PlaylistKey& key) {
    QJsonObject obj;
    obj[QStringLiteral("source")] = sourceKeyQ(key.source);
    obj[QStringLiteral("id")] = QString::fromStdString(key.id);
    obj[QStringLiteral("ownerId")] = QString::fromStdString(key.ownerId);
    return obj;
}

PlaylistKey playlistKeyFromJson(const QJsonObject& obj) {
    PlaylistKey key;
    key.source = parseSourceKeyQ(obj.value(QStringLiteral("source")).toString());
    key.id = obj.value(QStringLiteral("id")).toString().toStdString();
    key.ownerId = obj.value(QStringLiteral("ownerId")).toString(QStringLiteral("anonymous")).toStdString();
    return key;
}

QJsonObject trackKeyToJson(const TrackKey& key) {
    QJsonObject obj;
    obj[QStringLiteral("source")] = sourceKeyQ(key.source);
    obj[QStringLiteral("id")] = static_cast<qint64>(key.id);
    if (key.sourceId) obj[QStringLiteral("sourceId")] = QString::fromStdString(*key.sourceId);
    if (key.mediaId) obj[QStringLiteral("mediaId")] = QString::fromStdString(*key.mediaId);
    return obj;
}

TrackKey trackKeyFromJson(const QJsonObject& obj) {
    TrackKey key;
    const int64_t id = obj.value(QStringLiteral("id")).toInteger(-1);
    const QString srcStr = obj.value(QStringLiteral("source")).toString();
    key.id = id;
    key.source = srcStr.isEmpty() ? sourceOfId(id) : parseSourceKeyQ(srcStr);
    if (obj.contains(QStringLiteral("sourceId")) && !obj.value(QStringLiteral("sourceId")).isNull()) {
        key.sourceId = obj.value(QStringLiteral("sourceId")).toString().toStdString();
    }
    if (obj.contains(QStringLiteral("mediaId")) && !obj.value(QStringLiteral("mediaId")).isNull()) {
        key.mediaId = obj.value(QStringLiteral("mediaId")).toString().toStdString();
    }
    return key;
}

QJsonObject localPlaylistToJson(const LocalPlaylist& p) {
    QJsonObject obj;
    obj[QStringLiteral("key")] = playlistKeyToJson(p.key);
    obj[QStringLiteral("name")] = QString::fromStdString(p.name);
    obj[QStringLiteral("createdAt")] = static_cast<qint64>(p.createdAt);
    obj[QStringLiteral("updatedAt")] = static_cast<qint64>(p.updatedAt);
    obj[QStringLiteral("lastSyncedAt")] = static_cast<qint64>(p.lastSyncedAt);
    obj[QStringLiteral("dirId")] = static_cast<qint64>(p.dirId);
    return obj;
}

LocalPlaylist localPlaylistFromJson(const QJsonObject& obj) {
    LocalPlaylist p;
    p.key = playlistKeyFromJson(obj.value(QStringLiteral("key")).toObject());
    p.name = obj.value(QStringLiteral("name")).toString().toStdString();
    p.createdAt = obj.value(QStringLiteral("createdAt")).toInteger(0);
    p.updatedAt = obj.value(QStringLiteral("updatedAt")).toInteger(0);
    p.lastSyncedAt = obj.value(QStringLiteral("lastSyncedAt")).toInteger(0);
    p.dirId = obj.value(QStringLiteral("dirId")).toInteger(0);
    return p;
}

QJsonObject localTrackToJson(const LocalPlaylistTrack& t) {
    QJsonObject obj;
    obj[QStringLiteral("trackKey")] = trackKeyToJson(t.trackKey);
    obj[QStringLiteral("origin")] = (t.origin == LocalTrackOrigin::Remote)
                                        ? QStringLiteral("remote")
                                        : QStringLiteral("local");
    obj[QStringLiteral("addedAt")] = static_cast<qint64>(t.addedAt);
    obj[QStringLiteral("tombstoned")] = t.tombstoned;
    if (t.tombstonedAt > 0) {
        obj[QStringLiteral("tombstonedAt")] = static_cast<qint64>(t.tombstonedAt);
    }
    if (t.song) obj[QStringLiteral("song")] = t.song->toJson();
    return obj;
}

LocalPlaylistTrack localTrackFromJson(const QJsonObject& obj) {
    LocalPlaylistTrack t;
    t.trackKey = trackKeyFromJson(obj.value(QStringLiteral("trackKey")).toObject());
    const QString originStr = obj.value(QStringLiteral("origin")).toString(QStringLiteral("local"));
    t.origin = (originStr == QStringLiteral("remote")) ? LocalTrackOrigin::Remote : LocalTrackOrigin::Local;
    t.addedAt = obj.value(QStringLiteral("addedAt")).toInteger(0);
    t.tombstoned = obj.value(QStringLiteral("tombstoned")).toBool(false);
    t.tombstonedAt = obj.value(QStringLiteral("tombstonedAt")).toInteger(0);
    if (obj.value(QStringLiteral("song")).isObject()) {
        t.song = SongItem::fromJson(obj.value(QStringLiteral("song")).toObject());
    }
    return t;
}

QJsonObject savedSongToJson(const SavedSongEntry& e) {
    QJsonObject obj;
    obj[QStringLiteral("trackKey")] = trackKeyToJson(e.trackKey);
    obj[QStringLiteral("origin")] = (e.origin == SavedSongOrigin::Remote)
                                        ? QStringLiteral("remote")
                                        : QStringLiteral("local");
    obj[QStringLiteral("addedAt")] = static_cast<qint64>(e.addedAt);
    obj[QStringLiteral("tombstoned")] = e.tombstoned;
    obj[QStringLiteral("song")] = e.song.toJson();
    return obj;
}

SavedSongEntry savedSongFromJson(const QJsonObject& obj) {
    SavedSongEntry e;
    e.trackKey = trackKeyFromJson(obj.value(QStringLiteral("trackKey")).toObject());
    const QString originStr = obj.value(QStringLiteral("origin")).toString(QStringLiteral("local"));
    e.origin = (originStr == QStringLiteral("remote")) ? SavedSongOrigin::Remote : SavedSongOrigin::Local;
    e.addedAt = obj.value(QStringLiteral("addedAt")).toInteger(0);
    e.tombstoned = obj.value(QStringLiteral("tombstoned")).toBool(false);
    if (obj.value(QStringLiteral("song")).isObject()) {
        e.song = SongItem::fromJson(obj.value(QStringLiteral("song")).toObject());
    }
    if (!e.trackKey.isValid() && e.song.id > 0) {
        e.trackKey = e.song.trackKey();
    }
    return e;
}

QJsonObject historyItemToJson(const SearchHistoryItem& item) {
    QJsonObject obj;
    obj[QStringLiteral("id")] = static_cast<qint64>(item.id);
    obj[QStringLiteral("title")] = item.title;
    if (!item.coverUrl.isEmpty()) obj[QStringLiteral("coverUrl")] = item.coverUrl;
    if (!item.subtitle.isEmpty()) obj[QStringLiteral("subtitle")] = item.subtitle;
    obj[QStringLiteral("timestamp")] = static_cast<qint64>(item.timestampMs);
    if (!item.source.isEmpty()) obj[QStringLiteral("source")] = item.source;
    if (!item.sourceId.isEmpty()) obj[QStringLiteral("sourceId")] = item.sourceId;
    if (!item.mediaId.isEmpty()) obj[QStringLiteral("mediaId")] = item.mediaId;
    return obj;
}

SearchHistoryItem historyItemFromJson(const QJsonObject& obj) {
    SearchHistoryItem item;
    item.id = obj.value(QStringLiteral("id")).toInteger(0);
    item.title = obj.value(QStringLiteral("title")).toString();
    item.coverUrl = obj.value(QStringLiteral("coverUrl")).toString();
    item.subtitle = obj.value(QStringLiteral("subtitle")).toString();
    item.timestampMs = obj.value(QStringLiteral("timestamp")).toInteger(0);
    item.source = obj.value(QStringLiteral("source")).toString();
    item.sourceId = obj.value(QStringLiteral("sourceId")).toString();
    item.mediaId = obj.value(QStringLiteral("mediaId")).toString();
    return item;
}

} // namespace

// ===========================================================================
// LocalPlaylistSync
// ===========================================================================
namespace LocalPlaylistSync {

PlaylistSyncResult merge(const std::vector<LocalPlaylistTrack>& existing,
                         const std::vector<SongItem>& remoteSongs,
                         int64_t nowMs) {
    PlaylistSyncResult res;
    res.tracks.reserve(existing.size() + remoteSongs.size());

    std::unordered_map<TrackKey, bool, TrackKeyHash> tombstonedByKey;
    tombstonedByKey.reserve(existing.size() + remoteSongs.size());

    for (const auto& t : existing) {
        tombstonedByKey[t.trackKey] = t.tombstoned;
        res.tracks.push_back(t); // Rules 2, 3, 5: preserve untouched & in order
    }

    for (const auto& song : remoteSongs) {
        if (song.id <= 0) continue;
        const TrackKey key = song.trackKey();
        const auto it = tombstonedByKey.find(key);
        if (it != tombstonedByKey.end()) {
            if (it->second) {
                ++res.skipped; // Rule 4: tombstoned -> skip
            }
            continue; // Rule 2: already present live -> keep untouched
        }
        LocalPlaylistTrack fresh;
        fresh.trackKey = key;
        fresh.origin = LocalTrackOrigin::Remote;
        fresh.addedAt = nowMs;
        fresh.tombstoned = false;
        fresh.tombstonedAt = 0;
        fresh.song = song;
        tombstonedByKey[key] = false;
        res.tracks.push_back(std::move(fresh)); // Rule 1: append to tail
        ++res.added;
    }

    return res;
}

std::vector<LocalPlaylistTrack> remove(const std::vector<LocalPlaylistTrack>& tracks,
                                       const TrackKey& trackKey,
                                       int64_t nowMs) {
    std::vector<LocalPlaylistTrack> out = tracks;
    for (auto& t : out) {
        if (t.trackKey == trackKey && !t.tombstoned) {
            t.tombstoned = true; // Rule 6: tombstone in-place, never physically delete
            t.tombstonedAt = nowMs;
        }
    }
    return out;
}

std::vector<LocalPlaylistTrack> addManual(const std::vector<LocalPlaylistTrack>& tracks,
                                          const SongItem& song,
                                          int64_t nowMs) {
    if (song.id <= 0) return tracks;
    const TrackKey key = song.trackKey();
    std::vector<LocalPlaylistTrack> out = tracks;
    for (auto& t : out) {
        if (t.trackKey == key) {
            // Rule 7: clear tombstone, promote origin to Local, keep index, refresh payload
            t.origin = LocalTrackOrigin::Local;
            t.tombstoned = false;
            t.tombstonedAt = 0;
            t.song = song;
            return out;
        }
    }
    // Rule 5: append to tail with origin Local
    LocalPlaylistTrack fresh;
    fresh.trackKey = key;
    fresh.origin = LocalTrackOrigin::Local;
    fresh.addedAt = nowMs;
    fresh.tombstoned = false;
    fresh.tombstonedAt = 0;
    fresh.song = song;
    out.push_back(std::move(fresh));
    return out;
}

std::vector<LocalPlaylistTrack> clearAll(const std::vector<LocalPlaylistTrack>& tracks,
                                         int64_t nowMs) {
    // Preserve tombstones for remote-backed tracks so cleared remote songs do not resurrect on sync.
    std::vector<LocalPlaylistTrack> out;
    for (auto t : tracks) {
        if (t.origin == LocalTrackOrigin::Remote) {
            if (!t.tombstoned) {
                t.tombstoned = true;
                t.tombstonedAt = nowMs;
            }
            out.push_back(std::move(t));
        }
    }
    return out;
}

std::vector<LocalPlaylistTrack> trimToLimit(const std::vector<LocalPlaylistTrack>& tracks,
                                            int maxTracks) {
    if (maxTracks <= 0 || static_cast<int>(tracks.size()) <= maxTracks) {
        return tracks;
    }
    const size_t overflow = tracks.size() - static_cast<size_t>(maxTracks);

    std::vector<size_t> tombstoneIndices;
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].tombstoned) {
            tombstoneIndices.push_back(i);
        }
    }
    const size_t dropCount = std::min(overflow, tombstoneIndices.size());
    if (dropCount == 0) {
        return tracks; // Never drop live tracks
    }

    std::stable_sort(tombstoneIndices.begin(), tombstoneIndices.end(),
                     [&](size_t a, size_t b) {
                         return tombstoneOrderTimestamp(tracks[a]) <
                                tombstoneOrderTimestamp(tracks[b]);
                     });

    std::vector<bool> drop(tracks.size(), false);
    for (size_t i = 0; i < dropCount; ++i) {
        drop[tombstoneIndices[i]] = true;
    }

    std::vector<LocalPlaylistTrack> out;
    out.reserve(tracks.size() - dropCount);
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (!drop[i]) {
            out.push_back(tracks[i]);
        }
    }
    return out;
}

bool shouldAutoSync(int64_t lastSyncedAt, int64_t nowMs, bool force) noexcept {
    if (force) return true;
    if (lastSyncedAt <= 0) return true;
    const int64_t elapsed = nowMs - lastSyncedAt;
    if (elapsed < 0) return true;
    return elapsed >= kSyncTtlMs;
}

PlaylistKey localOnlyKey(const std::string& id, const std::string& ownerId) {
    return PlaylistKey{MusicSource::Netease, std::string(LocalPlaylist::kLocalOnlyIdPrefix) + id, ownerId};
}

} // namespace LocalPlaylistSync

// ===========================================================================
// LocalPlaylistStore
// ===========================================================================
LocalPlaylistStore::LocalPlaylistStore(QString filePath)
    : m_filePath(filePath.isEmpty()
                     ? SettingsStore::dataDir() + QStringLiteral("/local_playlists.json")
                     : std::move(filePath)) {}

bool LocalPlaylistStore::load() {
    const auto docOpt = readJsonDoc(m_filePath);
    if (!docOpt || !docOpt->isObject()) {
        return false;
    }
    const QJsonObject root = docOpt->object();
    m_playlists.clear();
    m_tracksByTag.clear();

    const QJsonArray plArr = root.value(QStringLiteral("playlists")).toArray();
    for (const auto& v : plArr) {
        if (v.isObject()) {
            m_playlists.push_back(localPlaylistFromJson(v.toObject()));
        }
    }

    const QJsonObject tracksObj = root.value(QStringLiteral("tracks")).toObject();
    for (auto it = tracksObj.constBegin(); it != tracksObj.constEnd(); ++it) {
        if (!it.value().isArray()) continue;
        const QJsonArray arr = it.value().toArray();
        std::vector<LocalPlaylistTrack> list;
        list.reserve(static_cast<size_t>(arr.size()));
        for (const auto& tv : arr) {
            if (tv.isObject()) {
                list.push_back(localTrackFromJson(tv.toObject()));
            }
        }
        m_tracksByTag[it.key().toStdString()] = std::move(list);
    }
    return true;
}

bool LocalPlaylistStore::save() const {
    QJsonObject root;
    QJsonArray plArr;
    for (const auto& p : m_playlists) {
        plArr.push_back(localPlaylistToJson(p));
    }
    root[QStringLiteral("playlists")] = plArr;

    QJsonObject tracksObj;
    for (const auto& [tag, list] : m_tracksByTag) {
        QJsonArray arr;
        for (const auto& t : list) {
            arr.push_back(localTrackToJson(t));
        }
        tracksObj[QString::fromStdString(tag)] = arr;
    }
    root[QStringLiteral("tracks")] = tracksObj;
    return writeJsonAtomic(m_filePath, QJsonDocument(root));
}

std::optional<LocalPlaylist> LocalPlaylistStore::findPlaylist(const PlaylistKey& key) const {
    for (const auto& p : m_playlists) {
        if (p.key == key) return p;
    }
    return std::nullopt;
}

void LocalPlaylistStore::enforcePlaylistCap() {
    if (static_cast<int>(m_playlists.size()) <= LocalPlaylistSync::kMaxPlaylists) {
        return;
    }
    std::vector<size_t> order(m_playlists.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return m_playlists[a].updatedAt > m_playlists[b].updatedAt;
    });

    std::vector<bool> keep(m_playlists.size(), false);
    for (size_t i = 0; i < static_cast<size_t>(LocalPlaylistSync::kMaxPlaylists); ++i) {
        keep[order[i]] = true;
    }

    std::vector<LocalPlaylist> kept;
    kept.reserve(static_cast<size_t>(LocalPlaylistSync::kMaxPlaylists));
    for (size_t i = 0; i < m_playlists.size(); ++i) {
        if (keep[i]) {
            kept.push_back(std::move(m_playlists[i]));
        } else {
            m_tracksByTag.erase(m_playlists[i].key.tag());
        }
    }
    m_playlists = std::move(kept);
}

LocalPlaylist LocalPlaylistStore::createPlaylist(const std::string& name, int64_t nowMs) {
    const std::string uid = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    return createPlaylist(LocalPlaylistSync::localOnlyKey(uid), name, nowMs, 0);
}

LocalPlaylist LocalPlaylistStore::createPlaylist(const PlaylistKey& key,
                                                 const std::string& name,
                                                 int64_t nowMs,
                                                 int64_t dirId) {
    if (auto existing = findPlaylist(key)) {
        return *existing;
    }
    const int64_t now = effectiveNow(nowMs);
    LocalPlaylist p;
    p.key = key;
    p.name = name;
    p.createdAt = now;
    p.updatedAt = now;
    p.lastSyncedAt = 0;
    p.dirId = dirId;
    m_playlists.push_back(p);
    enforcePlaylistCap();
    save();
    return p;
}

bool LocalPlaylistStore::renamePlaylist(const PlaylistKey& key, const std::string& newName, int64_t nowMs) {
    for (auto& p : m_playlists) {
        if (p.key == key) {
            p.name = newName;
            p.updatedAt = effectiveNow(nowMs);
            save();
            return true;
        }
    }
    return false;
}

bool LocalPlaylistStore::deletePlaylist(const PlaylistKey& key) {
    const auto oldSize = m_playlists.size();
    m_playlists.erase(
        std::remove_if(m_playlists.begin(), m_playlists.end(),
                       [&](const LocalPlaylist& p) { return p.key == key; }),
        m_playlists.end());
    const bool erasedTracks = m_tracksByTag.erase(key.tag()) > 0;
    if (m_playlists.size() != oldSize || erasedTracks) {
        save();
        return true;
    }
    return false;
}

bool LocalPlaylistStore::clearPlaylist(const PlaylistKey& key, int64_t nowMs) {
    auto it = std::find_if(m_playlists.begin(), m_playlists.end(),
                           [&](const LocalPlaylist& p) { return p.key == key; });
    if (it == m_playlists.end()) {
        return false;
    }
    const int64_t now = effectiveNow(nowMs);
    auto& list = m_tracksByTag[key.tag()];
    if (key.isLocalOnly()) {
        list.clear();
    } else {
        list = LocalPlaylistSync::trimToLimit(LocalPlaylistSync::clearAll(list, now));
    }
    it->updatedAt = now;
    save();
    return true;
}

std::vector<LocalPlaylistTrack> LocalPlaylistStore::tracks(const PlaylistKey& key) const {
    const auto it = m_tracksByTag.find(key.tag());
    if (it == m_tracksByTag.end()) return {};
    return it->second;
}

std::vector<LocalPlaylistTrack> LocalPlaylistStore::visibleTracks(const PlaylistKey& key) const {
    const auto it = m_tracksByTag.find(key.tag());
    if (it == m_tracksByTag.end()) return {};
    std::vector<LocalPlaylistTrack> out;
    out.reserve(it->second.size());
    for (const auto& t : it->second) {
        if (t.isVisible()) out.push_back(t);
    }
    return out;
}

int LocalPlaylistStore::visibleTrackCount(const PlaylistKey& key) const {
    const auto it = m_tracksByTag.find(key.tag());
    if (it == m_tracksByTag.end()) return 0;
    int count = 0;
    for (const auto& t : it->second) {
        if (t.isVisible()) ++count;
    }
    return count;
}

QString LocalPlaylistStore::firstCoverUrl(const PlaylistKey& key) const {
    const auto it = m_tracksByTag.find(key.tag());
    if (it == m_tracksByTag.end()) return {};
    for (const auto& t : it->second) {
        if (!t.isVisible() || !t.song) continue;
        const QString cover = t.song->coverUrl();
        if (!cover.isEmpty()) return cover;
    }
    return {};
}

bool LocalPlaylistStore::addTrack(const PlaylistKey& key, const SongItem& song, int64_t nowMs) {
    return addTracks(key, {song}, nowMs);
}

bool LocalPlaylistStore::addTracks(const PlaylistKey& key, const std::vector<SongItem>& songs, int64_t nowMs) {
    auto it = std::find_if(m_playlists.begin(), m_playlists.end(),
                           [&](const LocalPlaylist& p) { return p.key == key; });
    if (it == m_playlists.end()) {
        return false;
    }
    const int64_t now = effectiveNow(nowMs);
    auto& list = m_tracksByTag[key.tag()];
    list.reserve(list.size() + songs.size());

    std::unordered_map<TrackKey, size_t, TrackKeyHash> indexByKey;
    indexByKey.reserve(list.size() + songs.size());
    for (size_t i = 0; i < list.size(); ++i) {
        indexByKey[list[i].trackKey] = i;
    }

    for (const auto& song : songs) {
        if (song.id <= 0) continue;
        const TrackKey tk = song.trackKey();
        const auto found = indexByKey.find(tk);
        if (found != indexByKey.end()) {
            // Rule 7: clear tombstone, promote origin to Local, keep index, refresh payload
            auto& existing = list[found->second];
            existing.origin = LocalTrackOrigin::Local;
            existing.tombstoned = false;
            existing.tombstonedAt = 0;
            existing.song = song;
        } else {
            // Rule 5: append to tail with origin Local
            LocalPlaylistTrack fresh;
            fresh.trackKey = tk;
            fresh.origin = LocalTrackOrigin::Local;
            fresh.addedAt = now;
            fresh.tombstoned = false;
            fresh.tombstonedAt = 0;
            fresh.song = song;
            indexByKey[tk] = list.size();
            list.push_back(std::move(fresh));
        }
    }

    list = LocalPlaylistSync::trimToLimit(list);
    it->updatedAt = now;
    save();
    return true;
}

bool LocalPlaylistStore::removeTrack(const PlaylistKey& key, const TrackKey& trackKey, int64_t nowMs) {
    return removeTracks(key, {trackKey}, nowMs);
}

bool LocalPlaylistStore::removeTracks(const PlaylistKey& key,
                                      const std::vector<TrackKey>& trackKeys,
                                      int64_t nowMs) {
    auto it = std::find_if(m_playlists.begin(), m_playlists.end(),
                           [&](const LocalPlaylist& p) { return p.key == key; });
    if (it == m_playlists.end()) {
        return false;
    }
    const int64_t now = effectiveNow(nowMs);
    auto& list = m_tracksByTag[key.tag()];

    std::unordered_set<TrackKey, TrackKeyHash> removeSet;
    removeSet.reserve(trackKeys.size() * 2 + 1);
    for (const auto& tk : trackKeys) {
        removeSet.insert(tk);
    }

    for (auto& t : list) {
        if (!t.tombstoned && removeSet.find(t.trackKey) != removeSet.end()) {
            t.tombstoned = true;
            t.tombstonedAt = now;
        }
    }

    list = LocalPlaylistSync::trimToLimit(list);
    it->updatedAt = now;
    save();
    return true;
}

PlaylistSyncResult LocalPlaylistStore::syncRemote(const Playlist& playlist,
                                                  const std::vector<SongItem>& remoteSongs,
                                                  int64_t nowMs) {
    const int64_t now = effectiveNow(nowMs);
    auto it = std::find_if(m_playlists.begin(), m_playlists.end(),
                           [&](const LocalPlaylist& p) { return p.key == playlist.key; });
    if (it == m_playlists.end()) {
        LocalPlaylist p;
        p.key = playlist.key;
        p.name = playlist.name;
        p.createdAt = now;
        p.updatedAt = now;
        p.lastSyncedAt = now;
        p.dirId = playlist.dirId;
        m_playlists.push_back(std::move(p));
        it = std::prev(m_playlists.end());
    } else {
        if (!playlist.name.empty()) it->name = playlist.name;
        if (playlist.dirId != 0) it->dirId = playlist.dirId;
        it->updatedAt = now;
        it->lastSyncedAt = now;
    }

    const std::string tag = playlist.key.tag();
    PlaylistSyncResult res = LocalPlaylistSync::merge(m_tracksByTag[tag], remoteSongs, now);
    res.tracks = LocalPlaylistSync::trimToLimit(res.tracks);
    m_tracksByTag[tag] = res.tracks;

    enforcePlaylistCap();
    save();
    return res;
}

void LocalPlaylistStore::trimToLimit(const PlaylistKey& key, int maxTracks) {
    auto it = m_tracksByTag.find(key.tag());
    if (it == m_tracksByTag.end()) return;
    it->second = LocalPlaylistSync::trimToLimit(it->second, maxTracks);
    save();
}

// ===========================================================================
// SavedSongSync
// ===========================================================================
namespace SavedSongSync {

std::vector<SavedSongEntry> boundTombstones(const std::vector<SavedSongEntry>& local,
                                            int maxTombstones) {
    int tombstoneCount = 0;
    for (const auto& e : local) {
        if (e.tombstoned) ++tombstoneCount;
    }
    if (tombstoneCount <= maxTombstones) {
        return local;
    }

    std::vector<SavedSongEntry> out;
    out.reserve(local.size());
    std::vector<SavedSongEntry> tombstones;
    tombstones.reserve(static_cast<size_t>(tombstoneCount));
    for (const auto& e : local) {
        if (e.tombstoned) {
            tombstones.push_back(e);
        } else {
            out.push_back(e);
        }
    }
    std::stable_sort(tombstones.begin(), tombstones.end(),
                     [](const SavedSongEntry& a, const SavedSongEntry& b) {
                         return a.addedAt > b.addedAt;
                     });
    const size_t keep = maxTombstones > 0 ? std::min<size_t>(static_cast<size_t>(maxTombstones), tombstones.size()) : 0;
    for (size_t i = 0; i < keep; ++i) {
        out.push_back(std::move(tombstones[i]));
    }
    return out;
}

std::vector<SavedSongEntry> merge(const std::vector<SavedSongEntry>& local,
                                  const std::vector<SongItem>& remoteSongs,
                                  int64_t nowMs) {
    std::unordered_map<TrackKey, SavedSongEntry, TrackKeyHash> existing;
    existing.reserve(local.size() * 2 + 1);
    for (const auto& e : local) {
        existing[e.trackKey] = e;
    }

    std::unordered_set<TrackKey, TrackKeyHash> covered;
    covered.reserve(remoteSongs.size() * 2 + 1);
    for (const auto& s : remoteSongs) {
        if (s.id > 0) covered.insert(s.trackKey());
    }

    std::vector<SavedSongEntry> out;
    out.reserve(local.size() + remoteSongs.size());
    std::unordered_set<TrackKey, TrackKeyHash> inserted;
    inserted.reserve(local.size() + remoteSongs.size());

    auto pushUnique = [&](const SavedSongEntry& e) {
        if (inserted.insert(e.trackKey).second) {
            out.push_back(e);
        }
    };

    // 1. Local manually added visible items stay at the head in original order
    for (const auto& e : local) {
        if (e.origin == SavedSongOrigin::Local && e.isVisible()) {
            pushUnique(e);
        }
    }

    // 2. Remote-ordered visible items (Rules 1, 2, 4)
    for (const auto& s : remoteSongs) {
        if (s.id <= 0) continue;
        const TrackKey key = s.trackKey();
        const auto it = existing.find(key);
        if (it != existing.end()) {
            if (it->second.tombstoned) {
                continue; // Rule 4: skip tombstoned
            }
            pushUnique(it->second); // Rule 2: keep existing untouched
        } else {
            SavedSongEntry fresh;
            fresh.trackKey = key;
            fresh.origin = SavedSongOrigin::Remote;
            fresh.addedAt = nowMs;
            fresh.tombstoned = false;
            fresh.song = s;
            pushUnique(fresh); // Rule 1: add Remote
        }
    }

    // 3. Visible local entries not covered by remote (Rule 3: add-only)
    for (const auto& e : local) {
        if (!e.isVisible()) continue;
        if (covered.find(e.trackKey) != covered.end()) continue;
        pushUnique(e);
    }

    // 4. Tombstone tail (bounded to kMaxTombstones, newest addedAt first)
    std::vector<SavedSongEntry> tombstones;
    for (const auto& e : local) {
        if (e.tombstoned) tombstones.push_back(e);
    }
    std::stable_sort(tombstones.begin(), tombstones.end(),
                     [](const SavedSongEntry& a, const SavedSongEntry& b) {
                         return a.addedAt > b.addedAt;
                     });
    const size_t keep = std::min<size_t>(static_cast<size_t>(kMaxTombstones), tombstones.size());
    for (size_t i = 0; i < keep; ++i) {
        pushUnique(tombstones[i]);
    }

    return out;
}

std::vector<SavedSongEntry> addManual(const std::vector<SavedSongEntry>& local,
                                      const SongItem& song,
                                      int64_t nowMs,
                                      bool* changed) {
    if (changed) *changed = false;
    if (song.id <= 0) return local;
    const TrackKey key = song.trackKey();
    for (const auto& e : local) {
        if (e.trackKey == key && e.isVisible()) {
            return local; // Idempotent
        }
    }

    SavedSongEntry fresh;
    fresh.trackKey = key;
    fresh.origin = SavedSongOrigin::Local;
    fresh.addedAt = nowMs;
    fresh.tombstoned = false;
    fresh.song = song;

    std::vector<SavedSongEntry> out;
    out.reserve(local.size() + 1);
    out.push_back(std::move(fresh)); // Rules 5 & 7: prepend to head
    for (const auto& e : local) {
        if (e.trackKey != key) {
            out.push_back(e);
        }
    }
    if (changed) *changed = true;
    return out;
}

std::vector<SavedSongEntry> remove(const std::vector<SavedSongEntry>& local,
                                   const TrackKey& key,
                                   bool* changed) {
    if (changed) *changed = false;
    size_t idx = local.size();
    for (size_t i = 0; i < local.size(); ++i) {
        if (local[i].trackKey == key) {
            idx = i;
            break;
        }
    }
    if (idx == local.size() || local[idx].tombstoned) {
        return local;
    }
    std::vector<SavedSongEntry> out = local;
    out[idx].tombstoned = true; // Rule 6: tombstone in-place
    if (changed) *changed = true;
    return boundTombstones(out, kMaxTombstones);
}

bool isRemoteLikeEligible(int64_t songId) noexcept {
    return isNeteaseId(songId);
}

} // namespace SavedSongSync

// ===========================================================================
// SavedSongsStore
// ===========================================================================
SavedSongsStore::SavedSongsStore(QString filePath)
    : m_filePath(filePath.isEmpty()
                     ? SettingsStore::dataDir() + QStringLiteral("/saved_songs.json")
                     : std::move(filePath)) {}

void SavedSongsStore::rebuildLikedIndex() {
    m_likedKeys.clear();
    m_likedKeys.reserve(m_entries.size());
    for (const auto& e : m_entries) {
        if (e.isVisible()) {
            m_likedKeys.insert(e.trackKey);
        }
    }
}

bool SavedSongsStore::load() {
    const auto docOpt = readJsonDoc(m_filePath);
    if (!docOpt || !docOpt->isArray()) {
        return false;
    }
    m_entries.clear();
    const QJsonArray arr = docOpt->array();
    m_entries.reserve(static_cast<size_t>(arr.size()));
    std::unordered_set<TrackKey, TrackKeyHash> seen;
    seen.reserve(static_cast<size_t>(arr.size()) * 2 + 1);
    for (const auto& v : arr) {
        if (v.isObject()) {
            SavedSongEntry e = savedSongFromJson(v.toObject());
            if (e.trackKey.isValid() && seen.insert(e.trackKey).second) {
                m_entries.push_back(std::move(e));
            }
        }
    }
    rebuildLikedIndex();
    return true;
}

bool SavedSongsStore::save() const {
    QJsonArray arr;
    for (const auto& e : m_entries) {
        arr.push_back(savedSongToJson(e));
    }
    return writeJsonAtomic(m_filePath, QJsonDocument(arr));
}

std::vector<SongItem> SavedSongsStore::visibleSongs() const {
    std::vector<SongItem> out;
    out.reserve(m_entries.size());
    for (const auto& e : m_entries) {
        if (e.isVisible()) {
            out.push_back(e.song);
        }
    }
    return out;
}

bool SavedSongsStore::isLiked(const TrackKey& key) const {
    return m_likedKeys.find(key) != m_likedKeys.end();
}

bool SavedSongsStore::addSong(const SongItem& song, int64_t nowMs) {
    bool changed = false;
    m_entries = SavedSongSync::addManual(m_entries, song, effectiveNow(nowMs), &changed);
    if (changed) {
        rebuildLikedIndex();
        save();
    }
    return changed;
}

int SavedSongsStore::addSongs(const std::vector<SongItem>& songs, int64_t nowMs) {
    if (songs.empty()) return 0;
    const int64_t ts = effectiveNow(nowMs);

    std::unordered_map<TrackKey, size_t, TrackKeyHash> indexByKey;
    indexByKey.reserve((m_entries.size() + songs.size()) * 2 + 1);
    for (size_t i = 0; i < m_entries.size(); ++i) {
        indexByKey.emplace(m_entries[i].trackKey, i);
    }

    int addedCount = 0;
    bool anyChanged = false;
    std::vector<SavedSongEntry> prepended;
    prepended.reserve(songs.size());
    std::unordered_set<TrackKey, TrackKeyHash> newlyPrepended;
    newlyPrepended.reserve(songs.size() * 2 + 1);

    for (const auto& song : songs) {
        if (song.id <= 0) continue;
        const TrackKey key = song.trackKey();
        const auto it = indexByKey.find(key);
        if (it == indexByKey.end()) {
            if (!newlyPrepended.insert(key).second) continue;
            SavedSongEntry fresh;
            fresh.trackKey = key;
            fresh.origin = SavedSongOrigin::Local;
            fresh.addedAt = ts;
            fresh.tombstoned = false;
            fresh.song = song;
            prepended.push_back(std::move(fresh));
            ++addedCount;
            anyChanged = true;
        } else {
            SavedSongEntry& existing = m_entries[it->second];
            if (existing.tombstoned) {
                existing.tombstoned = false;
                existing.origin = SavedSongOrigin::Local;
                existing.addedAt = ts;
                existing.song = song;
                ++addedCount;
                anyChanged = true;
            }
        }
    }

    if (anyChanged) {
        if (!prepended.empty()) {
            std::vector<SavedSongEntry> merged;
            merged.reserve(prepended.size() + m_entries.size());
            for (auto& e : prepended) merged.push_back(std::move(e));
            for (auto& e : m_entries) merged.push_back(std::move(e));
            m_entries = std::move(merged);
        }
        rebuildLikedIndex();
        save();
    }
    return addedCount;
}

bool SavedSongsStore::removeSong(const TrackKey& key) {
    bool changed = false;
    m_entries = SavedSongSync::remove(m_entries, key, &changed);
    if (changed) {
        rebuildLikedIndex();
        save();
    }
    return changed;
}

bool SavedSongsStore::toggleLike(const SongItem& song, int64_t nowMs) {
    if (song.id <= 0) return false;
    const TrackKey key = song.trackKey();
    if (isLiked(key)) {
        removeSong(key);
        return false;
    }
    addSong(song, nowMs);
    return true;
}

void SavedSongsStore::syncRemote(const std::vector<SongItem>& remoteSongs, int64_t nowMs) {
    m_entries = SavedSongSync::merge(m_entries, remoteSongs, effectiveNow(nowMs));
    rebuildLikedIndex();
    save();
}

void SavedSongsStore::clear() {
    m_entries.clear();
    m_likedKeys.clear();
    save();
}

// ===========================================================================
// SearchHistoryStore
// ===========================================================================
QString SearchHistoryItem::dedupeKey(SearchHistorySection section) const {
    if (section == SearchHistorySection::Songs) {
        const MusicSource src = source.isEmpty() ? sourceOfId(id) : parseSourceKeyQ(source);
        return QStringLiteral("%1:%2").arg(sourceKeyQ(src)).arg(id);
    }
    const QString src = source.trimmed().toLower();
    if (!src.isEmpty()) {
        return QStringLiteral("%1:%2").arg(src).arg(id);
    }
    return QString::number(id);
}

SearchHistoryStore::SearchHistoryStore(QString filePath)
    : m_filePath(filePath.isEmpty()
                     ? SettingsStore::dataDir() + QStringLiteral("/search_history.json")
                     : std::move(filePath)) {}

QString SearchHistoryStore::sectionKey(SearchHistorySection section) {
    switch (section) {
        case SearchHistorySection::Songs:   return QStringLiteral("songs");
        case SearchHistorySection::Albums:  return QStringLiteral("albums");
        case SearchHistorySection::Artists: return QStringLiteral("artists");
    }
    return QStringLiteral("songs");
}

std::vector<SearchHistoryItem>& SearchHistoryStore::bucket(SearchHistorySection section) {
    switch (section) {
        case SearchHistorySection::Songs:   return m_songs;
        case SearchHistorySection::Albums:  return m_albums;
        case SearchHistorySection::Artists: return m_artists;
    }
    return m_songs;
}

const std::vector<SearchHistoryItem>& SearchHistoryStore::bucket(SearchHistorySection section) const {
    switch (section) {
        case SearchHistorySection::Songs:   return m_songs;
        case SearchHistorySection::Albums:  return m_albums;
        case SearchHistorySection::Artists: return m_artists;
    }
    return m_songs;
}

bool SearchHistoryStore::load() {
    const auto docOpt = readJsonDoc(m_filePath);
    if (!docOpt || !docOpt->isObject()) {
        return false;
    }
    const QJsonObject root = docOpt->object();
    auto loadSection = [&](SearchHistorySection sec) {
        auto& list = bucket(sec);
        list.clear();
        const QJsonArray arr = root.value(sectionKey(sec)).toArray();
        for (const auto& v : arr) {
            if (v.isObject()) {
                list.push_back(historyItemFromJson(v.toObject()));
            }
        }
    };
    loadSection(SearchHistorySection::Songs);
    loadSection(SearchHistorySection::Albums);
    loadSection(SearchHistorySection::Artists);
    return true;
}

bool SearchHistoryStore::save() const {
    QJsonObject root;
    auto saveSection = [&](SearchHistorySection sec) {
        QJsonArray arr;
        for (const auto& item : bucket(sec)) {
            arr.push_back(historyItemToJson(item));
        }
        root[sectionKey(sec)] = arr;
    };
    saveSection(SearchHistorySection::Songs);
    saveSection(SearchHistorySection::Albums);
    saveSection(SearchHistorySection::Artists);
    return writeJsonAtomic(m_filePath, QJsonDocument(root));
}

void SearchHistoryStore::add(SearchHistorySection section, SearchHistoryItem item, int64_t nowMs) {
    const int64_t now = effectiveNow(nowMs);
    auto& list = bucket(section);

    // Drop expired items
    list.erase(
        std::remove_if(list.begin(), list.end(),
                       [&](const SearchHistoryItem& e) { return now - e.timestampMs > kTtlMs; }),
        list.end());

    // Dedupe
    const QString targetKey = item.dedupeKey(section);
    list.erase(
        std::remove_if(list.begin(), list.end(),
                       [&](const SearchHistoryItem& e) { return e.dedupeKey(section) == targetKey; }),
        list.end());

    item.timestampMs = now;
    list.insert(list.begin(), std::move(item));
    if (static_cast<int>(list.size()) > kMaxItemsPerSection) {
        list.resize(static_cast<size_t>(kMaxItemsPerSection));
    }
    save();
}

void SearchHistoryStore::addSong(const SongItem& song, int64_t nowMs) {
    if (song.id <= 0) return;
    SearchHistoryItem item;
    item.id = song.id;
    item.title = song.nameQ();
    item.coverUrl = song.coverUrl();
    item.subtitle = song.artistDisplay();
    item.source = sourceKeyQ(song.resolvedSource());
    if (song.sourceId) item.sourceId = QString::fromStdString(*song.sourceId);
    if (song.mediaId) item.mediaId = QString::fromStdString(*song.mediaId);
    add(SearchHistorySection::Songs, std::move(item), nowMs);
}

std::vector<SearchHistoryItem> SearchHistoryStore::items(SearchHistorySection section, int64_t nowMs) {
    const int64_t now = effectiveNow(nowMs);
    auto& list = bucket(section);
    const size_t before = list.size();
    list.erase(
        std::remove_if(list.begin(), list.end(),
                       [&](const SearchHistoryItem& e) { return now - e.timestampMs > kTtlMs; }),
        list.end());
    if (list.size() != before) {
        save();
    }
    return list;
}

void SearchHistoryStore::remove(SearchHistorySection section, const SearchHistoryItem& item) {
    auto& list = bucket(section);
    const QString targetKey = item.dedupeKey(section);
    const size_t before = list.size();
    list.erase(
        std::remove_if(list.begin(), list.end(),
                       [&](const SearchHistoryItem& e) { return e.dedupeKey(section) == targetKey; }),
        list.end());
    if (list.size() != before) {
        save();
    }
}

void SearchHistoryStore::clearSection(SearchHistorySection section) {
    bucket(section).clear();
    save();
}

void SearchHistoryStore::clearAll() {
    m_songs.clear();
    m_albums.clear();
    m_artists.clear();
    save();
}

// ===========================================================================
// LocalLibraryStore
// ===========================================================================
LocalLibraryStore::LocalLibraryStore(QString filePath)
    : m_filePath(filePath.isEmpty()
                     ? SettingsStore::dataDir() + QStringLiteral("/local_library.json")
                     : std::move(filePath)) {}

bool LocalLibraryStore::load() {
    const auto docOpt = readJsonDoc(m_filePath);
    if (!docOpt || !docOpt->isArray()) {
        return false;
    }
    m_songs.clear();
    const QJsonArray arr = docOpt->array();
    m_songs.reserve(static_cast<size_t>(arr.size()));
    for (const auto& v : arr) {
        if (v.isObject()) {
            SongItem s = SongItem::fromJson(v.toObject());
            if (s.id > 0) {
                m_songs.push_back(std::move(s));
            }
        }
    }
    return true;
}

bool LocalLibraryStore::save() const {
    QJsonArray arr;
    for (const auto& s : m_songs) {
        arr.push_back(s.toJson());
    }
    return writeJsonAtomic(m_filePath, QJsonDocument(arr));
}

void LocalLibraryStore::setSongs(const std::vector<SongItem>& songs) {
    m_songs = songs;
    save();
}

int LocalLibraryStore::mergeScanned(const std::vector<SongItem>& scanned) {
    std::unordered_map<int64_t, size_t> indexById;
    indexById.reserve(m_songs.size() + scanned.size());
    for (size_t i = 0; i < m_songs.size(); ++i) {
        indexById[m_songs[i].id] = i;
    }

    int added = 0;
    for (const auto& s : scanned) {
        if (s.id <= 0) continue;
        const auto it = indexById.find(s.id);
        if (it != indexById.end()) {
            m_songs[it->second] = s;
        } else {
            indexById[s.id] = m_songs.size();
            m_songs.push_back(s);
            ++added;
        }
    }
    save();
    return added;
}

int LocalLibraryStore::removeMissing() {
    const size_t before = m_songs.size();
    m_songs.erase(
        std::remove_if(m_songs.begin(), m_songs.end(),
                       [](const SongItem& s) {
                           if (!s.localPath || s.localPath->empty()) return true;
                           return !QFileInfo::exists(QString::fromStdString(*s.localPath));
                       }),
        m_songs.end());
    const int removed = static_cast<int>(before - m_songs.size());
    if (removed > 0) save();
    return removed;
}

void LocalLibraryStore::clear() {
    m_songs.clear();
    save();
}

} // namespace arris
