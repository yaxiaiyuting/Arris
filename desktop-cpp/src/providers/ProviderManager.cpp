#include "providers/ProviderManager.hpp"

#include "core/CrossSourceMatcher.hpp"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace arris {

namespace {

template <typename T>
std::vector<T> interleaveRoundRobin(const std::vector<std::vector<T>>& buckets) {
    size_t maxLen = 0;
    size_t total = 0;
    for (const auto& b : buckets) {
        maxLen = std::max(maxLen, b.size());
        total += b.size();
    }
    std::vector<T> out;
    out.reserve(total);
    for (size_t i = 0; i < maxLen; ++i) {
        for (const auto& b : buckets) {
            if (i < b.size()) {
                out.push_back(b[i]);
            }
        }
    }
    return out;
}

} // namespace

ProviderManager::ProviderManager(NeteaseClient* netease,
                                 QqClient* qq,
                                 BiliClient* bili,
                                 LocalLibraryStore* localLib,
                                 LyricsCache* lyricsCache,
                                 QObject* parent)
    : QObject(parent),
      m_netease(netease),
      m_qq(qq),
      m_bili(bili),
      m_localLib(localLib),
      m_lyricsCache(lyricsCache) {
    setDirectCnConnection(m_directCnConnection);
}

void ProviderManager::setDirectCnConnection(bool direct) {
    m_directCnConnection = direct;
    if (m_netease) m_netease->setDirectCnConnection(direct);
    if (m_qq) m_qq->setDirectCnConnection(direct);
    if (m_bili) m_bili->setDirectCnConnection(direct);
}

void ProviderManager::clearUrlCache() {
    m_urlCache.clear();
}

void ProviderManager::cachePlayUrl(const QString& cacheKey, const SongUrlResult& res) {
    // Never cache failed, empty, or trial URLs
    if (!res.ok || res.url.empty() || res.isTrial) return;

    const int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
    const int64_t effectiveExpiresAtMs = (res.expiresAtMs > 0)
                                             ? (res.expiresAtMs - kUrlCacheExpiryMarginMs)
                                             : (nowMs + kDefaultUrlCacheTtlMs);
    if (effectiveExpiresAtMs <= nowMs) return;

    if (m_urlCache.size() >= kMaxUrlCacheEntries && !m_urlCache.contains(cacheKey)) {
        auto oldestIt = m_urlCache.begin();
        for (auto it = m_urlCache.begin(); it != m_urlCache.end(); ++it) {
            if (it.value().storedAtMs < oldestIt.value().storedAtMs) {
                oldestIt = it;
            }
        }
        m_urlCache.erase(oldestIt);
    }
    m_urlCache.insert(cacheKey, CachedUrl{res, nowMs, effectiveExpiresAtMs});
}

void ProviderManager::searchAll(const QString& query,
                                SearchType type,
                                int page,
                                int limit,
                                SearchCallback callback) {
    runSearch(query, type, page, limit, /*progressive=*/false, std::move(callback));
}

void ProviderManager::searchAllProgressive(const QString& query,
                                           SearchType type,
                                           int page,
                                           int limit,
                                           SearchCallback onUpdate) {
    runSearch(query, type, page, limit, /*progressive=*/true, std::move(onUpdate));
}

void ProviderManager::runSearch(const QString& query,
                                SearchType type,
                                int page,
                                int limit,
                                bool progressive,
                                SearchCallback callback) {
    if (!callback) return;
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        callback(SearchResult{});
        return;
    }

    struct SourceSlot {
        MusicSource source = MusicSource::Netease;
        bool done = false;
        SourceSearchStatus status;
        std::vector<SongItem> songs;
        std::vector<AlbumDetail> albums;
        std::vector<ArtistDetail> artists;
        QPointer<QTimer> timer;
    };

    struct State {
        int remaining = 0;
        bool progressive = false;
        std::vector<SourceSlot> sourceSlots;
        SearchCallback callback;

        SearchResult buildAggregated() const {
            SearchResult out;
            std::vector<std::vector<SongItem>> songBuckets;
            std::vector<std::vector<AlbumDetail>> albumBuckets;
            std::vector<std::vector<ArtistDetail>> artistBuckets;
            songBuckets.reserve(sourceSlots.size());
            albumBuckets.reserve(sourceSlots.size());
            artistBuckets.reserve(sourceSlots.size());
            out.statuses.reserve(sourceSlots.size());

            for (const auto& s : sourceSlots) {
                out.statuses.push_back(s.status);
                songBuckets.push_back(s.songs);
                albumBuckets.push_back(s.albums);
                artistBuckets.push_back(s.artists);
            }
            out.songs = interleaveRoundRobin(songBuckets);
            out.albums = interleaveRoundRobin(albumBuckets);
            out.artists = interleaveRoundRobin(artistBuckets);
            return out;
        }
    };

    const bool includeBili = m_bili && m_bilibiliEnabled && type == SearchType::Songs && page == 1;

    auto state = std::make_shared<State>();
    state->progressive = progressive;
    state->callback = std::move(callback);

    auto addSlot = [&](MusicSource src) -> size_t {
        SourceSlot slot;
        slot.source = src;
        slot.status.source = src;
        slot.status.pending = true;
        state->sourceSlots.push_back(std::move(slot));
        return state->sourceSlots.size() - 1;
    };

    const std::optional<size_t> ncmIdx = m_netease ? std::optional<size_t>{addSlot(MusicSource::Netease)} : std::nullopt;
    const std::optional<size_t> qqIdx = m_qq ? std::optional<size_t>{addSlot(MusicSource::QqMusic)} : std::nullopt;
    const std::optional<size_t> biliIdx = includeBili ? std::optional<size_t>{addSlot(MusicSource::Bilibili)} : std::nullopt;

    if (state->sourceSlots.empty()) {
        state->callback(SearchResult{});
        return;
    }
    state->remaining = static_cast<int>(state->sourceSlots.size());

    auto completeSlot = [state](size_t idx,
                                SourceSearchStatus status,
                                std::vector<SongItem> songs,
                                std::vector<AlbumDetail> albums,
                                std::vector<ArtistDetail> artists) {
        auto& slot = state->sourceSlots[idx];
        if (slot.done) return;
        slot.done = true;
        if (slot.timer) {
            slot.timer->stop();
            slot.timer->deleteLater();
            slot.timer.clear();
        }
        status.source = slot.source;
        status.pending = false;
        slot.status = std::move(status);
        slot.songs = std::move(songs);
        slot.albums = std::move(albums);
        slot.artists = std::move(artists);

        --state->remaining;
        if (state->progressive || state->remaining <= 0) {
            if (state->callback) {
                state->callback(state->buildAggregated());
            }
        }
    };

    // Start 5s per-source timeout timers
    QPointer<ProviderManager> self(this);
    for (size_t i = 0; i < state->sourceSlots.size(); ++i) {
        auto* timer = new QTimer(this);
        timer->setSingleShot(true);
        timer->setInterval(kPerSourceSearchTimeoutMs);
        state->sourceSlots[i].timer = timer;
        connect(timer, &QTimer::timeout, this, [self, i, completeSlot]() {
            if (!self) return;
            SourceSearchStatus timedOutSt;
            timedOutSt.pending = false;
            timedOutSt.ok = false;
            timedOutSt.timedOut = true;
            timedOutSt.errorMessage = QStringLiteral("搜索超时");
            completeSlot(i, std::move(timedOutSt), {}, {}, {});
        });
        timer->start();
    }

    if (ncmIdx) {
        const size_t idx = *ncmIdx;
        m_netease->search(trimmed, type, page, limit, [self, idx, completeSlot](const SearchResult& res) {
            if (!self) return;
            SourceSearchStatus st;
            st.source = MusicSource::Netease;
            if (!res.statuses.empty()) {
                st = res.statuses.front();
            } else {
                st.ok = true;
            }
            completeSlot(idx, std::move(st), res.songs, res.albums, res.artists);
        });
    }

    if (qqIdx) {
        const size_t idx = *qqIdx;
        m_qq->search(trimmed, type, page, limit, [self, idx, completeSlot](const SearchResult& res) {
            if (!self) return;
            SourceSearchStatus st;
            st.source = MusicSource::QqMusic;
            if (!res.statuses.empty()) {
                st = res.statuses.front();
            } else {
                st.ok = true;
            }
            completeSlot(idx, std::move(st), res.songs, res.albums, res.artists);
        });
    }

    if (biliIdx) {
        const size_t idx = *biliIdx;
        m_bili->searchVideos(trimmed, std::min(limit, 20),
                             [self, idx, completeSlot](const std::vector<SongItem>& songs, const QString& err) {
                                 if (!self) return;
                                 SourceSearchStatus st;
                                 st.source = MusicSource::Bilibili;
                                 st.ok = err.isEmpty();
                                 st.totalCount = static_cast<int>(songs.size());
                                 st.errorMessage = err;
                                 completeSlot(idx, std::move(st), songs, {}, {});
                             });
    }
}

void ProviderManager::fetchSearchSuggest(const QString& query, SuggestCallback callback) {
    if (!callback) return;
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        SearchSuggestResult empty;
        empty.query = trimmed;
        callback(empty, {});
        return;
    }

    int expected = 0;
    if (m_netease) ++expected;
    if (m_qq) ++expected;
    if (expected == 0) {
        SearchSuggestResult empty;
        empty.query = trimmed;
        callback(empty, {});
        return;
    }

    struct SuggestJoin {
        int remaining = 0;
        bool anyOk = false;
        QString lastErr;
        QString query;
        SearchSuggestResult ncm;
        SearchSuggestResult qq;
        SuggestCallback callback;

        void tick() {
            if (--remaining > 0) return;
            SearchSuggestResult merged;
            merged.query = query;

            // Interleave & deduplicate keywords
            QSet<QString> seenKw;
            const qsizetype maxKw = std::max(ncm.keywords.size(), qq.keywords.size());
            auto addKw = [&](const QString& kw) {
                const QString t = kw.trimmed();
                if (t.isEmpty()) return;
                const QString low = t.toLower();
                if (seenKw.contains(low)) return;
                seenKw.insert(low);
                merged.keywords.push_back(t);
            };
            for (qsizetype i = 0; i < maxKw; ++i) {
                if (i < ncm.keywords.size()) addKw(ncm.keywords[i]);
                if (i < qq.keywords.size()) addKw(qq.keywords[i]);
                if (merged.keywords.size() >= 12) break;
            }
            if (merged.keywords.size() > 12) {
                merged.keywords = merged.keywords.mid(0, 12);
            }

            merged.songs = interleaveRoundRobin<SongItem>({ncm.songs, qq.songs});
            if (merged.songs.size() > 10) merged.songs.resize(10);

            merged.artists = interleaveRoundRobin<ArtistDetail>({ncm.artists, qq.artists});
            if (merged.artists.size() > 6) merged.artists.resize(6);

            merged.albums = interleaveRoundRobin<AlbumDetail>({ncm.albums, qq.albums});
            if (merged.albums.size() > 6) merged.albums.resize(6);

            if (callback) callback(merged, anyOk ? QString{} : lastErr);
        }
    };

    auto state = std::make_shared<SuggestJoin>();
    state->remaining = expected;
    state->query = trimmed;
    state->callback = std::move(callback);

    QPointer<ProviderManager> self(this);
    if (m_netease) {
        m_netease->fetchSearchSuggest(trimmed, [self, state](const SearchSuggestResult& res, const QString& err) {
            if (!self) return;
            if (err.isEmpty()) {
                state->anyOk = true;
                state->ncm = res;
            } else if (state->lastErr.isEmpty()) {
                state->lastErr = err;
            }
            state->tick();
        });
    }
    if (m_qq) {
        m_qq->fetchSearchSuggest(trimmed, [self, state](const SearchSuggestResult& res, const QString& err) {
            if (!self) return;
            if (err.isEmpty()) {
                state->anyOk = true;
                state->qq = res;
            } else if (state->lastErr.isEmpty()) {
                state->lastErr = err;
            }
            state->tick();
        });
    }
}

void ProviderManager::recognizeAudio(const QString& audioFP,
                                     double durationSec,
                                     RecognizeCallback callback) {
    if (!callback) return;
    if (!m_netease) {
        callback({}, QStringLiteral("网易云服务未初始化"));
        return;
    }
    m_netease->recognizeAudio(audioFP, durationSec, std::move(callback));
}

void ProviderManager::resolvePlayUrl(const SongItem& song, const QString& requestedLevel, UrlCallback callback) {
    if (!callback) return;
    const MusicSource src = song.resolvedSource();

    if (src == MusicSource::Local) {
        SongUrlResult res;
        if (song.localPath && QFileInfo::exists(QString::fromStdString(*song.localPath))) {
            res.ok = true;
            res.url = *song.localPath;
            res.requestedLevel = requestedLevel.toStdString();
            res.actualLevel = "lossless";
            res.type = QFileInfo(QString::fromStdString(*song.localPath)).suffix().toLower().toStdString();
        } else {
            res.ok = false;
            res.failure = ResolveFailureKind::Unresolvable;
            res.errorMessage = "本地文件不存在或已被移动";
        }
        callback(res);
        return;
    }

    const QString cacheKey = song.trackKey().tagQ() + QLatin1Char('|') + requestedLevel;
    const int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
    auto it = m_urlCache.find(cacheKey);
    if (it != m_urlCache.end()) {
        const auto& c = it.value();
        if (nowMs < c.effectiveExpiresAtMs && c.result.ok && !c.result.isTrial) {
            callback(c.result);
            return;
        }
        m_urlCache.erase(it);
    }

    QPointer<ProviderManager> self(this);
    auto finishAndCache = [self, cacheKey, callback = std::move(callback)](const SongUrlResult& res) {
        if (!self) return;
        self->cachePlayUrl(cacheKey, res);
        callback(res);
    };

    if (src == MusicSource::Netease && m_netease) {
        m_netease->resolvePlayUrl(
            song, requestedLevel, m_neteaseSessionValid,
            [self, song, requestedLevel, finishAndCache = std::move(finishAndCache)](
                const SongUrlResult& ncmRes) mutable {
                if (!self) return;

                const bool shouldUnblock =
                    self->m_crossSourceUnblock &&
                    self->m_qq != nullptr &&
                    ((!ncmRes.ok && suggestsOtherSource(ncmRes.failure)) ||
                     (ncmRes.ok && ncmRes.isTrial));

                if (!shouldUnblock) {
                    finishAndCache(ncmRes);
                    return;
                }

                // Cross-source auto-unblock: search QQ Music -> CrossSourceMatcher -> resolve QQ URL
                QString searchQuery = song.nameQ().trimmed();
                if (!song.artists.empty() && !song.artists.front().name.empty()) {
                    searchQuery += QLatin1Char(' ') + song.artists.front().nameQ();
                }
                if (searchQuery.isEmpty()) {
                    finishAndCache(ncmRes);
                    return;
                }

                self->m_qq->search(
                    searchQuery, SearchType::Songs, 1, 10,
                    [self, song, requestedLevel, ncmRes,
                     finishAndCache = std::move(finishAndCache)](const SearchResult& qqSearch) mutable {
                        if (!self) return;
                        const auto matched = CrossSourceMatcher::findBestMatch(song, qqSearch.songs);
                        if (!matched || !self->m_qq) {
                            finishAndCache(ncmRes);
                            return;
                        }
                        self->m_qq->resolvePlayUrl(
                            *matched, requestedLevel,
                            [self, ncmRes, finishAndCache = std::move(finishAndCache)](
                                SongUrlResult qqUrl) mutable {
                                if (!self) return;
                                if (qqUrl.ok && !qqUrl.isTrial) {
                                    qqUrl.unblockedFrom = MusicSource::QqMusic;
                                    finishAndCache(qqUrl);
                                    return;
                                }
                                finishAndCache(ncmRes);
                            });
                    });
            });
    } else if (src == MusicSource::QqMusic && m_qq) {
        m_qq->resolvePlayUrl(song, requestedLevel, std::move(finishAndCache));
    } else if (src == MusicSource::Bilibili && m_bili) {
        m_bili->resolvePlayUrl(song, requestedLevel.toStdString(), m_biliPreferFlac,
                               std::move(finishAndCache));
    } else {
        SongUrlResult fail;
        fail.failure = ResolveFailureKind::Unresolvable;
        fail.errorMessage = "当前音源不可用";
        callback(fail);
    }
}

void ProviderManager::fetchLyrics(const SongItem& song, LyricCallback callback) {
    if (!callback) return;
    const MusicSource src = song.resolvedSource();

    if (src == MusicSource::Local) {
        if (song.localPath) {
            const QFileInfo fi(QString::fromStdString(*song.localPath));
            const QString lrcPath = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral(".lrc");
            QFile f(lrcPath);
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                const QString raw = QString::fromUtf8(f.readAll());
                auto bundle = buildBundle(raw, {}, {}, {}, {}, false);
                callback(bundle, {});
                return;
            }
        }
        callback(LyricBundle{}, {});
        return;
    }

    const QString cacheKey = song.trackKey().tagQ();
    if (m_lyricsCache) {
        if (auto cached = m_lyricsCache->get(cacheKey)) {
            LyricBundle bundle;
            if (src == MusicSource::QqMusic) {
                if (!cached->yrc.isEmpty()) {
                    bundle = buildQrcBundle(cached->yrc, cached->tlyric, cached->romalrc);
                } else {
                    bundle = buildBundle(cached->lrc, cached->tlyric, cached->romalrc, {}, {}, false);
                }
            } else {
                const QString ttml = m_ttmlEnabled ? cached->ttml : QString{};
                bundle = buildBundle(cached->lrc, cached->tlyric, cached->romalrc,
                                     cached->yrc, ttml, m_ttmlFirst);
            }
            if (!bundle.empty()) {
                callback(bundle, {});
                return;
            }
        }
    }

    QPointer<ProviderManager> self(this);
    if (src == MusicSource::Netease && m_netease) {
        m_netease->fetchLyricsRaw(
            song.id, m_ttmlEnabled, m_ttmlFirst,
            [self, cacheKey, callback = std::move(callback)](const NeteaseClient::RawLyricsResult& raw) {
                if (!self) return;
                if (raw.authoritative && self->m_lyricsCache) {
                    LyricsCache::Entry entry;
                    entry.lrc = raw.rawLrc;
                    entry.tlyric = raw.rawTlyric;
                    entry.romalrc = raw.rawRomalrc;
                    entry.yrc = raw.rawYrc;
                    entry.ttml = raw.rawTtml;
                    entry.hasTtml = !raw.rawTtml.trimmed().isEmpty();
                    entry.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    entry.ttmlAtMs = entry.hasTtml ? entry.timestampMs : 0;
                    self->m_lyricsCache->put(cacheKey, entry);
                    self->m_lyricsCache->save();
                }
                callback(raw.bundle, raw.error);
            });
    } else if (src == MusicSource::QqMusic && m_qq) {
        m_qq->fetchLyricsRaw(
            song,
            [self, cacheKey, callback = std::move(callback)](const QqClient::RawLyricsResult& raw) {
                if (!self) return;
                if (raw.authoritative && self->m_lyricsCache) {
                    LyricsCache::Entry entry;
                    if (raw.isQrc) {
                        entry.yrc = raw.rawLyric;
                    } else {
                        entry.lrc = raw.rawLyric;
                    }
                    entry.tlyric = raw.rawTrans;
                    entry.romalrc = raw.rawRoma;
                    entry.timestampMs = QDateTime::currentMSecsSinceEpoch();
                    self->m_lyricsCache->put(cacheKey, entry);
                    self->m_lyricsCache->save();
                }
                callback(raw.bundle, raw.error);
            });
    } else if (src == MusicSource::Bilibili && m_bili) {
        m_bili->fetchLyrics(
            song,
            [self, callback = std::move(callback)](const std::optional<LyricBundle>& bundle, const QString& err) {
                if (!self) return;
                callback(bundle.value_or(LyricBundle{}), err);
            });
    } else {
        callback(LyricBundle{}, {});
    }
}

void ProviderManager::fetchHomeFeed(HomeCallback callback) {
    if (!callback) return;
    if (!m_netease) {
        HomeFeed feed;
        feed.degraded = true;
        feed.errorMessage = QStringLiteral("网易云服务未初始化");
        callback(feed);
        return;
    }
    m_netease->fetchHomeFeed(m_neteaseSessionValid, std::move(callback));
}

void ProviderManager::fetchPersonalFm(SongsCallback callback) {
    if (!callback) return;
    if (m_netease) {
        m_netease->fetchPersonalFm(std::move(callback));
    } else {
        callback({}, QStringLiteral("当前音源不支持私人 FM"));
    }
}

void ProviderManager::fetchSimilarSongs(const SongItem& song, SongsCallback callback) {
    if (!callback) return;
    if (song.resolvedSource() == MusicSource::Netease && m_netease) {
        m_netease->fetchSimilarSongs(song.id, std::move(callback));
    } else if (m_netease) {
        m_netease->fetchPersonalFm(std::move(callback));
    } else {
        callback({}, {});
    }
}

void ProviderManager::fetchPlaylistDetail(MusicSource source,
                                          const QString& id,
                                          int64_t dirId,
                                          PlaylistDetailCallback callback) {
    if (!callback) return;
    bool ok = false;
    const int64_t numId = id.toLongLong(&ok);
    if (source == MusicSource::Netease && m_netease && ok) {
        m_netease->fetchPlaylistDetail(numId, std::move(callback));
    } else if (source == MusicSource::QqMusic && m_qq) {
        m_qq->fetchPlaylistDetail(ok ? numId : 0, dirId, std::move(callback));
    } else {
        callback(std::nullopt, {}, QStringLiteral("暂不支持打开此歌单来源"));
    }
}

void ProviderManager::fetchAlbumDetail(MusicSource source,
                                       int64_t id,
                                       const QString& mid,
                                       AlbumDetailCallback callback) {
    if (!callback) return;
    if (source == MusicSource::Netease && m_netease) {
        m_netease->fetchAlbumDetail(id, std::move(callback));
    } else if (source == MusicSource::QqMusic && m_qq) {
        m_qq->fetchAlbumDetail(mid, std::move(callback));
    } else {
        callback(std::nullopt, QStringLiteral("暂不支持此专辑来源"));
    }
}

void ProviderManager::fetchArtistDetail(MusicSource source,
                                        int64_t id,
                                        const QString& mid,
                                        ArtistDetailCallback callback) {
    if (!callback) return;
    if (source == MusicSource::Netease && m_netease) {
        m_netease->fetchArtistDetail(id, std::move(callback));
    } else if (source == MusicSource::QqMusic && m_qq) {
        m_qq->fetchArtistDetail(mid, std::move(callback));
    } else {
        callback(std::nullopt, QStringLiteral("暂不支持此歌手来源"));
    }
}

void ProviderManager::fetchUserPlaylists(MusicSource source,
                                         int64_t ncmUid,
                                         PlaylistsCallback callback) {
    if (!callback) return;
    if (source == MusicSource::Netease && m_netease && ncmUid > 0) {
        m_netease->fetchUserPlaylists(ncmUid, std::move(callback));
    } else if (source == MusicSource::QqMusic && m_qq) {
        m_qq->fetchUserPlaylists(std::move(callback));
    } else {
        callback({}, {});
    }
}

} // namespace arris
