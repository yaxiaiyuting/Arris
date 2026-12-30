#pragma once

#include "Models.hpp"

#include <QString>

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

namespace arris {

// ---------------------------------------------------------------------------
// LRC Parser
// ---------------------------------------------------------------------------
class LrcParser {
public:
    /// Parses LRC text:
    /// - Expands multiple leading timestamps on the same line ([mm:ss.ff][mm:ss.fff]text)
    /// - Accepts >=2 digit minutes (including >99)
    /// - 2-digit fractional seconds * 10, 3-digit * 1
    /// - Preserves brackets inside body text; trims body; skips empty and metadata lines
    /// - Stable-sorts by timeMs only if input timestamps were out of order
    static std::vector<LrcLine> parse(const QString& lrcText);
};

// ---------------------------------------------------------------------------
// YRC Parser (NetEase word-by-word format)
// ---------------------------------------------------------------------------
class YrcParser {
public:
    /// Parses YRC lines `[startMs,durMs]body` with `(wordStartMs,wordDurMs,0)word`.
    /// Word text extends to the next '(' (even if not a timing tuple) or end of line.
    /// Computes UTF-16 QString code-unit charStart/charEndExclusive offsets on trimmed line text.
    static std::vector<LrcLine> parse(const QString& yrcText);
};

// ---------------------------------------------------------------------------
// YRC Aligner (attaches word timing onto LRC lines without mutating LRC text/times)
// ---------------------------------------------------------------------------
class YrcAligner {
public:
    static constexpr int64_t MAX_LINE_DRIFT_MS = 2000;
    static constexpr double MIN_ALIGN_RATIO = 0.8;

    struct LinePair {
        size_t lrcIndex = 0;
        size_t yrcIndex = 0;

        bool operator==(const LinePair& o) const noexcept {
            return lrcIndex == o.lrcIndex && yrcIndex == o.yrcIndex;
        }
    };

    /// Strips all whitespace characters (including fullwidth spaces).
    static QString normalize(const QString& text);

    /// Index-order pairs (i, i).
    static std::vector<LinePair> indexPairs(size_t size);

    /// Longest-common-subsequence pairs on whitespace-stripped line text.
    static std::vector<LinePair> lcsPairs(const std::vector<QString>& lrcTexts,
                                          const std::vector<QString>& yrcTexts);

    /// Drops pairs whose timestamp drift exceeds maxDriftMs.
    static std::vector<LinePair> filterByDrift(const std::vector<LinePair>& pairs,
                                               const std::vector<int64_t>& lrcTimes,
                                               const std::vector<int64_t>& yrcStarts,
                                               int64_t maxDriftMs = MAX_LINE_DRIFT_MS);

    /// Attaches YRC word timings to LRC lines.
    /// NEVER mutates/adds/removes LRC lines or changes line.text or line.timeMs.
    /// Picks better of `index` vs DP `lcs` (tie prefers `index`).
    /// Aborts word timing for a line if any non-empty word fails monotonic UTF-16 match.
    static std::vector<LrcLine> attachWords(const std::vector<LrcLine>& lrcLines,
                                            const std::vector<LrcLine>& yrcLines);

    /// Convenience overload that parses raw YRC text first.
    static std::vector<LrcLine> attachWords(const std::vector<LrcLine>& lrcLines,
                                            const QString& yrcText);
};

// ---------------------------------------------------------------------------
// QRC Parser (QQ Music word-by-word XML or plain LyricContent)
// ---------------------------------------------------------------------------
class QrcParser {
public:
    /// Extracts and XML-unescapes the `LyricContent="..."` attribute from QRC XML.
    static std::optional<QString> extractContent(const QString& xml);

    /// Single-pass XML entity unescape supporting &lt; &gt; &quot; &apos; &#dec; &#xhex; and &amp;
    /// without double-decoding (equivalent to replacing &amp; last).
    static QString unescapeXml(const QString& text);

    /// Parses QRC XML (extracting LyricContent) or plain QRC content text.
    /// Word text precedes `(wordStartMs,wordDurMs)`. Preserves original line order.
    /// Trims outer whitespace and shifts UTF-16 offsets so lineText[charStart..charEndExclusive] == word.text.
    static std::vector<LrcLine> parse(const QString& xmlOrPlain);

    /// Parses already-extracted plain QRC LyricContent text.
    static std::vector<LrcLine> parseContent(const QString& content);
};

// ---------------------------------------------------------------------------
// QQ Lyric Alignment & Translation Filtering
// ---------------------------------------------------------------------------
class QqLyricAlignment {
public:
    /// Binary-searches nearest main line timestamp (ties favor earlier main line),
    /// keeps smallest |delta| per main slot within toleranceMs, re-stamps to main.timeMs.
    static std::vector<LrcLine> alignToMain(const std::vector<LrcLine>& mainLines,
                                            const std::vector<LrcLine>& subLines,
                                            int64_t toleranceMs = 1500);

    /// Returns true if text contains only '/' and whitespace characters (or is empty).
    static bool isSlashOnlyLine(const QString& text);

    /// Drops lines consisting only of '/' and whitespace.
    static std::vector<LrcLine> filterQqTransLines(const std::vector<LrcLine>& lines);
};

// ---------------------------------------------------------------------------
// TTML Parser (AMLL word-by-word TTML via QXmlStreamReader)
// ---------------------------------------------------------------------------
class TtmlParser {
public:
    static constexpr qsizetype MAX_INPUT_CHARS = 4 * 1024 * 1024;
    static constexpr size_t MAX_ELEMENTS = 100000;
    static constexpr int MAX_DEPTH = 24;
    static constexpr int DEFAULT_FRAME_RATE = 30;

    /// Parses AMLL TTML XML using QXmlStreamReader.
    /// Extracts <amll:meta>, <p begin end>, leaf <span> words, ttm:role="x-translation"/"x-roman".
    /// Supports MM:SS.fff, HH:MM:SS.fff, offset suffixes h/m/s/ms/f, frameRate (default 30), bare seconds.
    /// Enforces safety caps (4 MiB, 100k elements, depth 24) and rejects truncated/unclosed XML.
    static std::optional<LyricBundle> parse(const QString& xml);

    /// Returns true if at least one line has non-empty word timing.
    static bool hasWordLevel(const LyricBundle& bundle) noexcept;
};

// ---------------------------------------------------------------------------
// Lyric Track Merge (exact timeMs match + LCS fallback alignment)
// ---------------------------------------------------------------------------
class LyricTrackMerge {
public:
    enum class TrackSource : uint8_t { None, Primary, Fallback, Mixed };

    struct MergedTrack {
        std::vector<LrcLine> lines;
        TrackSource source = TrackSource::None;
    };

    /// Prefers primarySubs matching main's exact timeMs; fills remaining gaps by
    /// LCS-aligning main with fallbackMain and re-stamping matched fallbackSubs to main.timeMs.
    static MergedTrack mergeSubtitles(const std::vector<LrcLine>& main,
                                      const std::vector<LrcLine>& primarySubs,
                                      const std::vector<LrcLine>& fallbackMain,
                                      const std::vector<LrcLine>& fallbackSubs);
};

// ---------------------------------------------------------------------------
// Lyric Clock (binary search & bounded extrapolation)
// ---------------------------------------------------------------------------
class LyricClock {
public:
    static constexpr int64_t MAX_WORD_LEAD_MS = 2000;
    static constexpr int64_t MAX_EXTRAPOLATE_MS = 750;

    /// Computes monotonic line start timestamps, optionally pulling back to the earliest
    /// positive-duration word start within MAX_WORD_LEAD_MS.
    static std::vector<int64_t> lineStarts(const std::vector<LrcLine>& lines,
                                           bool useWordTiming = true);

    /// Upper-bound binary search returning largest index with starts[idx] <= posMs,
    /// or -1 if starts is empty or posMs < starts[0].
    static int currentLineIndex(int64_t posMs, const std::vector<int64_t>& starts) noexcept;

    /// Extrapolates playback position with elapsedMs clamped to [0, 750].
    static int64_t extrapolate(int64_t posMs, int64_t elapsedMs, double speed = 1.0) noexcept;

    /// Returns the first timestamp strictly greater than posMs in a sorted table.
    static std::optional<int64_t> nextBoundaryAfter(const std::vector<int64_t>& boundaries,
                                                    int64_t posMs) noexcept;
};

// ---------------------------------------------------------------------------
// Karaoke Timeline (intro cues, inter-line instrumental breaks, 3-2-1 countdown)
// ---------------------------------------------------------------------------
class KaraokeTimeline {
public:
    static constexpr int64_t INTRO_MS = 3000;
    static constexpr int64_t BREAK_MS = 5000;
    static constexpr int64_t COUNTDOWN_WINDOW_MS = 3000;

    struct BreakSpan {
        int nextLineIndex = 0;
        int64_t startMs = 0;
        int64_t endMs = 0;
        bool isIntro = false;
    };

    /// Finds intro cue (if firstStart >= 3000ms) and inter-line instrumental breaks
    /// (where known phrase end leaves gap >= 5000ms before the next line).
    static std::vector<BreakSpan> findBreaks(const std::vector<LrcLine>& lines,
                                             const std::vector<LrcLine>& translations = {},
                                             bool useWordTiming = true);

    /// Returns countdown integer 3, 2, or 1 when remaining time to nextStartMs is in [1, 3000]ms;
    /// returns 0 otherwise.
    static int countdownAt(int64_t posMs, int64_t nextStartMs) noexcept;
};

// ---------------------------------------------------------------------------
// Lyrics Cache (200-entry LRU JSON file with atomic QSaveFile persistence & 7-day TTML TTL)
// ---------------------------------------------------------------------------
class LyricsCache {
public:
    static constexpr size_t MAX_ENTRIES = 200;
    static constexpr int64_t TTML_TTL_MS = 7LL * 24 * 60 * 60 * 1000;
    static constexpr int64_t MAX_CACHE_FILE_BYTES = 16LL * 1024 * 1024;

    struct Entry {
        QString lrc;
        QString tlyric;
        QString romalrc;
        QString yrc;
        QString ttml;
        bool hasTtml = false;
        int64_t timestampMs = 0;
        int64_t ttmlAtMs = 0;
    };

    /// Constructs cache backed by `filePath`, or `lyrics_cache.json` in the app cache.
    explicit LyricsCache(QString filePath = {});

    static QString defaultFilePath();
    static bool isTtmlFresh(int64_t ttmlAtMs, int64_t nowMs, int64_t ttlMs = TTML_TTL_MS) noexcept;

    QString filePath() const;
    size_t size() const;

    bool load();
    bool save() const;
    void clear();

    /// Returns cached formal entry and updates LRU recency. Returns nullopt if absent.
    std::optional<Entry> get(const QString& key);

    /// Inserts or updates a formal entry (preserving staged/existing TTML if caller omits it),
    /// evicts LRU entries beyond MAX_ENTRIES.
    void put(const QString& key, const Entry& entry);

    /// Returns TTML only if present, non-blank, and within TTML_TTL_MS.
    std::optional<QString> getTtml(const QString& key, int64_t nowMs = -1);

    /// Returns TTML ignoring TTL (offline fallback).
    std::optional<QString> getTtmlStale(const QString& key);

    /// Stores non-blank TTML with timestamp nowMs (defaults to current epoch ms).
    /// If no formal entry exists yet, stages under "ttml:<key>" so an empty LRC entry is not fabricated.
    void putTtml(const QString& key, const QString& ttml, int64_t nowMs = -1);

private:
    struct StoredEntry {
        Entry data;
        uint64_t accessSeq = 0;
    };

    static QString stagedTtmlKey(const QString& key);
    void evictIfNeededLocked();
    void evictStagedIfNeededLocked();
    bool saveLocked() const;

    QString filePath_;
    mutable std::mutex mutex_;
    std::unordered_map<QString, StoredEntry> entries_;
    std::unordered_map<QString, StoredEntry> stagedTtml_;
    uint64_t nextSeq_ = 1;
};

// ---------------------------------------------------------------------------
// Bundle Builder
// ---------------------------------------------------------------------------
/// Combines raw LRC, tlyric, romalrc, YRC, and TTML into a unified LyricBundle.
/// When `ttmlFirst` is true and TTML parses with word timing (or when LRC is empty),
/// TTML becomes the primary line track and subtitle tracks are merged via LyricTrackMerge.
LyricBundle buildBundle(const QString& rawLrc,
                        const QString& rawTlyric = {},
                        const QString& rawRomalrc = {},
                        const QString& rawYrc = {},
                        const QString& rawTtml = {},
                        bool ttmlFirst = true);

/// Combines raw QRC (XML or plain) with optional QQ translation/roman LRC tracks,
/// filtering slash-only translation junk and aligning subtitles to the QRC main timeline.
LyricBundle buildQrcBundle(const QString& rawQrc,
                           const QString& rawTlyric = {},
                           const QString& rawRomalrc = {},
                           int64_t alignToleranceMs = 1500);

} // namespace arris
