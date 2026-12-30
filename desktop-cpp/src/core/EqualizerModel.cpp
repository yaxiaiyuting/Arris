#include "EqualizerModel.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QStringDecoder>

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <unordered_map>

namespace arris {

namespace {

bool isIsoControlChar(QChar ch) noexcept {
    const ushort u = ch.unicode();
    return u <= 0x1F || (u >= 0x7F && u <= 0x9F);
}

bool isValidPresetName(const QString& name) noexcept {
    if (name.isEmpty() || name.size() > EqualizerModel::MAX_PRESET_NAME_LENGTH) {
        return false;
    }
    for (QChar ch : name) {
        if (isIsoControlChar(ch)) return false;
    }
    return true;
}

bool isExactInt(const QJsonValue& v, int& out) noexcept {
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    if (!std::isfinite(d)) return false;
    if (std::floor(d) != d) return false;
    if (d < static_cast<double>(std::numeric_limits<int>::min()) ||
        d > static_cast<double>(std::numeric_limits<int>::max())) {
        return false;
    }
    out = static_cast<int>(d);
    return true;
}

bool parsePresetObject(const QJsonObject& obj, EqualizerModel::Preset& out, QString* errorOut) {
    auto fail = [errorOut](const QString& msg) {
        if (errorOut) *errorOut = msg;
        return false;
    };

    const QJsonValue formatVal = obj.value(QStringLiteral("format"));
    if (!formatVal.isString() || formatVal.toString() != QLatin1String(EqualizerModel::PRESET_FORMAT)) {
        return fail(QStringLiteral("Invalid or missing equalizer preset format"));
    }

    int version = 0;
    if (!isExactInt(obj.value(QStringLiteral("version")), version) ||
        version != EqualizerModel::PRESET_VERSION) {
        return fail(QStringLiteral("Unsupported equalizer preset version"));
    }

    const QJsonValue nameVal = obj.value(QStringLiteral("name"));
    if (!nameVal.isString()) {
        return fail(QStringLiteral("Preset name must be a string"));
    }
    const QString name = nameVal.toString().trimmed();
    if (!isValidPresetName(name)) {
        return fail(QStringLiteral("Preset name must be 1..48 non-control characters"));
    }

    const QJsonValue freqVal = obj.value(QStringLiteral("frequenciesHz"));
    if (!freqVal.isArray()) {
        return fail(QStringLiteral("frequenciesHz must be an array"));
    }
    const QJsonArray freqArr = freqVal.toArray();
    if (freqArr.size() != EqualizerModel::BAND_COUNT) {
        return fail(QStringLiteral("frequenciesHz must contain exactly 10 bands"));
    }
    for (int i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
        int hz = 0;
        if (!isExactInt(freqArr[i], hz) ||
            hz != EqualizerModel::BAND_FREQUENCIES_HZ[static_cast<size_t>(i)]) {
            return fail(QStringLiteral("frequenciesHz does not match canonical 10-band frequencies"));
        }
    }

    const QJsonValue gainsVal = obj.value(QStringLiteral("gainsMb"));
    if (!gainsVal.isArray()) {
        return fail(QStringLiteral("gainsMb must be an array"));
    }
    const QJsonArray gainsArr = gainsVal.toArray();
    if (gainsArr.size() != EqualizerModel::BAND_COUNT) {
        return fail(QStringLiteral("gainsMb must contain exactly 10 bands"));
    }

    EqualizerModel::GainsArray gains{};
    for (int i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
        int mb = 0;
        if (!isExactInt(gainsArr[i], mb) ||
            mb < EqualizerModel::MIN_GAIN_MB || mb > EqualizerModel::MAX_GAIN_MB) {
            return fail(QStringLiteral("gainsMb value out of range [-1200, 1200]"));
        }
        gains[static_cast<size_t>(i)] = mb;
    }

    out.name = name;
    out.gainsMb = gains;
    return true;
}

QJsonObject presetToObject(const EqualizerModel::Preset& preset) {
    QJsonObject obj;
    obj[QStringLiteral("format")] = QLatin1String(EqualizerModel::PRESET_FORMAT);
    obj[QStringLiteral("version")] = EqualizerModel::PRESET_VERSION;
    obj[QStringLiteral("name")] = preset.name.trimmed();

    QJsonArray freqs;
    QJsonArray gains;
    for (int i = 0; i < EqualizerModel::BAND_COUNT; ++i) {
        freqs.push_back(EqualizerModel::BAND_FREQUENCIES_HZ[static_cast<size_t>(i)]);
        gains.push_back(EqualizerModel::clampGainMb(preset.gainsMb[static_cast<size_t>(i)]));
    }
    obj[QStringLiteral("frequenciesHz")] = freqs;
    obj[QStringLiteral("gainsMb")] = gains;
    return obj;
}

std::string formatDbValue(int gainMb) {
    const double db = static_cast<double>(gainMb) / 100.0;
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(2) << db;
    std::string s = oss.str();
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    if (s == "-0") s = "0";
    return s;
}

QByteArray stripUtf8Bom(const QByteArray& bytes) {
    if (bytes.size() >= 3 &&
        static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
        return bytes.mid(3);
    }
    return bytes;
}

} // namespace

const std::vector<EqualizerModel::Preset>& EqualizerModel::builtInPresets() {
    static const std::vector<Preset> kPresets = {
        {QStringLiteral("平直"), {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {QStringLiteral("流行"), {300, 200, 0, -100, -100, 0, 200, 400, 500, 500}},
        {QStringLiteral("摇滚"), {500, 350, 200, 0, -150, -100, 200, 400, 500, 550}},
        {QStringLiteral("人声"), {-150, -100, 0, 200, 400, 450, 300, 0, -100, -150}},
        {QStringLiteral("低音"), {700, 600, 450, 250, 0, -100, -150, -150, -100, 0}},
    };
    return kPresets;
}

std::optional<EqualizerModel::Preset> EqualizerModel::findBuiltInPreset(const QString& name) {
    for (const auto& preset : builtInPresets()) {
        if (preset.name == name) return preset;
    }
    return std::nullopt;
}

EqualizerModel::GainsArray EqualizerModel::clampedGains(const GainsArray& gainsMb) noexcept {
    GainsArray out{};
    for (size_t i = 0; i < BAND_COUNT; ++i) {
        out[i] = clampGainMb(gainsMb[i]);
    }
    return out;
}

int EqualizerModel::gainAtFrequency(const GainsArray& gainsMb, double freqHz) noexcept {
    if (!std::isfinite(freqHz) || freqHz <= static_cast<double>(BAND_FREQUENCIES_HZ.front())) {
        return clampGainMb(gainsMb.front());
    }
    if (freqHz >= static_cast<double>(BAND_FREQUENCIES_HZ.back())) {
        return clampGainMb(gainsMb.back());
    }

    int upper = 0;
    for (; upper < BAND_COUNT; ++upper) {
        if (static_cast<double>(BAND_FREQUENCIES_HZ[static_cast<size_t>(upper)]) >= freqHz) {
            break;
        }
    }
    if (upper <= 0) return clampGainMb(gainsMb.front());
    if (upper >= BAND_COUNT) return clampGainMb(gainsMb.back());

    const double lowerHz = static_cast<double>(BAND_FREQUENCIES_HZ[static_cast<size_t>(upper - 1)]);
    const double upperHz = static_cast<double>(BAND_FREQUENCIES_HZ[static_cast<size_t>(upper)]);
    const double fraction = std::log(freqHz / lowerHz) / std::log(upperHz / lowerHz);
    const double a = static_cast<double>(clampGainMb(gainsMb[static_cast<size_t>(upper - 1)]));
    const double b = static_cast<double>(clampGainMb(gainsMb[static_cast<size_t>(upper)]));
    const int interpolated = static_cast<int>(std::lround(a + (b - a) * fraction));
    return clampGainMb(interpolated);
}

std::string EqualizerModel::buildMpvLavfiFilter(const GainsArray& gainsMb) {
    std::string eqChain;
    int maxPositiveMb = 0;
    for (size_t i = 0; i < BAND_COUNT; ++i) {
        const int clamped = clampGainMb(gainsMb[i]);
        if (clamped == 0) continue;
        if (clamped > maxPositiveMb) {
            maxPositiveMb = clamped;
        }
        if (!eqChain.empty()) eqChain.push_back(',');
        eqChain += "equalizer=f=";
        eqChain += std::to_string(BAND_FREQUENCIES_HZ[i]);
        eqChain += ":t=o:w=1:g=";
        eqChain += formatDbValue(clamped);
    }
    if (eqChain.empty()) {
        return {};
    }

    std::string graph = "lavfi=[aformat=sample_fmts=fltp,";
    if (maxPositiveMb > 0) {
        const int headroomMb = -static_cast<int>(std::lround(static_cast<double>(maxPositiveMb) * 0.7));
        if (headroomMb < 0) {
            graph += "volume=";
            graph += formatDbValue(headroomMb);
            graph += "dB,";
        }
    }
    graph += eqChain;
    graph += ",alimiter=limit=0.98:attack=5:release=50]";
    return graph;
}

QString EqualizerModel::buildMpvLavfiFilterQ(const GainsArray& gainsMb) {
    return QString::fromStdString(buildMpvLavfiFilter(gainsMb));
}

QByteArray EqualizerModel::exportPresetJson(const Preset& preset) {
    const QJsonDocument doc(presetToObject(preset));
    return doc.toJson(QJsonDocument::Indented);
}

std::optional<EqualizerModel::Preset> EqualizerModel::importPresetJson(
    const QByteArray& jsonBytes, QString* errorOut) {
    if (jsonBytes.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Empty equalizer preset payload");
        return std::nullopt;
    }
    if (jsonBytes.size() > MAX_PRESET_FILE_BYTES) {
        if (errorOut) *errorOut = QStringLiteral("Equalizer preset exceeds 16 KiB limit");
        return std::nullopt;
    }

    const QByteArray stripped = stripUtf8Bom(jsonBytes);
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString decoded = decoder(stripped);
    if (decoder.hasError()) {
        if (errorOut) *errorOut = QStringLiteral("Equalizer preset is not valid UTF-8");
        return std::nullopt;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(decoded.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid JSON: %1").arg(parseError.errorString());
        }
        return std::nullopt;
    }

    Preset preset;
    if (!parsePresetObject(doc.object(), preset, errorOut)) {
        return std::nullopt;
    }
    return preset;
}

QString EqualizerModel::nameForImport(
    const Preset& incoming, const std::vector<Preset>& existing) {
    const QString base = incoming.name.trimmed();
    const GainsArray incomingGains = clampedGains(incoming.gainsMb);

    std::unordered_map<QString, GainsArray> byName;
    byName.reserve(existing.size() * 2);
    for (const auto& p : existing) {
        byName.emplace(p.name.trimmed(), clampedGains(p.gainsMb));
    }

    QString candidate = base;
    int count = 1;
    while (true) {
        const auto it = byName.find(candidate);
        if (it == byName.end() || it->second == incomingGains) {
            return candidate;
        }
        ++count;
        const QString suffix = QStringLiteral(" (%1)").arg(count);
        const qsizetype maxBaseLen = MAX_PRESET_NAME_LENGTH - suffix.size();
        QString trimmedBase = base.left(maxBaseLen);
        while (!trimmedBase.isEmpty() && trimmedBase.back().isSpace()) {
            trimmedBase.chop(1);
        }
        candidate = trimmedBase + suffix;
    }
}

QByteArray EqualizerModel::encodeStoredPresets(const std::vector<Preset>& presets) {
    QJsonArray arr;
    for (const auto& p : presets) {
        arr.push_back(presetToObject(p));
    }
    return QJsonDocument(arr).toJson(QJsonDocument::Compact);
}

std::vector<EqualizerModel::Preset> EqualizerModel::decodeStoredPresets(const QByteArray& jsonBytes) {
    if (jsonBytes.isEmpty()) return {};
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) return {};

    const QJsonArray arr = doc.array();
    std::vector<Preset> out;
    out.reserve(static_cast<size_t>(std::min<qsizetype>(arr.size(), MAX_IMPORTED_PRESETS)));
    for (const auto& v : arr) {
        if (static_cast<int>(out.size()) >= MAX_IMPORTED_PRESETS) break;
        if (!v.isObject()) continue;
        Preset p;
        if (!parsePresetObject(v.toObject(), p, nullptr)) continue;
        out.push_back(std::move(p));
    }
    return out;
}

} // namespace arris
