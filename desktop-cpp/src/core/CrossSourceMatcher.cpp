#include "CrossSourceMatcher.hpp"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace arris {

namespace {

const QHash<QChar, QChar>& tradToSimpTable() {
    static const QHash<QChar, QChar> table = []() {
        static constexpr std::pair<char16_t, char16_t> kPairs[] = {
            {u'愛', u'爱'}, {u'倫', u'伦'}, {u'陳', u'陈'}, {u'發', u'发'}, {u'後', u'后'},
            {u'夢', u'梦'}, {u'風', u'风'}, {u'雲', u'云'}, {u'聲', u'声'}, {u'聽', u'听'},
            {u'樂', u'乐'}, {u'國', u'国'}, {u'東', u'东'}, {u'龍', u'龙'}, {u'華', u'华'},
            {u'為', u'为'}, {u'與', u'与'}, {u'無', u'无'}, {u'時', u'时'}, {u'間', u'间'},
            {u'開', u'开'}, {u'關', u'关'}, {u'點', u'点'}, {u'說', u'说'}, {u'請', u'请'},
            {u'讓', u'让'}, {u'這', u'这'}, {u'過', u'过'}, {u'來', u'来'}, {u'遠', u'远'},
            {u'藍', u'蓝'}, {u'紅', u'红'}, {u'黃', u'黄'}, {u'綠', u'绿'}, {u'飛', u'飞'},
            {u'魚', u'鱼'}, {u'鳥', u'鸟'}, {u'淚', u'泪'}, {u'戀', u'恋'}, {u'誰', u'谁'},
            {u'歲', u'岁'}, {u'舊', u'旧'}, {u'實', u'实'}, {u'覺', u'觉'}, {u'錯', u'错'},
            {u'難', u'难'}, {u'願', u'愿'}, {u'憶', u'忆'}, {u'裡', u'里'}, {u'裏', u'里'},
            {u'萬', u'万'}, {u'寫', u'写'}, {u'畫', u'画'}, {u'書', u'书'}, {u'詩', u'诗'},
            {u'詞', u'词'}, {u'響', u'响'}, {u'號', u'号'}, {u'電', u'电'}, {u'視', u'视'},
            {u'頻', u'频'}, {u'線', u'线'}, {u'網', u'网'}, {u'語', u'语'}, {u'話', u'话'},
            {u'問', u'问'}, {u'題', u'题'}, {u'對', u'对'}, {u'見', u'见'}, {u'親', u'亲'},
            {u'燈', u'灯'}, {u'陽', u'阳'}, {u'陰', u'阴'}, {u'霧', u'雾'}, {u'橋', u'桥'},
            {u'樓', u'楼'}, {u'門', u'门'}, {u'島', u'岛'}, {u'嶺', u'岭'}, {u'樹', u'树'},
            {u'葉', u'叶'}, {u'傷', u'伤'}, {u'獨', u'独'}, {u'溫', u'温'}, {u'燦', u'灿'},
            {u'爛', u'烂'}, {u'輝', u'辉'}, {u'閃', u'闪'}, {u'靈', u'灵'}, {u'歸', u'归'},
            {u'離', u'离'}, {u'別', u'别'}, {u'記', u'记'}, {u'遺', u'遗'}, {u'轉', u'转'},
            {u'輪', u'轮'}, {u'迴', u'回'}, {u'銀', u'银'}, {u'鐵', u'铁'}, {u'鋼', u'钢'},
            {u'鐘', u'钟'}, {u'錶', u'表'}, {u'鏡', u'镜'}, {u'戲', u'戏'}, {u'劇', u'剧'},
            {u'場', u'场'}, {u'館', u'馆'}, {u'園', u'园'}, {u'驛', u'驿'}, {u'車', u'车'},
            {u'機', u'机'}, {u'鶴', u'鹤'}, {u'鳳', u'凤'}, {u'貓', u'猫'}, {u'馬', u'马'},
            {u'駿', u'骏'}, {u'劍', u'剑'}, {u'俠', u'侠'}, {u'傳', u'传'}, {u'紀', u'纪'},
            {u'錄', u'录'}, {u'檔', u'档'}, {u'單', u'单'}, {u'雙', u'双'}, {u'複', u'复'},
            {u'雜', u'杂'}, {u'純', u'纯'}, {u'淨', u'净'}, {u'淺', u'浅'}, {u'濃', u'浓'},
            {u'輕', u'轻'}, {u'緩', u'缓'}, {u'靜', u'静'}, {u'動', u'动'}, {u'熱', u'热'},
            {u'涼', u'凉'}, {u'歡', u'欢'}, {u'嘆', u'叹'}, {u'嘯', u'啸'}, {u'鳴', u'鸣'},
            {u'許', u'许'}, {u'諾', u'诺'}, {u'緣', u'缘'}, {u'結', u'结'}, {u'終', u'终'},
            {u'續', u'续'}, {u'節', u'节'}, {u'調', u'调'}, {u'韻', u'韵'}, {u'賦', u'赋'},
            {u'詠', u'咏'}, {u'頌', u'颂'}, {u'傑', u'杰'}, {u'會', u'会'}, {u'現', u'现'},
            {u'樣', u'样'}, {u'試', u'试'}, {u'數', u'数'}, {u'裝', u'装'}, {u'廣', u'广'},
            {u'張', u'张'}, {u'鄧', u'邓'}, {u'劉', u'刘'}, {u'謝', u'谢'}, {u'楊', u'杨'},
            {u'孫', u'孙'}, {u'鄭', u'郑'}, {u'趙', u'赵'}, {u'盧', u'卢'}, {u'蘇', u'苏'},
            {u'蕭', u'萧'}, {u'莊', u'庄'}, {u'羅', u'罗'}, {u'譚', u'谭'}, {u'韋', u'韦'},
            {u'顏', u'颜'}, {u'顧', u'顾'}, {u'歐', u'欧'}, {u'齊', u'齐'}, {u'陸', u'陆'},
            {u'嚴', u'严'}, {u'鴻', u'鸿'}, {u'慶', u'庆'}, {u'偉', u'伟'}, {u'澤', u'泽'},
            {u'軒', u'轩'}, {u'凱', u'凯'}, {u'銘', u'铭'}, {u'鋒', u'锋'}, {u'榮', u'荣'},
            {u'曉', u'晓'}, {u'強', u'强'}, {u'賢', u'贤'}, {u'達', u'达'}, {u'進', u'进'},
            {u'濤', u'涛'}, {u'淵', u'渊'}, {u'潔', u'洁'}, {u'麗', u'丽'}, {u'儀', u'仪'},
            {u'瑩', u'莹'}, {u'蓮', u'莲'}, {u'蘭', u'兰'}, {u'櫻', u'樱'}, {u'楓', u'枫'},
            {u'嵐', u'岚'}, {u'鈺', u'钰'}, {u'寶', u'宝'}, {u'貝', u'贝'}, {u'兒', u'儿'},
            {u'麼', u'么'}, {u'個', u'个'}, {u'們', u'们'}, {u'當', u'当'}, {u'從', u'从'},
            {u'還', u'还'}, {u'沒', u'没'}, {u'經', u'经'}, {u'頭', u'头'}, {u'體', u'体'},
            {u'變', u'变'}, {u'種', u'种'}, {u'條', u'条'}, {u'氣', u'气'}, {u'長', u'长'},
            {u'給', u'给'}, {u'總', u'总'}, {u'將', u'将'}, {u'應', u'应'}, {u'該', u'该'},
            {u'邊', u'边'}, {u'滿', u'满'}, {u'卻', u'却'}, {u'豪', u'豪'},
        };
        QHash<QChar, QChar> m;
        m.reserve(static_cast<qsizetype>(std::size(kPairs)));
        for (const auto& [trad, simp] : kPairs) {
            if (trad != simp) {
                m.insert(QChar(trad), QChar(simp));
            }
        }
        return m;
    }();
    return table;
}

const QRegularExpression& bracketRegex() {
    static const QRegularExpression re(QStringLiteral("[（(\\[【〈<][^）)\\]】〉>]*[）)\\]】〉>]"));
    return re;
}

const QRegularExpression& hyphenEditionRegex() {
    static const QRegularExpression re(
        QStringLiteral("\\s*[-–—]\\s*(?:live|remix|re-?mix|acoustic|unplugged|instrumental|inst|off\\s?vocal|karaoke|cover|demo|伴奏|纯音乐|现场|演唱会|音乐节|混音|重混|电音版|不插电|原声版|木吉他|演奏版|无人声|翻唱|小样|试听)(?:\\b|\\s|$).*$"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

const QRegularExpression& punctRegex() {
    static const QRegularExpression re(
        QStringLiteral("[\\s\\x{3000}!-/:-@\\[-`{-~·・…—–\\-_,.;:!?'\"“”‘’（）()【】\\[\\]《》〈〉、。，！？]+"));
    return re;
}

const QStringList& versionWords() {
    static const QStringList words = {
        QStringLiteral("deluxe edition"),
        QStringLiteral("deluxe version"),
        QStringLiteral("special edition"),
        QStringLiteral("limited edition"),
        QStringLiteral("collector's edition"),
        QStringLiteral("anniversary edition"),
        QStringLiteral("deluxe"),
        QStringLiteral("remastered"),
        QStringLiteral("remaster"),
        QStringLiteral("豪华版"),
        QStringLiteral("典藏版"),
        QStringLiteral("纪念版"),
        QStringLiteral("特别版"),
        QStringLiteral("限量版"),
        QStringLiteral("珍藏版"),
        QStringLiteral("加强版"),
        QStringLiteral("数字版"),
        QStringLiteral("数位版"),
        QStringLiteral("完整版"),
        QStringLiteral("精装版"),
    };
    return words;
}

bool artistNormsOverlap(const QStringList& normA, const QStringList& normB) {
    if (normA.isEmpty() || normB.isEmpty()) return false;
    for (const QString& a : normA) {
        if (a.isEmpty()) continue;
        for (const QString& b : normB) {
            if (b.isEmpty()) continue;
            if (a == b) return true;
            const qsizetype minLen = std::min(a.size(), b.size());
            if (minLen >= 2 && (a.contains(b) || b.contains(a))) {
                return true;
            }
        }
    }
    return false;
}

QStringList normalizeArtistList(const std::vector<ArtistItem>& artists) {
    QStringList out;
    out.reserve(static_cast<qsizetype>(artists.size()));
    for (const auto& ar : artists) {
        const QString n = NameNormalizer::normalize(ar.nameQ());
        if (!n.isEmpty()) out.push_back(n);
    }
    return out;
}

struct PreparedTarget {
    std::optional<MusicSource> expectedOther;
    QString normTitle;
    QSet<QString> editionKinds;
    QStringList normArtists;
    bool hasDuration = false;
    int64_t durationMs = 0;
};

PreparedTarget prepareTarget(const SongItem& target) {
    PreparedTarget p;
    p.expectedOther = otherCrossSource(target.resolvedSource());
    const QString title = target.nameQ();
    p.normTitle = NameNormalizer::normalize(title);
    p.editionKinds = NameNormalizer::editionKinds(title);
    p.normArtists = normalizeArtistList(target.artists);
    p.hasDuration = target.durationMs.has_value() && *target.durationMs > 0;
    p.durationMs = p.hasDuration ? *target.durationMs : 0;
    return p;
}

double scorePreparedMatch(const PreparedTarget& target, const SongItem& candidate) {
    if (!target.expectedOther || *target.expectedOther != candidate.resolvedSource()) {
        return 0.0;
    }

    if (target.normTitle.isEmpty()) {
        return 0.0;
    }

    const QString candTitle = candidate.nameQ();
    const QString candNormTitle = NameNormalizer::normalize(candTitle);
    if (candNormTitle.isEmpty() || target.normTitle != candNormTitle) {
        return 0.0;
    }

    const auto candKinds = NameNormalizer::editionKinds(candTitle);
    if (!(target.editionKinds.isEmpty() && candKinds.isEmpty()) &&
        target.editionKinds != candKinds) {
        return 0.0;
    }

    const bool hasCandDur = candidate.durationMs.has_value() && *candidate.durationMs > 0;
    const QStringList candArtists = normalizeArtistList(candidate.artists);
    const bool hasArtistPair = !target.normArtists.isEmpty() && !candArtists.isEmpty();
    const bool hasDurPair = target.hasDuration && hasCandDur;

    // Reject false positives where neither artists nor duration can be cross-checked
    if (!hasArtistPair && !hasDurPair) {
        return 0.0;
    }

    double durationScore = 0.05;
    if (hasDurPair) {
        const int64_t diff = std::llabs(target.durationMs - *candidate.durationMs);
        if (diff > CrossSourceMatcher::kDurationToleranceMs) {
            return 0.0;
        }
        if (diff <= CrossSourceMatcher::kDurationTightMs) {
            durationScore = 0.2;
        } else {
            const double ratio =
                static_cast<double>(diff - CrossSourceMatcher::kDurationTightMs) /
                static_cast<double>(CrossSourceMatcher::kDurationToleranceMs -
                                    CrossSourceMatcher::kDurationTightMs);
            durationScore = 0.2 * (1.0 - ratio);
        }
    }

    double artistScore = 0.1;
    if (hasArtistPair) {
        if (!artistNormsOverlap(target.normArtists, candArtists)) {
            return 0.0;
        }
        artistScore = 0.3;
    }

    return std::clamp(0.5 + artistScore + durationScore, 0.0, 1.0);
}

} // namespace

QString NameNormalizer::toHalfWidth(const QString& text) {
    return text.normalized(QString::NormalizationForm_KC);
}

QString NameNormalizer::foldTraditionalChinese(const QString& text) {
    if (text.isEmpty()) return text;
    const auto& table = tradToSimpTable();
    QString out = text;
    for (qsizetype i = 0; i < out.size(); ++i) {
        const auto it = table.constFind(out[i]);
        if (it != table.constEnd()) {
            out[i] = it.value();
        }
    }
    return out;
}

QString NameNormalizer::stripBrackets(const QString& text) {
    QString s = text;
    s.replace(bracketRegex(), QString());
    return s;
}

QString NameNormalizer::normalize(const QString& text) {
    QString s = foldTraditionalChinese(toHalfWidth(text));
    s = stripBrackets(s).toLower();
    s.replace(hyphenEditionRegex(), QString());
    for (const auto& word : versionWords()) {
        s.replace(word, QStringLiteral(" "));
    }
    s.replace(punctRegex(), QString());
    return s;
}

QString NameNormalizer::normalizeLoose(const QString& text) {
    QString s = foldTraditionalChinese(toHalfWidth(text)).toLower();
    s.replace(punctRegex(), QString());
    return s;
}

QSet<QString> NameNormalizer::editionKinds(const QString& text) {
    const QString s = foldTraditionalChinese(toHalfWidth(text)).toLower();
    QSet<QString> kinds;

    static const QRegularExpression kInstrumental(
        QStringLiteral("\\b(instrumental|inst|off\\s?vocal|karaoke)\\b|伴奏|纯音乐|器乐|演奏版|无人声"));
    static const QRegularExpression kLive(
        QStringLiteral("\\blive\\b|现场|演唱会|音乐节"));
    static const QRegularExpression kRemix(
        QStringLiteral("\\b(remix|re-?mix)\\b|混音|重混|电音版"));
    static const QRegularExpression kAcoustic(
        QStringLiteral("\\b(acoustic|unplugged)\\b|不插电|原声版|木吉他"));
    static const QRegularExpression kCover(
        QStringLiteral("\\bcover\\b|翻唱"));
    static const QRegularExpression kDemo(
        QStringLiteral("\\bdemo\\b|小样|试听"));

    if (kInstrumental.match(s).hasMatch()) kinds.insert(QStringLiteral("instrumental"));
    if (kLive.match(s).hasMatch())         kinds.insert(QStringLiteral("live"));
    if (kRemix.match(s).hasMatch())        kinds.insert(QStringLiteral("remix"));
    if (kAcoustic.match(s).hasMatch())     kinds.insert(QStringLiteral("acoustic"));
    if (kCover.match(s).hasMatch())        kinds.insert(QStringLiteral("cover"));
    if (kDemo.match(s).hasMatch())         kinds.insert(QStringLiteral("demo"));

    return kinds;
}

bool NameNormalizer::sameName(const QString& a, const QString& b) {
    if (a.trimmed().isEmpty() || b.trimmed().isEmpty()) return false;
    const QString na = normalize(a);
    const QString nb = normalize(b);
    return !na.isEmpty() && na == nb;
}

bool NameNormalizer::artistsOverlap(const QStringList& a, const QStringList& b) {
    QStringList normA;
    normA.reserve(a.size());
    for (const auto& s : a) {
        if (s.trimmed().isEmpty()) continue;
        const QString n = normalize(s);
        if (!n.isEmpty()) normA.push_back(n);
    }
    if (normA.isEmpty()) return false;

    QStringList normB;
    normB.reserve(b.size());
    for (const auto& s : b) {
        if (s.trimmed().isEmpty()) continue;
        const QString n = normalize(s);
        if (!n.isEmpty()) normB.push_back(n);
    }
    return artistNormsOverlap(normA, normB);
}

bool NameNormalizer::artistsOverlap(const std::vector<ArtistItem>& a,
                                    const std::vector<ArtistItem>& b) {
    return artistNormsOverlap(normalizeArtistList(a), normalizeArtistList(b));
}

double CrossSourceMatcher::scoreMatch(const SongItem& target, const SongItem& candidate) {
    const PreparedTarget prepared = prepareTarget(target);
    return scorePreparedMatch(prepared, candidate);
}

std::optional<SongItem> CrossSourceMatcher::findBestMatch(
    const SongItem& target,
    const std::vector<SongItem>& candidates,
    double* outScore) {
    const PreparedTarget prepared = prepareTarget(target);
    double bestScore = 0.0;
    const SongItem* best = nullptr;
    for (const auto& cand : candidates) {
        const double score = scorePreparedMatch(prepared, cand);
        if (score >= kMinMatchScore && score > bestScore) {
            bestScore = score;
            best = &cand;
        }
    }
    if (!best) {
        if (outScore) *outScore = 0.0;
        return std::nullopt;
    }
    if (outScore) *outScore = bestScore;
    return *best;
}

} // namespace arris
