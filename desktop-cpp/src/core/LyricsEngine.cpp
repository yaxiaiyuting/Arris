#include "LyricsEngine.hpp"
#include "core/SettingsStore.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <unordered_set>

namespace arris {
namespace {

constexpr double kTtmlMaxMs = 1.0E12;
constexpr int64_t kMaxTimestampMs = 10'000'000'000LL; // ~115 days, avoids int64 overflow
constexpr size_t kMaxLcsCells = 2'000'000;

QString stripBom(const QString& text) {
    if (!text.isEmpty() && text.at(0) == QChar(0xFEFF)) {
        return text.mid(1);
    }
    return text;
}

QString sanitizeInlineWhitespace(const QString& text) {
    QString out;
    out.reserve(text.size());
    for (QChar ch : text) {
        if (ch == QChar(0x00A0) || ch == QLatin1Char('\r') ||
            ch == QLatin1Char('\n') || ch == QLatin1Char('\t')) {
            out += QLatin1Char(' ');
        } else {
            out += ch;
        }
    }
    return out;
}

QString localXmlName(QStringView raw) {
    const QStringView trimmed = raw.trimmed();
    const qsizetype colon = trimmed.lastIndexOf(QLatin1Char(':'));
    return (colon >= 0 ? trimmed.mid(colon + 1) : trimmed).toString();
}

bool isBlank(const QString& s) {
    for (const QChar ch : s) {
        if (!ch.isSpace()) return false;
    }
    return true;
}

std::optional<std::pair<qsizetype, qsizetype>> trimmedBounds(const QString& s) {
    qsizetype first = -1;
    const qsizetype n = s.size();
    for (qsizetype i = 0; i < n; ++i) {
        if (!s.at(i).isSpace()) {
            first = i;
            break;
        }
    }
    if (first < 0) return std::nullopt;
    qsizetype last = first;
    for (qsizetype i = n - 1; i >= first; --i) {
        if (!s.at(i).isSpace()) {
            last = i;
            break;
        }
    }
    return std::make_pair(first, last + 1);
}

int64_t nowEpochMs() noexcept {
    return QDateTime::currentMSecsSinceEpoch();
}

// ---------------------------------------------------------------------------
// TTML helpers
// ---------------------------------------------------------------------------
struct TtmlNode {
    QString name; // localName
    std::vector<std::pair<QString, QString>> attrs; // rawName -> value
    struct Child {
        bool isElement = false;
        QString text;
        std::unique_ptr<TtmlNode> element;
    };
    std::vector<Child> children;

    std::optional<QString> attr(QStringView local) const {
        for (const auto& [raw, value] : attrs) {
            if (raw == u"xmlns" || raw.startsWith(u"xmlns:")) continue;
            if (raw == local) return value;
            if (raw.size() > local.size() && raw.endsWith(local) &&
                raw.at(raw.size() - local.size() - 1) == QLatin1Char(':')) {
                return value;
            }
        }
        return std::nullopt;
    }

    bool hasElementChild() const noexcept {
        for (const auto& c : children) {
            if (c.isElement) return true;
        }
        return false;
    }
};

std::optional<int64_t> secondsToMs(double seconds) noexcept {
    if (std::isnan(seconds) || seconds < 0.0) return std::nullopt;
    const double ms = seconds * 1000.0;
    if (ms > kTtmlMaxMs) return std::nullopt;
    return static_cast<int64_t>(std::llround(ms));
}

std::optional<int64_t> parseTtmlTime(const QString& raw, int frameRate) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return std::nullopt;

    if (s.contains(QLatin1Char(':'))) {
        const QStringList parts = s.split(QLatin1Char(':'));
        if (parts.size() < 2 || parts.size() > 3) return std::nullopt;
        double seconds = 0.0;
        for (QString part : parts) {
            part.replace(QLatin1Char(','), QLatin1Char('.'));
            bool ok = false;
            const double val = part.toDouble(&ok);
            if (!ok || val < 0.0 || std::isnan(val)) return std::nullopt;
            seconds = seconds * 60.0 + val;
            if (seconds * 1000.0 > kTtmlMaxMs) return std::nullopt;
        }
        return secondsToMs(seconds);
    }

    qsizetype metricFrom = -1;
    for (qsizetype i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (!c.isDigit() && c != QLatin1Char('.')) {
            metricFrom = i;
            break;
        }
    }
    if (metricFrom < 0) {
        bool ok = false;
        const double seconds = s.toDouble(&ok);
        return ok ? secondsToMs(seconds) : std::nullopt;
    }
    if (metricFrom == 0) {
        return std::nullopt;
    }

    bool ok = false;
    const double number = s.left(metricFrom).toDouble(&ok);
    if (!ok || number < 0.0 || std::isnan(number)) return std::nullopt;
    const QString unit = s.mid(metricFrom);
    double seconds = 0.0;
    if (unit == u"h") {
        seconds = number * 3600.0;
    } else if (unit == u"m") {
        seconds = number * 60.0;
    } else if (unit == u"s") {
        seconds = number;
    } else if (unit == u"ms") {
        seconds = number / 1000.0;
    } else if (unit == u"f") {
        seconds = number / static_cast<double>(frameRate);
    } else {
        return std::nullopt;
    }
    return secondsToMs(seconds);
}

void collectTtmlText(const TtmlNode& node, QString& out, int depth) {
    if (depth > TtmlParser::MAX_DEPTH) return;
    for (const auto& c : node.children) {
        if (c.isElement) {
            if (c.element->name == u"br") {
                if (!out.isEmpty() && !out.endsWith(QLatin1Char(' '))) {
                    out += QLatin1Char(' ');
                }
            } else {
                collectTtmlText(*c.element, out, depth + 1);
            }
        } else {
            out += sanitizeInlineWhitespace(c.text);
        }
    }
}

void collectTtmlBgInfo(const TtmlNode& bgNode,
                       int depth,
                       bool& hasVocalText,
                       std::vector<std::pair<QString, QString>>& bgRoleTexts) {
    if (depth > TtmlParser::MAX_DEPTH) return;
    for (const auto& child : bgNode.children) {
        if (!child.isElement) {
            if (!isBlank(child.text)) {
                hasVocalText = true;
            }
            continue;
        }
        const TtmlNode& el = *child.element;
        const auto role = el.attr(u"role");
        if (role && (*role == u"x-translation" || *role == u"x-roman")) {
            QString roleText;
            collectTtmlText(el, roleText, 0);
            roleText = roleText.trimmed();
            if (!roleText.isEmpty()) {
                bgRoleTexts.emplace_back(*role, std::move(roleText));
            }
            continue;
        }
        if (el.name == u"br") continue;
        collectTtmlBgInfo(el, depth + 1, hasVocalText, bgRoleTexts);
    }
}

struct TtmlWordDraft {
    int64_t startMs = 0;
    std::optional<int64_t> endMs;
    qsizetype charStart = 0;
    qsizetype charEndExclusive = 0;
};

int64_t ttmlWordDuration(const TtmlWordDraft& d,
                         const TtmlWordDraft* next,
                         std::optional<int64_t> lineEnd) noexcept {
    if (d.endMs && *d.endMs > d.startMs) return *d.endMs - d.startMs;
    if (next && next->startMs > d.startMs) return next->startMs - d.startMs;
    if (lineEnd && *lineEnd > d.startMs) return *lineEnd - d.startMs;
    return 0;
}

void walkTtmlParagraph(const TtmlNode& parent,
                       int depth,
                       int64_t lineBegin,
                       int frameRate,
                       QString& textBuilder,
                       std::vector<TtmlWordDraft>& drafts,
                       std::vector<std::pair<QString, QString>>& roleTexts,
                       std::vector<std::pair<QString, QString>>& fallbackRoleTexts) {
    for (const auto& child : parent.children) {
        if (!child.isElement) {
            if (isBlank(child.text)) {
                // Ignore pretty-printed indentation newlines between <span> elements,
                // while preserving genuine inline word spaces (e.g. "Hello</span> <span>world").
                if (child.text.contains(QLatin1Char('\n')) || child.text.contains(QLatin1Char('\r'))) {
                    continue;
                }
                if (!textBuilder.isEmpty() && !textBuilder.endsWith(QLatin1Char(' '))) {
                    textBuilder += QLatin1Char(' ');
                }
            } else {
                textBuilder += sanitizeInlineWhitespace(child.text);
            }
            continue;
        }
        const TtmlNode& el = *child.element;
        if (el.name == u"br") {
            if (!textBuilder.isEmpty() && !textBuilder.endsWith(QLatin1Char(' '))) {
                textBuilder += QLatin1Char(' ');
            }
            continue;
        }

        const auto role = el.attr(u"role");
        if (role && (*role == u"x-translation" || *role == u"x-roman")) {
            QString roleText;
            collectTtmlText(el, roleText, 0);
            roleText = roleText.trimmed();
            if (!roleText.isEmpty()) {
                roleTexts.emplace_back(*role, std::move(roleText));
            }
            continue;
        }
        if (role && *role == u"x-bg") {
            bool bgHasVocalText = false;
            std::vector<std::pair<QString, QString>> bgRoles;
            collectTtmlBgInfo(el, depth + 1, bgHasVocalText, bgRoles);
            // Only keep role spans from wrapper-only x-bg nodes (no backing vocal text)
            // so backing vocals never corrupt main line text or main translations.
            if (!bgHasVocalText) {
                for (auto& br : bgRoles) {
                    fallbackRoleTexts.push_back(std::move(br));
                }
            }
            continue;
        }

        if (depth >= TtmlParser::MAX_DEPTH) continue;

        if (el.hasElementChild()) {
            walkTtmlParagraph(el, depth + 1, lineBegin, frameRate, textBuilder, drafts, roleTexts, fallbackRoleTexts);
            continue;
        }

        const qsizetype entry = textBuilder.size();
        bool hasNonSpace = false;
        for (const auto& leafChild : el.children) {
            if (leafChild.isElement) continue;
            const QString clean = sanitizeInlineWhitespace(leafChild.text);
            textBuilder += clean;
            if (!hasNonSpace && !isBlank(clean)) {
                hasNonSpace = true;
            }
        }
        if (!hasNonSpace) continue;

        const auto beginAttr = el.attr(u"begin");
        int64_t startMs = 0;
        if (!beginAttr) {
            startMs = (!drafts.empty() && drafts.back().endMs) ? *drafts.back().endMs : lineBegin;
        } else {
            const auto parsed = parseTtmlTime(*beginAttr, frameRate);
            if (!parsed) continue;
            startMs = *parsed;
        }
        std::optional<int64_t> endMs;
        if (const auto endAttr = el.attr(u"end")) {
            endMs = parseTtmlTime(*endAttr, frameRate);
        }
        drafts.push_back(TtmlWordDraft{startMs, endMs, entry, textBuilder.size()});
    }
}

void applyTtmlMeta(const TtmlNode& el, TtmlMeta& meta) {
    const auto key = el.attr(u"key");
    const auto valRaw = el.attr(u"value");
    if (!key || !valRaw) return;
    const QString value = valRaw->trimmed();
    if (value.isEmpty()) return;
    const std::string utf8 = value.toStdString();
    if (*key == u"ncmMusicId") {
        meta.ncmMusicId = utf8;
    } else if (*key == u"musicName") {
        meta.musicName = utf8;
    } else if (*key == u"artists") {
        meta.artists = utf8;
    } else if (*key == u"album") {
        meta.album = utf8;
    } else if (*key == u"ttmlAuthorGithubLogin") {
        meta.author = utf8;
    }
}

// ---------------------------------------------------------------------------
// Word range mapping helper for YrcAligner
// ---------------------------------------------------------------------------
std::optional<std::vector<LrcWord>> mapWordRanges(const QString& lrcText,
                                                  const std::vector<LrcWord>& yrcWords) {
    if (yrcWords.empty()) return std::nullopt;
    std::vector<LrcWord> out;
    out.reserve(yrcWords.size());
    qsizetype cursor = 0;
    for (const auto& w : yrcWords) {
        const QString t = QString::fromStdString(w.text).trimmed();
        if (t.isEmpty()) continue;
        const qsizetype idx = lrcText.indexOf(t, cursor);
        if (idx < 0) return std::nullopt;
        LrcWord mapped;
        mapped.startMs = w.startMs;
        mapped.durationMs = w.durationMs;
        mapped.text = t.toStdString();
        mapped.charStart = static_cast<int32_t>(idx);
        mapped.charEndExclusive = static_cast<int32_t>(idx + t.size());
        out.push_back(std::move(mapped));
        cursor = idx + t.size();
    }
    if (out.empty()) return std::nullopt;
    return out;
}

std::pair<std::vector<LrcLine>, size_t> applyYrcPairs(const std::vector<LrcLine>& lrcLines,
                                                      const std::vector<LrcLine>& yrcLines,
                                                      const std::vector<YrcAligner::LinePair>& pairs) {
    std::vector<LrcLine> out = lrcLines;
    size_t attached = 0;
    for (const auto& p : pairs) {
        if (p.lrcIndex >= lrcLines.size() || p.yrcIndex >= yrcLines.size()) continue;
        const LrcLine& line = lrcLines[p.lrcIndex];
        const LrcLine& y = yrcLines[p.yrcIndex];
        const QString lineText = QString::fromStdString(line.text);
        auto ranges = mapWordRanges(lineText, y.words);
        if (!ranges) continue;
        out[p.lrcIndex].words = std::move(*ranges);
        if (y.endMs && *y.endMs > y.timeMs) {
            out[p.lrcIndex].endMs = y.endMs;
        }
        ++attached;
    }
    return {std::move(out), attached};
}

std::optional<int64_t> knownLineEnd(const LrcLine& line, int64_t startMs) noexcept {
    int64_t best = (line.endMs && *line.endMs > startMs) ? *line.endMs : startMs;
    for (const auto& w : line.words) {
        const int64_t wEnd = w.startMs + w.durationMs;
        if (wEnd > best) best = wEnd;
    }
    return best > startMs ? std::optional<int64_t>(best) : std::nullopt;
}

} // namespace

// ===========================================================================
// LrcParser
// ===========================================================================
std::vector<LrcLine> LrcParser::parse(const QString& lrcText) {
    static const QRegularExpression kLeadingStamps(
        QStringLiteral(R"(^((?:\[\d+:\d{2}(?:[.:]\d{1,3})?\][ \t]*)+)(.*))"));
    static const QRegularExpression kStamp(
        QStringLiteral(R"(\[(\d+):(\d{2})(?:[.:](\d{1,3}))?\])"));
    static const QRegularExpression kOffsetTag(
        QStringLiteral(R"(^\[offset:[ \t]*([+-]?\d+)[ \t]*\]$)"),
        QRegularExpression::CaseInsensitiveOption);

    const QString cleaned = stripBom(lrcText);
    std::vector<LrcLine> out;
    int64_t offsetMs = 0;
    bool inOrder = true;
    int64_t lastTime = std::numeric_limits<int64_t>::min();

    const QStringList rawLines = cleaned.split(QLatin1Char('\n'));
    for (const QString& raw : rawLines) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;

        if (const QRegularExpressionMatch offMatch = kOffsetTag.match(line); offMatch.hasMatch()) {
            bool okOff = false;
            const int64_t parsedOff = offMatch.captured(1).toLongLong(&okOff);
            if (okOff) {
                offsetMs = std::clamp<int64_t>(parsedOff, -3'600'000LL, 3'600'000LL);
            }
            continue;
        }

        const QRegularExpressionMatch lineMatch = kLeadingStamps.match(line);
        if (!lineMatch.hasMatch()) continue;

        const QString text = lineMatch.captured(2).trimmed();
        if (text.isEmpty()) continue;
        const std::string textUtf8 = text.toStdString();

        const QString prefix = lineMatch.captured(1);
        auto it = kStamp.globalMatch(prefix);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            bool okMin = false, okSec = false;
            const int64_t minutes = m.captured(1).toLongLong(&okMin);
            const int64_t seconds = m.captured(2).toLongLong(&okSec);
            if (!okMin || !okSec || minutes < 0 || minutes > 10'000'000LL || seconds < 0 || seconds > 99) {
                continue;
            }
            int64_t millis = 0;
            const QString fracStr = m.captured(3);
            if (!fracStr.isEmpty()) {
                bool okFrac = false;
                const int64_t frac = fracStr.toLongLong(&okFrac);
                if (!okFrac || frac < 0) continue;
                if (fracStr.size() == 1) millis = frac * 100;
                else if (fracStr.size() == 2) millis = frac * 10;
                else millis = frac;
            }
            const int64_t rawTimeMs = minutes * 60000 + seconds * 1000 + millis;
            if (rawTimeMs < 0 || rawTimeMs > kMaxTimestampMs) continue;
            const int64_t timeMs = std::max<int64_t>(0, rawTimeMs - offsetMs);
            if (timeMs < lastTime) inOrder = false;
            lastTime = timeMs;
            out.push_back(LrcLine{timeMs, textUtf8, {}, std::nullopt});
        }
    }

    if (!inOrder) {
        std::stable_sort(out.begin(), out.end(),
                         [](const LrcLine& a, const LrcLine& b) { return a.timeMs < b.timeMs; });
    }
    return out;
}

// ===========================================================================
// YrcParser
// ===========================================================================
std::vector<LrcLine> YrcParser::parse(const QString& yrcText) {
    static const QRegularExpression kLineRe(QStringLiteral(R"(^\[(\d+),(\d+)\](.*)$)"));
    static const QRegularExpression kWordRe(QStringLiteral(R"(\((\d+),(\d+),(\d+)\))"));

    const QString cleaned = stripBom(yrcText);
    std::vector<LrcLine> out;
    bool inOrder = true;
    int64_t lastTime = std::numeric_limits<int64_t>::min();

    const QStringList rawLines = cleaned.split(QLatin1Char('\n'));
    for (const QString& raw : rawLines) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;

        const QRegularExpressionMatch lm = kLineRe.match(line);
        if (!lm.hasMatch()) continue;

        bool okStart = false, okDur = false;
        const int64_t lineStart = lm.captured(1).toLongLong(&okStart);
        const int64_t lineDuration = lm.captured(2).toLongLong(&okDur);
        if (!okStart || lineStart < 0 || lineStart > kMaxTimestampMs) continue;
        const int64_t dur = (okDur && lineDuration > 0 && lineDuration <= kMaxTimestampMs) ? lineDuration : 0;

        const QString body = lm.captured(3);
        struct RawWord {
            int64_t startMs = 0;
            int64_t durationMs = 0;
            QString text;
        };
        std::vector<RawWord> raws;
        QString joined;

        auto it = kWordRe.globalMatch(body);
        while (it.hasNext()) {
            const QRegularExpressionMatch wm = it.next();
            bool okWs = false, okWd = false;
            const int64_t ws = wm.captured(1).toLongLong(&okWs);
            const int64_t wd = wm.captured(2).toLongLong(&okWd);
            const int64_t safeWs = (okWs && ws >= 0 && ws <= kMaxTimestampMs) ? ws : lineStart;
            const int64_t safeWd = (okWd && wd >= 0 && wd <= kMaxTimestampMs) ? wd : 0;
            const qsizetype from = wm.capturedEnd();
            const qsizetype nextParen = body.indexOf(QLatin1Char('('), from);
            const qsizetype to = (nextParen >= 0) ? nextParen : body.size();
            const QString wordText = body.mid(from, to - from);
            joined += wordText;
            raws.push_back(RawWord{safeWs, safeWd, wordText});
        }

        const auto bounds = trimmedBounds(joined);
        if (!bounds) continue;
        const qsizetype leading = bounds->first;
        const qsizetype trailingEnd = bounds->second;
        const QString trimmedText = joined.mid(leading, trailingEnd - leading);
        const qsizetype trimmedLen = trimmedText.size();

        std::vector<LrcWord> words;
        words.reserve(raws.size());
        qsizetype charCursor = 0;
        for (const auto& rw : raws) {
            const qsizetype rawStart = charCursor;
            charCursor += rw.text.size();
            const qsizetype s = std::clamp<qsizetype>(rawStart - leading, 0, trimmedLen);
            const qsizetype e = std::clamp<qsizetype>(charCursor - leading, 0, trimmedLen);
            if (e <= s) continue;
            LrcWord lw;
            lw.startMs = rw.startMs;
            lw.durationMs = rw.durationMs;
            lw.text = trimmedText.mid(s, e - s).toStdString();
            lw.charStart = static_cast<int32_t>(s);
            lw.charEndExclusive = static_cast<int32_t>(e);
            words.push_back(std::move(lw));
        }

        LrcLine entry;
        entry.timeMs = lineStart;
        entry.text = trimmedText.toStdString();
        entry.words = std::move(words);
        if (dur > 0) {
            entry.endMs = lineStart + dur;
        }
        if (entry.timeMs < lastTime) inOrder = false;
        lastTime = entry.timeMs;
        out.push_back(std::move(entry));
    }

    if (!inOrder) {
        std::stable_sort(out.begin(), out.end(),
                         [](const LrcLine& a, const LrcLine& b) { return a.timeMs < b.timeMs; });
    }
    return out;
}

// ===========================================================================
// YrcAligner
// ===========================================================================
QString YrcAligner::normalize(const QString& text) {
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text) {
        if (!ch.isSpace()) {
            out += ch;
        }
    }
    return out;
}

std::vector<YrcAligner::LinePair> YrcAligner::indexPairs(size_t size) {
    std::vector<LinePair> pairs;
    pairs.reserve(size);
    for (size_t i = 0; i < size; ++i) {
        pairs.push_back(LinePair{i, i});
    }
    return pairs;
}

std::vector<YrcAligner::LinePair> YrcAligner::lcsPairs(const std::vector<QString>& lrcTexts,
                                                       const std::vector<QString>& yrcTexts) {
    const size_t n = lrcTexts.size();
    const size_t m = yrcTexts.size();
    if (n == 0 || m == 0) return {};

    std::vector<QString> a;
    std::vector<QString> b;
    a.reserve(n);
    b.reserve(m);
    for (const auto& s : lrcTexts) a.push_back(normalize(s));
    for (const auto& s : yrcTexts) b.push_back(normalize(s));

    if (n == m) {
        if (a == b) return indexPairs(n);
    } else {
        // Fast path when shorter track is a complete subsequence of longer track.
        const bool lrcIsShorter = n < m;
        const auto& shorter = lrcIsShorter ? a : b;
        const auto& longer = lrcIsShorter ? b : a;
        std::vector<size_t> positions(shorter.size());
        size_t matched = 0;
        for (size_t idx = 0; idx < longer.size(); ++idx) {
            if (longer[idx] != shorter[matched]) continue;
            positions[matched++] = idx;
            if (matched == shorter.size()) {
                std::vector<LinePair> out;
                out.reserve(matched);
                for (size_t i = 0; i < matched; ++i) {
                    out.push_back(lrcIsShorter ? LinePair{i, positions[i]} : LinePair{positions[i], i});
                }
                return out;
            }
        }
    }

    // Cap DP table at 2,000,000 cells to prevent OOM on huge lyrics;
    // fall back to fast hash-indexed monotone window alignment.
    if (m > kMaxLcsCells / n) {
        std::unordered_map<QString, std::vector<size_t>> positionsInB;
        positionsInB.reserve(m * 2);
        for (size_t j = 0; j < m; ++j) {
            positionsInB[b[j]].push_back(j);
        }
        std::vector<LinePair> out;
        out.reserve(std::min(n, m));
        size_t jCursor = 0;
        constexpr size_t kWindowRadius = 256;
        for (size_t i = 0; i < n && jCursor < m; ++i) {
            const auto it = positionsInB.find(a[i]);
            if (it == positionsInB.end()) continue;
            const auto& list = it->second;
            const auto posIt = std::lower_bound(list.begin(), list.end(), jCursor);
            if (posIt == list.end()) continue;
            const size_t expectedJ = (i * m) / n;
            const size_t cand = *posIt;
            const size_t dist = (cand >= expectedJ) ? (cand - expectedJ) : (expectedJ - cand);
            if (cand <= jCursor + kWindowRadius || dist <= kWindowRadius) {
                out.push_back(LinePair{i, cand});
                jCursor = cand + 1;
            }
        }
        return out;
    }

    // Flat DP table: dp[i * (m + 1) + j] = LCS length of a[i..] and b[j..].
    const size_t cols = m + 1;
    std::vector<uint32_t> dp((n + 1) * cols, 0);
    for (size_t i = n; i-- > 0;) {
        for (size_t j = m; j-- > 0;) {
            if (a[i] == b[j]) {
                dp[i * cols + j] = dp[(i + 1) * cols + (j + 1)] + 1;
            } else {
                dp[i * cols + j] = std::max(dp[(i + 1) * cols + j], dp[i * cols + (j + 1)]);
            }
        }
    }

    std::vector<LinePair> out;
    out.reserve(std::min(n, m));
    size_t i = 0;
    size_t j = 0;
    while (i < n && j < m) {
        if (a[i] == b[j]) {
            out.push_back(LinePair{i, j});
            ++i;
            ++j;
        } else if (dp[(i + 1) * cols + j] >= dp[i * cols + (j + 1)]) {
            ++i;
        } else {
            ++j;
        }
    }
    return out;
}

std::vector<YrcAligner::LinePair> YrcAligner::filterByDrift(const std::vector<LinePair>& pairs,
                                                            const std::vector<int64_t>& lrcTimes,
                                                            const std::vector<int64_t>& yrcStarts,
                                                            int64_t maxDriftMs) {
    if (maxDriftMs < 0) return {};
    const uint64_t maxDiff = static_cast<uint64_t>(maxDriftMs);
    std::vector<LinePair> out;
    out.reserve(pairs.size());
    for (const auto& p : pairs) {
        if (p.lrcIndex >= lrcTimes.size() || p.yrcIndex >= yrcStarts.size()) continue;
        const int64_t lt = lrcTimes[p.lrcIndex];
        const int64_t yt = yrcStarts[p.yrcIndex];
        const uint64_t diff = (yt >= lt)
            ? (static_cast<uint64_t>(yt) - static_cast<uint64_t>(lt))
            : (static_cast<uint64_t>(lt) - static_cast<uint64_t>(yt));
        if (diff <= maxDiff) {
            out.push_back(p);
        }
    }
    return out;
}

std::vector<LrcLine> YrcAligner::attachWords(const std::vector<LrcLine>& lrcLines,
                                             const std::vector<LrcLine>& yrcLines) {
    if (lrcLines.empty() || yrcLines.empty()) return lrcLines;

    std::vector<int64_t> lrcTimes;
    lrcTimes.reserve(lrcLines.size());
    for (const auto& l : lrcLines) lrcTimes.push_back(l.timeMs);

    std::vector<int64_t> yrcTimes;
    yrcTimes.reserve(yrcLines.size());
    for (const auto& y : yrcLines) yrcTimes.push_back(y.timeMs);

    std::vector<LrcLine> best = lrcLines;
    ptrdiff_t bestCount = -1;

    if (yrcLines.size() == lrcLines.size()) {
        const auto filteredIdx = filterByDrift(indexPairs(lrcLines.size()), lrcTimes, yrcTimes, MAX_LINE_DRIFT_MS);
        const size_t threshold = static_cast<size_t>(std::ceil(static_cast<double>(lrcLines.size()) * MIN_ALIGN_RATIO));
        if (filteredIdx.size() >= threshold) {
            auto [merged, count] = applyYrcPairs(lrcLines, yrcLines, filteredIdx);
            best = std::move(merged);
            bestCount = static_cast<ptrdiff_t>(count);
        }
    }

    if (bestCount < static_cast<ptrdiff_t>(lrcLines.size())) {
        std::vector<QString> lrcTexts;
        lrcTexts.reserve(lrcLines.size());
        for (const auto& l : lrcLines) {
            lrcTexts.push_back(QString::fromStdString(l.text));
        }

        std::vector<QString> yrcTexts;
        yrcTexts.reserve(yrcLines.size());
        for (const auto& y : yrcLines) {
            yrcTexts.push_back(QString::fromStdString(y.text));
        }

        const auto lcs = filterByDrift(lcsPairs(lrcTexts, yrcTexts), lrcTimes, yrcTimes, MAX_LINE_DRIFT_MS);
        if (!lcs.empty() && static_cast<ptrdiff_t>(lcs.size()) > bestCount) {
            auto [merged, count] = applyYrcPairs(lrcLines, yrcLines, lcs);
            // Strictly greater keeps `index` on tie.
            if (static_cast<ptrdiff_t>(count) > bestCount) {
                best = std::move(merged);
            }
        }
    }
    return best;
}

std::vector<LrcLine> YrcAligner::attachWords(const std::vector<LrcLine>& lrcLines,
                                             const QString& yrcText) {
    if (lrcLines.empty() || yrcText.isEmpty()) return lrcLines;
    return attachWords(lrcLines, YrcParser::parse(yrcText));
}

// ===========================================================================
// QrcParser
// ===========================================================================
std::optional<QString> QrcParser::extractContent(const QString& xml) {
    const QString cleaned = stripBom(xml);
    if (isBlank(cleaned)) return std::nullopt;
    const QString marker = QStringLiteral("LyricContent=\"");
    const qsizetype start = cleaned.indexOf(marker);
    if (start < 0) return std::nullopt;
    const qsizetype valueStart = start + marker.size();

    // Find the last '"' before the element closing '/>' or '>' so unescaped '"' inside
    // lyric text never truncates the attribute value.
    qsizetype end = -1;
    const qsizetype tagClose = cleaned.indexOf(QLatin1Char('>'), valueStart);
    if (tagClose > valueStart) {
        end = cleaned.lastIndexOf(QLatin1Char('"'), tagClose - 1);
    }
    if (end < valueStart) {
        end = cleaned.indexOf(QLatin1Char('"'), valueStart);
    }
    if (end < valueStart) return std::nullopt;
    return unescapeXml(cleaned.mid(valueStart, end - valueStart));
}

QString QrcParser::unescapeXml(const QString& text) {
    if (!text.contains(QLatin1Char('&'))) return text;

    QString out;
    out.reserve(text.size());
    const qsizetype n = text.size();
    qsizetype i = 0;
    while (i < n) {
        const QChar ch = text.at(i);
        if (ch != QLatin1Char('&')) {
            out += ch;
            ++i;
            continue;
        }
        const qsizetype semi = text.indexOf(QLatin1Char(';'), i + 1);
        if (semi < 0 || (semi - i) > 32) {
            out += ch;
            ++i;
            continue;
        }
        const QStringView entity = QStringView(text).mid(i + 1, semi - i - 1);
        std::optional<QString> decoded;
        if (entity == u"amp") {
            decoded = QStringLiteral("&");
        } else if (entity == u"lt") {
            decoded = QStringLiteral("<");
        } else if (entity == u"gt") {
            decoded = QStringLiteral(">");
        } else if (entity == u"quot") {
            decoded = QStringLiteral("\"");
        } else if (entity == u"apos") {
            decoded = QStringLiteral("'");
        } else if (entity == u"nbsp") {
            decoded = QStringLiteral(" ");
        } else if (entity.startsWith(u"#x") || entity.startsWith(u"#X")) {
            bool ok = false;
            const uint cp = entity.mid(2).toUInt(&ok, 16);
            if (ok && cp > 0 && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF)) {
                const char32_t ucs4 = static_cast<char32_t>(cp);
                decoded = QString::fromUcs4(&ucs4, 1);
            }
        } else if (entity.startsWith(u"#")) {
            bool ok = false;
            const uint cp = entity.mid(1).toUInt(&ok, 10);
            if (ok && cp > 0 && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF)) {
                const char32_t ucs4 = static_cast<char32_t>(cp);
                decoded = QString::fromUcs4(&ucs4, 1);
            }
        }

        if (decoded) {
            out += *decoded;
            i = semi + 1;
        } else {
            out += ch;
            ++i;
        }
    }
    return out;
}

std::vector<LrcLine> QrcParser::parse(const QString& xmlOrPlain) {
    const QString cleaned = stripBom(xmlOrPlain);
    if (isBlank(cleaned)) return {};
    if (cleaned.contains(u"LyricContent=\"")) {
        const auto extracted = extractContent(cleaned);
        if (!extracted) return {};
        return parseContent(*extracted);
    }
    return parseContent(cleaned);
}

std::vector<LrcLine> QrcParser::parseContent(const QString& content) {
    const QString cleaned = stripBom(content);
    if (isBlank(cleaned)) return {};
    static const QRegularExpression kLineRe(QStringLiteral(R"(^\[(\d+),(\d+)\](.*)$)"));
    static const QRegularExpression kWordRe(QStringLiteral(R"(\((\d+),(\d+)\))"));

    std::vector<LrcLine> lines;
    bool inOrder = true;
    int64_t lastTime = std::numeric_limits<int64_t>::min();

    const QStringList rawLines = cleaned.split(QLatin1Char('\n'));
    for (QString raw : rawLines) {
        if (raw.endsWith(QLatin1Char('\r'))) raw.chop(1);
        const QRegularExpressionMatch lm = kLineRe.match(raw.trimmed());
        if (!lm.hasMatch()) continue;

        bool okStart = false, okDur = false;
        const int64_t lineStart = lm.captured(1).toLongLong(&okStart);
        const int64_t lineDuration = lm.captured(2).toLongLong(&okDur);
        if (!okStart || lineStart < 0 || lineStart > kMaxTimestampMs) continue;
        const int64_t dur = (okDur && lineDuration > 0 && lineDuration <= kMaxTimestampMs) ? lineDuration : 0;

        const QString body = lm.captured(3);
        struct RawWord {
            QString text;
            int64_t startMs = 0;
            int64_t durationMs = 0;
            bool timed = true;
        };
        std::vector<RawWord> raws;
        QString joined;
        qsizetype cursor = 0;

        auto it = kWordRe.globalMatch(body);
        while (it.hasNext()) {
            const QRegularExpressionMatch wm = it.next();
            const QString seg = body.mid(cursor, wm.capturedStart() - cursor);
            cursor = wm.capturedEnd();
            if (seg.isEmpty()) continue;
            bool okWs = false, okWd = false;
            const int64_t ws = wm.captured(1).toLongLong(&okWs);
            const int64_t wd = wm.captured(2).toLongLong(&okWd);
            const int64_t safeWs = (okWs && ws >= 0 && ws <= kMaxTimestampMs) ? ws : lineStart;
            const int64_t safeWd = (okWd && wd >= 0 && wd <= kMaxTimestampMs) ? wd : 0;
            joined += seg;
            raws.push_back(RawWord{seg, safeWs, safeWd, true});
        }
        if (cursor < body.size()) {
            const QString tail = body.mid(cursor);
            if (!tail.isEmpty()) {
                joined += tail;
                raws.push_back(RawWord{tail, lineStart, 0, false});
            }
        }
        if (raws.empty()) continue;

        const auto bounds = trimmedBounds(joined);
        if (!bounds) continue;
        const qsizetype leading = bounds->first;
        const qsizetype trailingEnd = bounds->second;
        const QString trimmedText = joined.mid(leading, trailingEnd - leading);
        const qsizetype trimmedLen = trimmedText.size();

        std::vector<LrcWord> words;
        words.reserve(raws.size());
        qsizetype charCursor = 0;
        for (const auto& rw : raws) {
            const qsizetype rawStart = charCursor;
            charCursor += rw.text.size();
            if (!rw.timed) continue;
            const qsizetype s = std::clamp<qsizetype>(rawStart - leading, 0, trimmedLen);
            const qsizetype e = std::clamp<qsizetype>(charCursor - leading, 0, trimmedLen);
            if (e <= s) continue;
            LrcWord lw;
            lw.startMs = rw.startMs;
            lw.durationMs = rw.durationMs;
            lw.text = trimmedText.mid(s, e - s).toStdString();
            lw.charStart = static_cast<int32_t>(s);
            lw.charEndExclusive = static_cast<int32_t>(e);
            words.push_back(std::move(lw));
        }

        LrcLine entry;
        entry.timeMs = lineStart;
        entry.text = trimmedText.toStdString();
        entry.words = std::move(words);
        if (dur > 0) {
            entry.endMs = lineStart + dur;
        }
        if (entry.timeMs < lastTime) inOrder = false;
        lastTime = entry.timeMs;
        lines.push_back(std::move(entry));
    }

    if (!inOrder) {
        std::stable_sort(lines.begin(), lines.end(),
                         [](const LrcLine& a, const LrcLine& b) { return a.timeMs < b.timeMs; });
    }
    return lines;
}

// ===========================================================================
// QqLyricAlignment
// ===========================================================================
std::vector<LrcLine> QqLyricAlignment::alignToMain(const std::vector<LrcLine>& mainLines,
                                                   const std::vector<LrcLine>& subLines,
                                                   int64_t toleranceMs) {
    if (mainLines.empty() || subLines.empty()) return {};

    std::vector<int64_t> times;
    times.reserve(mainLines.size());
    for (const auto& m : mainLines) times.push_back(m.timeMs);
    std::sort(times.begin(), times.end());

    const size_t n = times.size();
    std::vector<std::optional<LrcLine>> matched(n);
    std::vector<int64_t> deltas(n, std::numeric_limits<int64_t>::max());

    for (const auto& line : subLines) {
        const auto it = std::lower_bound(times.begin(), times.end(), line.timeMs);
        const ptrdiff_t next = it - times.begin();
        ptrdiff_t best = next - 1;
        int64_t delta = (best >= 0)
                            ? std::llabs(times[static_cast<size_t>(best)] - line.timeMs)
                            : std::numeric_limits<int64_t>::max();
        if (static_cast<size_t>(next) < n) {
            const int64_t nextDelta = std::llabs(times[static_cast<size_t>(next)] - line.timeMs);
            if (nextDelta < delta) {
                best = next;
                delta = nextDelta;
            }
        }
        if (best >= 0 && delta <= toleranceMs && delta < deltas[static_cast<size_t>(best)]) {
            matched[static_cast<size_t>(best)] = line;
            deltas[static_cast<size_t>(best)] = delta;
        }
    }

    std::vector<LrcLine> out;
    out.reserve(std::min(n, subLines.size()));
    size_t first = 0;
    while (first < n) {
        const int64_t time = times[first];
        size_t last = first;
        while (last + 1 < n && times[last + 1] == time) ++last;

        const auto& firstMatch = matched[first];
        const auto& lastMatch = (last > first) ? matched[last] : std::nullopt;
        auto emitRestamped = [&](const LrcLine& src) {
            LrcLine copy = src;
            copy.timeMs = time;
            out.push_back(std::move(copy));
        };
        if (lastMatch && deltas[last] < deltas[first]) {
            emitRestamped(*lastMatch);
            if (firstMatch) emitRestamped(*firstMatch);
        } else {
            if (firstMatch) emitRestamped(*firstMatch);
            if (lastMatch) emitRestamped(*lastMatch);
        }
        first = last + 1;
    }
    return out;
}

bool QqLyricAlignment::isSlashOnlyLine(const QString& text) {
    for (const QChar ch : text) {
        if (!ch.isSpace() && ch != QLatin1Char('/')) {
            return false;
        }
    }
    return true;
}

std::vector<LrcLine> QqLyricAlignment::filterQqTransLines(const std::vector<LrcLine>& lines) {
    std::vector<LrcLine> out;
    out.reserve(lines.size());
    for (const auto& l : lines) {
        if (!isSlashOnlyLine(QString::fromStdString(l.text))) {
            out.push_back(l);
        }
    }
    return out;
}

// ===========================================================================
// TtmlParser
// ===========================================================================
std::optional<LyricBundle> TtmlParser::parse(const QString& xml) {
    if (xml.isEmpty() || xml.size() > MAX_INPUT_CHARS) {
        return std::nullopt;
    }

    QString sanitized = stripBom(xml);
    if (sanitized.contains(u"&nbsp;", Qt::CaseInsensitive)) {
        sanitized.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "), Qt::CaseInsensitive);
    }

    QXmlStreamReader reader(sanitized);
    reader.setNamespaceProcessing(false);

    int frameRate = DEFAULT_FRAME_RATE;
    TtmlMeta meta;
    std::vector<LrcLine> lines;
    std::vector<LrcLine> translations;
    std::vector<LrcLine> romans;

    size_t elementCount = 0;
    int openDepth = 0;
    int bodyDepth = -1;
    bool sawBody = false;

    std::vector<std::unique_ptr<TtmlNode>> bodyParagraphs;
    std::vector<std::unique_ptr<TtmlNode>> fallbackParagraphs;
    std::vector<TtmlNode*> pStack;
    std::unique_ptr<TtmlNode> currentP;
    bool currentPInBody = false;

    auto isRootElement = true;

    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::Invalid) {
            return std::nullopt;
        }

        if (token == QXmlStreamReader::StartElement) {
            ++elementCount;
            if (elementCount > MAX_ELEMENTS) {
                return std::nullopt;
            }
            ++openDepth;
            if (openDepth > MAX_DEPTH) {
                return std::nullopt;
            }

            const QString local = localXmlName(reader.name());
            const auto attrs = reader.attributes();

            if (isRootElement) {
                isRootElement = false;
                for (const auto& a : attrs) {
                    const QString aRaw = a.name().toString();
                    if (aRaw == u"xmlns" || aRaw.startsWith(u"xmlns:")) continue;
                    if (localXmlName(aRaw) == u"frameRate") {
                        bool ok = false;
                        const int fr = a.value().toString().trimmed().toInt(&ok);
                        if (ok && fr >= 1 && fr <= 240) {
                            frameRate = fr;
                        }
                    }
                }
            }

            if (local == u"meta" && !currentP) {
                TtmlNode metaNode;
                metaNode.name = local;
                for (const auto& a : attrs) {
                    metaNode.attrs.emplace_back(a.name().toString(), a.value().toString());
                }
                applyTtmlMeta(metaNode, meta);
            }

            if (local == u"body" && bodyDepth < 0) {
                bodyDepth = openDepth;
                sawBody = true;
            }

            if (currentP) {
                auto childNode = std::make_unique<TtmlNode>();
                childNode->name = local;
                childNode->attrs.reserve(static_cast<size_t>(attrs.size()));
                for (const auto& a : attrs) {
                    childNode->attrs.emplace_back(a.name().toString(), a.value().toString());
                }
                TtmlNode* rawPtr = childNode.get();
                pStack.back()->children.push_back(TtmlNode::Child{true, {}, std::move(childNode)});
                pStack.push_back(rawPtr);
            } else if (local == u"p") {
                currentP = std::make_unique<TtmlNode>();
                currentP->name = local;
                currentP->attrs.reserve(static_cast<size_t>(attrs.size()));
                for (const auto& a : attrs) {
                    currentP->attrs.emplace_back(a.name().toString(), a.value().toString());
                }
                currentPInBody = (bodyDepth >= 0);
                pStack.clear();
                pStack.push_back(currentP.get());
            }
        } else if (token == QXmlStreamReader::Characters) {
            if (currentP && !pStack.empty()) {
                pStack.back()->children.push_back(TtmlNode::Child{false, reader.text().toString(), {}});
            }
        } else if (token == QXmlStreamReader::EndElement) {
            const QString local = localXmlName(reader.name());
            if (currentP) {
                pStack.pop_back();
                if (pStack.empty()) {
                    if (currentPInBody) {
                        bodyParagraphs.push_back(std::move(currentP));
                    } else {
                        fallbackParagraphs.push_back(std::move(currentP));
                    }
                    currentP.reset();
                }
            }
            if (bodyDepth == openDepth && local == u"body") {
                bodyDepth = -1;
            }
            --openDepth;
        }
    }

    if (reader.hasError() || openDepth != 0 || currentP != nullptr) {
        return std::nullopt;
    }

    const auto& paragraphs = sawBody ? bodyParagraphs : fallbackParagraphs;
    for (const auto& p : paragraphs) {
        const auto beginAttr = p->attr(u"begin");
        const bool hasExplicitBegin = beginAttr.has_value();
        int64_t lineBegin = 0;
        if (beginAttr) {
            const auto parsed = parseTtmlTime(*beginAttr, frameRate);
            if (!parsed) continue;
            lineBegin = *parsed;
        }
        std::optional<int64_t> lineEnd;
        if (const auto endAttr = p->attr(u"end")) {
            lineEnd = parseTtmlTime(*endAttr, frameRate);
        }

        QString textBuilder;
        std::vector<TtmlWordDraft> drafts;
        std::vector<std::pair<QString, QString>> roleTexts;
        std::vector<std::pair<QString, QString>> fallbackRoleTexts;
        walkTtmlParagraph(*p, 0, lineBegin, frameRate, textBuilder, drafts, roleTexts, fallbackRoleTexts);

        // Inherit <p> begin time from first child <span> when <p begin> is omitted.
        if (!hasExplicitBegin && !drafts.empty()) {
            lineBegin = drafts.front().startMs;
        }

        const auto bounds = trimmedBounds(textBuilder);
        if (!bounds) continue;
        const qsizetype from = bounds->first;
        const qsizetype to = bounds->second;
        const QString text = textBuilder.mid(from, to - from);

        std::vector<LrcWord> words;
        words.reserve(drafts.size());

        auto appendWord = [&](const TtmlWordDraft& d, const TtmlWordDraft* next) {
            const qsizetype s = std::max(d.charStart, from) - from;
            const qsizetype e = std::min(d.charEndExclusive, to) - from;
            if (e <= s) return;
            LrcWord lw;
            lw.startMs = d.startMs;
            lw.durationMs = ttmlWordDuration(d, next, lineEnd);
            lw.text = text.mid(s, e - s).toStdString();
            lw.charStart = static_cast<int32_t>(s);
            lw.charEndExclusive = static_cast<int32_t>(e);
            words.push_back(std::move(lw));
        };

        const TtmlWordDraft* previous = nullptr;
        for (const auto& draft : drafts) {
            if (std::min(draft.charEndExclusive, to) <= std::max(draft.charStart, from)) {
                continue;
            }
            if (previous) {
                if (draft.startMs < previous->startMs) continue;
                appendWord(*previous, &draft);
            }
            previous = &draft;
        }
        if (previous) {
            appendWord(*previous, nullptr);
        }

        lines.push_back(LrcLine{lineBegin, text.toStdString(), std::move(words), lineEnd});

        bool hasMainTrans = false;
        bool hasMainRoman = false;
        for (const auto& [role, rText] : roleTexts) {
            LrcLine roleLine{lineBegin, rText.toStdString(), {}, lineEnd};
            if (role == u"x-translation") {
                hasMainTrans = true;
                translations.push_back(std::move(roleLine));
            } else if (role == u"x-roman") {
                hasMainRoman = true;
                romans.push_back(std::move(roleLine));
            }
        }
        for (const auto& [role, rText] : fallbackRoleTexts) {
            if (role == u"x-translation" && !hasMainTrans) {
                translations.push_back(LrcLine{lineBegin, rText.toStdString(), {}, lineEnd});
                hasMainTrans = true;
            } else if (role == u"x-roman" && !hasMainRoman) {
                romans.push_back(LrcLine{lineBegin, rText.toStdString(), {}, lineEnd});
                hasMainRoman = true;
            }
        }
    }

    if (lines.empty()) {
        return std::nullopt;
    }

    auto byTime = [](const LrcLine& a, const LrcLine& b) { return a.timeMs < b.timeMs; };
    std::stable_sort(lines.begin(), lines.end(), byTime);
    std::stable_sort(translations.begin(), translations.end(), byTime);
    std::stable_sort(romans.begin(), romans.end(), byTime);

    LyricBundle bundle;
    bundle.lines = std::move(lines);
    bundle.translations = std::move(translations);
    bundle.romans = std::move(romans);
    bundle.kind = LyricSourceKind::Ttml;
    bundle.meta = std::move(meta);
    return bundle;
}

bool TtmlParser::hasWordLevel(const LyricBundle& bundle) noexcept {
    return bundle.hasWordTiming();
}

// ===========================================================================
// LyricTrackMerge
// ===========================================================================
LyricTrackMerge::MergedTrack LyricTrackMerge::mergeSubtitles(
    const std::vector<LrcLine>& main,
    const std::vector<LrcLine>& primarySubs,
    const std::vector<LrcLine>& fallbackMain,
    const std::vector<LrcLine>& fallbackSubs) {
    if (main.empty() || (primarySubs.empty() && fallbackSubs.empty())) {
        return {};
    }

    std::unordered_set<int64_t> mainTimes;
    mainTimes.reserve(main.size() * 2);
    for (const auto& m : main) mainTimes.insert(m.timeMs);

    std::vector<LrcLine> result;
    std::unordered_set<int64_t> covered;
    covered.reserve(main.size() * 2);

    for (const auto& line : primarySubs) {
        if (mainTimes.count(line.timeMs) > 0) {
            result.push_back(line);
            covered.insert(line.timeMs);
        }
    }
    const size_t primaryCount = result.size();

    if (covered.size() >= mainTimes.size() || fallbackSubs.empty() || fallbackMain.empty()) {
        if (result.empty()) return {};
        return MergedTrack{std::move(result), TrackSource::Primary};
    }

    std::unordered_map<int64_t, std::string> fbByTime;
    fbByTime.reserve(fallbackSubs.size() * 2);
    for (const auto& line : fallbackSubs) {
        if (!line.text.empty()) {
            fbByTime[line.timeMs] = line.text;
        }
    }

    std::vector<QString> mainTexts;
    std::vector<QString> fbTexts;
    mainTexts.reserve(main.size());
    fbTexts.reserve(fallbackMain.size());
    for (const auto& m : main) mainTexts.push_back(QString::fromStdString(m.text));
    for (const auto& f : fallbackMain) fbTexts.push_back(QString::fromStdString(f.text));

    const auto pairs = YrcAligner::lcsPairs(mainTexts, fbTexts);
    for (const auto& p : pairs) {
        if (p.lrcIndex >= main.size() || p.yrcIndex >= fallbackMain.size()) continue;
        const int64_t mainTime = main[p.lrcIndex].timeMs;
        if (!covered.insert(mainTime).second) continue;
        const int64_t fbTime = fallbackMain[p.yrcIndex].timeMs;
        const auto it = fbByTime.find(fbTime);
        if (it == fbByTime.end()) continue;
        if (isBlank(QString::fromStdString(it->second))) continue;
        result.push_back(LrcLine{mainTime, it->second, {}, std::nullopt});
    }

    if (result.empty()) return {};
    if (primaryCount > 0) {
        std::stable_sort(result.begin(), result.end(),
                         [](const LrcLine& a, const LrcLine& b) { return a.timeMs < b.timeMs; });
    }

    TrackSource src = TrackSource::Mixed;
    if (result.size() == primaryCount) {
        src = TrackSource::Primary;
    } else if (primaryCount == 0) {
        src = TrackSource::Fallback;
    }
    return MergedTrack{std::move(result), src};
}

// ===========================================================================
// LyricClock
// ===========================================================================
std::vector<int64_t> LyricClock::lineStarts(const std::vector<LrcLine>& lines,
                                            bool useWordTiming) {
    std::vector<int64_t> starts(lines.size(), 0);
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto& line = lines[i];
        int64_t wordStart = line.timeMs;
        if (useWordTiming && !line.words.empty()) {
            int64_t minWord = std::numeric_limits<int64_t>::max();
            for (const auto& w : line.words) {
                if (w.durationMs > 0 && w.startMs >= 0 && w.startMs < minWord) {
                    minWord = w.startMs;
                }
            }
            if (minWord < std::numeric_limits<int64_t>::max()) {
                wordStart = minWord;
            }
        }
        const bool pullBack =
            wordStart < line.timeMs &&
            (line.timeMs - wordStart) <= MAX_WORD_LEAD_MS &&
            (i == 0 || wordStart > starts[i - 1]);
        starts[i] = pullBack ? wordStart : line.timeMs;
    }
    return starts;
}

int LyricClock::currentLineIndex(int64_t posMs, const std::vector<int64_t>& starts) noexcept {
    if (starts.empty() || posMs < starts.front()) return -1;
    const auto it = std::upper_bound(starts.begin(), starts.end(), posMs);
    return static_cast<int>((it - starts.begin()) - 1);
}

int64_t LyricClock::extrapolate(int64_t posMs, int64_t elapsedMs, double speed) noexcept {
    const int64_t clampedPos = std::max<int64_t>(0, posMs);
    const int64_t clampedElapsed = std::clamp<int64_t>(elapsedMs, 0, MAX_EXTRAPOLATE_MS);
    return clampedPos + static_cast<int64_t>(static_cast<double>(clampedElapsed) * speed);
}

std::optional<int64_t> LyricClock::nextBoundaryAfter(const std::vector<int64_t>& boundaries,
                                                     int64_t posMs) noexcept {
    if (boundaries.empty() || posMs >= boundaries.back()) return std::nullopt;
    const auto it = std::upper_bound(boundaries.begin(), boundaries.end(), posMs);
    return it == boundaries.end() ? std::nullopt : std::optional<int64_t>(*it);
}

// ===========================================================================
// KaraokeTimeline
// ===========================================================================
std::vector<KaraokeTimeline::BreakSpan> KaraokeTimeline::findBreaks(
    const std::vector<LrcLine>& lines,
    const std::vector<LrcLine>& translations,
    bool useWordTiming) {
    if (lines.empty()) return {};

    const auto starts = LyricClock::lineStarts(lines, useWordTiming);
    std::unordered_map<int64_t, const LrcLine*> transByTime;
    transByTime.reserve(translations.size() * 2);
    for (const auto& t : translations) {
        transByTime.emplace(t.timeMs, &t);
    }

    std::vector<BreakSpan> out;
    if (starts[0] >= INTRO_MS) {
        out.push_back(BreakSpan{0, 0, starts[0], true});
    }

    for (size_t i = 0; i + 1 < lines.size(); ++i) {
        const auto end = knownLineEnd(lines[i], starts[i]);
        if (!end) continue;
        int64_t latest = *end;
        const auto tit = transByTime.find(lines[i].timeMs);
        if (tit != transByTime.end()) {
            if (const auto tEnd = knownLineEnd(*tit->second, starts[i])) {
                latest = std::max(latest, *tEnd);
            }
        }
        if (starts[i + 1] - latest >= BREAK_MS) {
            out.push_back(BreakSpan{static_cast<int>(i + 1), latest, starts[i + 1], false});
        }
    }
    return out;
}

int KaraokeTimeline::countdownAt(int64_t posMs, int64_t nextStartMs) noexcept {
    const int64_t remaining = nextStartMs - posMs;
    if (remaining >= 1 && remaining <= COUNTDOWN_WINDOW_MS) {
        return static_cast<int>((remaining + 999) / 1000);
    }
    return 0;
}

// ===========================================================================
// LyricsCache
// ===========================================================================
LyricsCache::LyricsCache(QString filePath)
    : filePath_(filePath.isEmpty() ? defaultFilePath() : std::move(filePath)) {}

QString LyricsCache::defaultFilePath() {
    return SettingsStore::cacheDir() + QStringLiteral("/lyrics_cache.json");
}

bool LyricsCache::isTtmlFresh(int64_t ttmlAtMs, int64_t nowMs, int64_t ttlMs) noexcept {
    return ttmlAtMs > 0 && (nowMs - ttmlAtMs) < ttlMs;
}

QString LyricsCache::filePath() const {
    std::lock_guard lock(mutex_);
    return filePath_;
}

size_t LyricsCache::size() const {
    std::lock_guard lock(mutex_);
    return entries_.size();
}

QString LyricsCache::stagedTtmlKey(const QString& key) {
    return QStringLiteral("ttml:") + key;
}

void LyricsCache::evictIfNeededLocked() {
    while (entries_.size() > MAX_ENTRIES) {
        auto oldest = entries_.end();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (oldest == entries_.end() ||
                it->second.accessSeq < oldest->second.accessSeq ||
                (it->second.accessSeq == oldest->second.accessSeq &&
                 it->second.data.timestampMs < oldest->second.data.timestampMs)) {
                oldest = it;
            }
        }
        if (oldest != entries_.end()) {
            entries_.erase(oldest);
        } else {
            break;
        }
    }
}

void LyricsCache::evictStagedIfNeededLocked() {
    while (stagedTtml_.size() > MAX_ENTRIES) {
        auto oldest = stagedTtml_.end();
        for (auto it = stagedTtml_.begin(); it != stagedTtml_.end(); ++it) {
            if (oldest == stagedTtml_.end() ||
                it->second.accessSeq < oldest->second.accessSeq ||
                (it->second.accessSeq == oldest->second.accessSeq &&
                 it->second.data.timestampMs < oldest->second.data.timestampMs)) {
                oldest = it;
            }
        }
        if (oldest != stagedTtml_.end()) {
            stagedTtml_.erase(oldest);
        } else {
            break;
        }
    }
}

bool LyricsCache::load() {
    std::lock_guard lock(mutex_);
    entries_.clear();
    stagedTtml_.clear();
    nextSeq_ = 1;

    QFile file(filePath_);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    if (file.size() > MAX_CACHE_FILE_BYTES) {
        return false;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonObject entriesObj =
        root.contains(QStringLiteral("entries")) && root.value(QStringLiteral("entries")).isObject()
            ? root.value(QStringLiteral("entries")).toObject()
            : root;

    uint64_t maxSeq = 0;
    auto parseEntry = [&](const QJsonObject& o) {
        StoredEntry se;
        se.data.lrc = o.value(QStringLiteral("lrc")).toString();
        se.data.tlyric = o.value(QStringLiteral("tlyric")).toString();
        se.data.romalrc = o.value(QStringLiteral("romalrc")).toString();
        se.data.yrc = o.value(QStringLiteral("yrc")).toString();
        if (o.contains(QStringLiteral("ttml")) && !o.value(QStringLiteral("ttml")).isNull()) {
            se.data.ttml = o.value(QStringLiteral("ttml")).toString();
            se.data.hasTtml = o.value(QStringLiteral("hasTtml")).toBool(!se.data.ttml.isEmpty());
        }
        se.data.timestampMs = o.value(QStringLiteral("timestampMs")).toInteger(0);
        se.data.ttmlAtMs = o.value(QStringLiteral("ttmlAtMs")).toInteger(0);
        const int64_t rawSeq = o.value(QStringLiteral("seq")).toInteger(0);
        se.accessSeq = rawSeq > 0 ? static_cast<uint64_t>(rawSeq) : nextSeq_++;
        if (se.accessSeq > maxSeq) maxSeq = se.accessSeq;
        return se;
    };

    const QString legacyPrefix = QStringLiteral("ttml:");
    for (auto it = entriesObj.begin(); it != entriesObj.end(); ++it) {
        if (!it.value().isObject()) continue;
        StoredEntry se = parseEntry(it.value().toObject());
        if (it.key().startsWith(legacyPrefix) && se.data.lrc.isEmpty() && se.data.hasTtml) {
            stagedTtml_.emplace(it.key().mid(legacyPrefix.size()), std::move(se));
        } else {
            entries_.emplace(it.key(), std::move(se));
        }
    }

    if (root.contains(QStringLiteral("stagedTtml")) && root.value(QStringLiteral("stagedTtml")).isObject()) {
        const QJsonObject stagedObj = root.value(QStringLiteral("stagedTtml")).toObject();
        for (auto it = stagedObj.begin(); it != stagedObj.end(); ++it) {
            if (!it.value().isObject()) continue;
            StoredEntry se = parseEntry(it.value().toObject());
            if (se.data.hasTtml && !isBlank(se.data.ttml)) {
                stagedTtml_.emplace(it.key(), std::move(se));
            }
        }
    }

    if (maxSeq >= nextSeq_) {
        nextSeq_ = maxSeq + 1;
    }
    evictIfNeededLocked();
    evictStagedIfNeededLocked();
    return true;
}

bool LyricsCache::saveLocked() const {
    const QFileInfo fi(filePath_);
    if (!QDir().mkpath(fi.absolutePath())) {
        return false;
    }

    auto serializeEntry = [](const StoredEntry& se) {
        QJsonObject o;
        o[QStringLiteral("lrc")] = se.data.lrc;
        o[QStringLiteral("tlyric")] = se.data.tlyric;
        o[QStringLiteral("romalrc")] = se.data.romalrc;
        o[QStringLiteral("yrc")] = se.data.yrc;
        if (se.data.hasTtml) {
            o[QStringLiteral("ttml")] = se.data.ttml;
            o[QStringLiteral("hasTtml")] = true;
            o[QStringLiteral("ttmlAtMs")] = static_cast<qint64>(se.data.ttmlAtMs);
        }
        o[QStringLiteral("timestampMs")] = static_cast<qint64>(se.data.timestampMs);
        o[QStringLiteral("seq")] = static_cast<qint64>(se.accessSeq);
        return o;
    };

    QJsonObject entriesObj;
    for (const auto& [key, se] : entries_) {
        entriesObj[key] = serializeEntry(se);
    }

    QJsonObject stagedObj;
    for (const auto& [key, se] : stagedTtml_) {
        stagedObj[key] = serializeEntry(se);
    }

    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("entries")] = entriesObj;
    if (!stagedObj.isEmpty()) {
        root[QStringLiteral("stagedTtml")] = stagedObj;
    }

    QSaveFile file(filePath_);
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

bool LyricsCache::save() const {
    std::lock_guard lock(mutex_);
    return saveLocked();
}

void LyricsCache::clear() {
    std::lock_guard lock(mutex_);
    entries_.clear();
    stagedTtml_.clear();
    nextSeq_ = 1;
}

std::optional<LyricsCache::Entry> LyricsCache::get(const QString& key) {
    std::lock_guard lock(mutex_);
    const auto it = entries_.find(key);
    if (it == entries_.end()) return std::nullopt;
    it->second.accessSeq = nextSeq_++;
    it->second.data.timestampMs = std::max(it->second.data.timestampMs, nowEpochMs());
    return it->second.data;
}

void LyricsCache::put(const QString& key, const Entry& entry) {
    std::lock_guard lock(mutex_);
    StoredEntry se;
    se.data = entry;
    if (se.data.timestampMs <= 0) {
        se.data.timestampMs = nowEpochMs();
    }

    if (!se.data.hasTtml) {
        if (const auto oldIt = entries_.find(key); oldIt != entries_.end() && oldIt->second.data.hasTtml) {
            se.data.ttml = oldIt->second.data.ttml;
            se.data.hasTtml = true;
            se.data.ttmlAtMs = oldIt->second.data.ttmlAtMs;
        } else if (const auto stagedIt = stagedTtml_.find(key); stagedIt != stagedTtml_.end() && stagedIt->second.data.hasTtml) {
            se.data.ttml = stagedIt->second.data.ttml;
            se.data.hasTtml = true;
            se.data.ttmlAtMs = stagedIt->second.data.ttmlAtMs;
        }
    }
    stagedTtml_.erase(key);
    se.accessSeq = nextSeq_++;
    entries_[key] = std::move(se);
    evictIfNeededLocked();
}

std::optional<QString> LyricsCache::getTtml(const QString& key, int64_t nowMs) {
    const int64_t now = nowMs < 0 ? nowEpochMs() : nowMs;
    std::lock_guard lock(mutex_);
    auto it = entries_.find(key);
    if (it != entries_.end()) {
        const auto& data = it->second.data;
        if (!data.hasTtml || isBlank(data.ttml)) return std::nullopt;
        if (!isTtmlFresh(data.ttmlAtMs, now)) return std::nullopt;
        it->second.accessSeq = nextSeq_++;
        return data.ttml;
    }
    auto sit = stagedTtml_.find(key);
    if (sit == stagedTtml_.end()) return std::nullopt;
    const auto& data = sit->second.data;
    if (!data.hasTtml || isBlank(data.ttml)) return std::nullopt;
    if (!isTtmlFresh(data.ttmlAtMs, now)) return std::nullopt;
    sit->second.accessSeq = nextSeq_++;
    return data.ttml;
}

std::optional<QString> LyricsCache::getTtmlStale(const QString& key) {
    std::lock_guard lock(mutex_);
    auto it = entries_.find(key);
    if (it != entries_.end()) {
        const auto& data = it->second.data;
        if (!data.hasTtml || isBlank(data.ttml)) return std::nullopt;
        it->second.accessSeq = nextSeq_++;
        return data.ttml;
    }
    auto sit = stagedTtml_.find(key);
    if (sit == stagedTtml_.end()) return std::nullopt;
    const auto& data = sit->second.data;
    if (!data.hasTtml || isBlank(data.ttml)) return std::nullopt;
    sit->second.accessSeq = nextSeq_++;
    return data.ttml;
}

void LyricsCache::putTtml(const QString& key, const QString& ttml, int64_t nowMs) {
    if (isBlank(ttml)) return;
    const int64_t now = nowMs < 0 ? nowEpochMs() : nowMs;
    std::lock_guard lock(mutex_);
    auto it = entries_.find(key);
    if (it != entries_.end()) {
        it->second.data.ttml = ttml;
        it->second.data.hasTtml = true;
        it->second.data.ttmlAtMs = now;
        it->second.accessSeq = nextSeq_++;
        stagedTtml_.erase(key);
    } else {
        StoredEntry staged;
        staged.data.ttml = ttml;
        staged.data.hasTtml = true;
        staged.data.ttmlAtMs = now;
        staged.data.timestampMs = now;
        staged.accessSeq = nextSeq_++;
        stagedTtml_[key] = std::move(staged);
        evictStagedIfNeededLocked();
    }
}

// ===========================================================================
// Bundle Builders
// ===========================================================================
LyricBundle buildBundle(const QString& rawLrc,
                        const QString& rawTlyric,
                        const QString& rawRomalrc,
                        const QString& rawYrc,
                        const QString& rawTtml,
                        bool ttmlFirst) {
    auto lrcLines = rawLrc.isEmpty() ? std::vector<LrcLine>{} : LrcParser::parse(rawLrc);
    auto tlyricLines = rawTlyric.isEmpty() ? std::vector<LrcLine>{} : LrcParser::parse(rawTlyric);
    auto romalrcLines = rawRomalrc.isEmpty() ? std::vector<LrcLine>{} : LrcParser::parse(rawRomalrc);

    bool hasYrc = false;
    if (!isBlank(rawYrc)) {
        const auto yrcLines = YrcParser::parse(rawYrc);
        if (!yrcLines.empty()) {
            if (lrcLines.empty()) {
                lrcLines = yrcLines;
                hasYrc = true;
            } else {
                lrcLines = YrcAligner::attachWords(lrcLines, yrcLines);
                for (const auto& l : lrcLines) {
                    if (!l.words.empty()) {
                        hasYrc = true;
                        break;
                    }
                }
            }
        }
    }

    std::optional<LyricBundle> ttmlDoc;
    if (!isBlank(rawTtml)) {
        ttmlDoc = TtmlParser::parse(rawTtml);
    }

    const bool useTtml = ttmlDoc.has_value() &&
                         (lrcLines.empty() || (ttmlFirst && TtmlParser::hasWordLevel(*ttmlDoc)));

    if (useTtml) {
        LyricBundle bundle;
        bundle.kind = LyricSourceKind::Ttml;
        bundle.lines = ttmlDoc->lines;
        bundle.meta = ttmlDoc->meta;
        bundle.translations = LyricTrackMerge::mergeSubtitles(
                                  bundle.lines, ttmlDoc->translations, lrcLines, tlyricLines)
                                  .lines;
        bundle.romans = LyricTrackMerge::mergeSubtitles(
                            bundle.lines, ttmlDoc->romans, lrcLines, romalrcLines)
                            .lines;
        return bundle;
    }

    LyricBundle bundle;
    bundle.lines = std::move(lrcLines);
    bundle.kind = hasYrc ? LyricSourceKind::Yrc : LyricSourceKind::Lrc;
    if (ttmlDoc) {
        bundle.meta = ttmlDoc->meta;
        const auto alignedTrans = tlyricLines.empty()
            ? std::vector<LrcLine>{}
            : QqLyricAlignment::alignToMain(bundle.lines, tlyricLines, 1500);
        const auto alignedRoma = romalrcLines.empty()
            ? std::vector<LrcLine>{}
            : QqLyricAlignment::alignToMain(bundle.lines, romalrcLines, 1500);
        bundle.translations = LyricTrackMerge::mergeSubtitles(
                                  bundle.lines, alignedTrans, ttmlDoc->lines, ttmlDoc->translations)
                                  .lines;
        bundle.romans = LyricTrackMerge::mergeSubtitles(
                            bundle.lines, alignedRoma, ttmlDoc->lines, ttmlDoc->romans)
                            .lines;
    } else {
        bundle.translations = std::move(tlyricLines);
        bundle.romans = std::move(romalrcLines);
    }
    return bundle;
}

LyricBundle buildQrcBundle(const QString& rawQrc,
                           const QString& rawTlyric,
                           const QString& rawRomalrc,
                           int64_t alignToleranceMs) {
    LyricBundle bundle;
    bundle.kind = LyricSourceKind::Qrc;
    bundle.lines = QrcParser::parse(rawQrc);
    if (bundle.lines.empty()) {
        return bundle;
    }

    if (!isBlank(rawTlyric)) {
        const auto filtered = QqLyricAlignment::filterQqTransLines(LrcParser::parse(rawTlyric));
        bundle.translations = QqLyricAlignment::alignToMain(bundle.lines, filtered, alignToleranceMs);
    }
    if (!isBlank(rawRomalrc)) {
        auto romaLines = QrcParser::parse(rawRomalrc);
        if (romaLines.empty()) {
            romaLines = LrcParser::parse(rawRomalrc);
        }
        const auto filteredRoma = QqLyricAlignment::filterQqTransLines(romaLines);
        bundle.romans = QqLyricAlignment::alignToMain(bundle.lines, filteredRoma, alignToleranceMs);
    }
    return bundle;
}

} // namespace arris
