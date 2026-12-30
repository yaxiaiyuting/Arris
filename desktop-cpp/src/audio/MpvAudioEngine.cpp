#include "MpvAudioEngine.hpp"

#include "../core/EqualizerModel.hpp"

#include <QMetaObject>
#include <QUrl>

#include <mpv/client.h>

#include <algorithm>
#include <array>
#include <clocale>
#include <cmath>
#include <string_view>
#include <vector>

namespace arris {

namespace {

constexpr const char* kDefaultUserAgent =
#ifdef Q_OS_WIN
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
#else
    "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) "
#endif
    "Chrome/131.0.0.0 Safari/537.36";

constexpr uint64_t kReplyPause = 1;
constexpr uint64_t kReplySeek = 2;
constexpr uint64_t kLoadReplyBase = 100;

enum PropertyUserData : uint64_t {
    PropTimePos        = 1,
    PropDuration       = 2,
    PropPause          = 3,
    PropIdleActive     = 4,
    PropPausedForCache = 5,
};

bool envRequestsNullAudio() {
    if (!qEnvironmentVariableIsSet("ARRIS_AUDIO_NULL")) {
        return false;
    }
    const QString val = qEnvironmentVariable("ARRIS_AUDIO_NULL").trimmed().toLower();
    return val == QLatin1String("1") || val == QLatin1String("true") || val == QLatin1String("yes");
}

QString readEnvHttpProxy() {
    const QString httpsProxy = qEnvironmentVariable("https_proxy").trimmed();
    if (!httpsProxy.isEmpty()) return httpsProxy;
    const QString HTTPSProxy = qEnvironmentVariable("HTTPS_PROXY").trimmed();
    if (!HTTPSProxy.isEmpty()) return HTTPSProxy;
    const QString httpProxy = qEnvironmentVariable("http_proxy").trimmed();
    if (!httpProxy.isEmpty()) return httpProxy;
    return qEnvironmentVariable("HTTP_PROXY").trimmed();
}

std::string stripCrLf(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (char c : input) {
        if (c != '\r' && c != '\n') {
            out.push_back(c);
        }
    }
    return out;
}

std::string asciiLower(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (unsigned char c : input) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

std::string trimAscii(const std::string& input) {
    size_t start = 0;
    while (start < input.size() && (input[start] == ' ' || input[start] == '\t')) {
        ++start;
    }
    size_t end = input.size();
    while (end > start && (input[end - 1] == ' ' || input[end - 1] == '\t')) {
        --end;
    }
    return input.substr(start, end - start);
}

int64_t secondsToMs(double sec) noexcept {
    if (!std::isfinite(sec) || sec <= 0.0) {
        return 0;
    }
    const double clamped = std::min(sec, 9.0e12);
    return static_cast<int64_t>(std::llround(clamped * 1000.0));
}

} // namespace

MpvAudioEngine::MpvAudioEngine(QObject* parent, bool nullAudioOutput)
    : IAudioEngine(parent)
    , m_nullAudio(nullAudioOutput || envRequestsNullAudio())
    , m_defaultHttpProxy(readEnvHttpProxy()) {
    // libmpv strictly requires LC_NUMERIC=C for floating-point parsing/formatting.
    std::setlocale(LC_NUMERIC, "C");

    m_mpv = mpv_create();
    if (!m_mpv) {
        setState(PlaybackState::Error);
        emit errorOccurred(QStringLiteral("Failed to create libmpv handle"));
        return;
    }

    mpv_set_option_string(m_mpv, "vid", "no");
    // Use "weak" gapless so Hi-Res 96kHz/192kHz FLAC and multi-channel Dolby Atmos
    // streams reconfigure the audio output instead of being downsampled to Track 1.
    mpv_set_option_string(m_mpv, "gapless-audio", "weak");
    mpv_set_option_string(m_mpv, "keep-open", "no");
    mpv_set_option_string(m_mpv, "ytdl", "no");
    mpv_set_option_string(m_mpv, "terminal", "no");
    mpv_set_option_string(m_mpv, "input-default-bindings", "no");
    mpv_set_option_string(m_mpv, "input-vo-keyboard", "no");
    mpv_set_option_string(m_mpv, "network-timeout", "15");
    mpv_set_option_string(m_mpv, "demuxer-readahead-secs", "10");
    mpv_set_option_string(m_mpv, "stream-buffer-size", "1048576");
    mpv_set_option_string(m_mpv, "audio-pitch-correction", "yes");
    mpv_set_option_string(m_mpv, "user-agent", kDefaultUserAgent);

    if (m_nullAudio) {
        mpv_set_option_string(m_mpv, "ao", "null");
        mpv_set_option_string(m_mpv, "audio-display", "no");
    }

    const int initRc = mpv_initialize(m_mpv);
    if (initRc < 0) {
        const QString err = QStringLiteral("Failed to initialize libmpv: %1")
                                .arg(QString::fromUtf8(mpv_error_string(initRc)));
        mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
        mpv_terminate_destroy(m_mpv);
        m_mpv = nullptr;
        setState(PlaybackState::Error);
        emit errorOccurred(err);
        return;
    }

    mpv_observe_property(m_mpv, PropTimePos, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, PropDuration, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, PropPause, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, PropIdleActive, "idle-active", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, PropPausedForCache, "paused-for-cache", MPV_FORMAT_FLAG);

    double vol = static_cast<double>(m_volume);
    mpv_set_property_async(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE, &vol);
    double spd = m_speed;
    mpv_set_property_async(m_mpv, 0, "speed", MPV_FORMAT_DOUBLE, &spd);

    m_wakeupState = std::make_shared<WakeupState>();
    m_wakeupState->engine = this;
    mpv_set_wakeup_callback(m_mpv, &MpvAudioEngine::wakeupCallback, m_wakeupState.get());
}

MpvAudioEngine::~MpvAudioEngine() {
    shutdown();
}

void MpvAudioEngine::shutdown() {
    if (m_wakeupState) {
        std::lock_guard<std::mutex> lock(m_wakeupState->mutex);
        m_wakeupState->engine = nullptr;
        m_wakeupState->wakeupPending.store(false, std::memory_order_release);
    }
    if (!m_mpv) {
        return;
    }

    mpv_handle* handle = m_mpv;
    m_mpv = nullptr;

    mpv_set_wakeup_callback(handle, nullptr, nullptr);
    const char* stopCmd[] = {"stop", nullptr};
    mpv_command_async(handle, 0, stopCmd);
    const char* quitCmd[] = {"quit", nullptr};
    mpv_command_async(handle, 0, quitCmd);
    mpv_terminate_destroy(handle);

    m_activeEntryId = 0;
    m_inFlightLoadReplaces = 0;
    m_expectingAppendedStart = false;
    m_fileLoaded = false;
    m_hasPendingNext = false;
    m_appendedNext = false;
    m_nextUri.clear();
    m_nextHeaders.clear();
    m_currentUri.clear();
    m_currentHeaders.clear();
    m_buffering = false;
    m_paused = false;
    m_seekPending = false;
    m_seeksInFlight = 0;
    m_state = PlaybackState::Stopped;
}

void MpvAudioEngine::setGaplessEnabled(bool enabled) {
    m_gaplessEnabled = enabled;
    setPropertyStringAsync("gapless-audio", enabled ? "weak" : "no");
}

void MpvAudioEngine::setDirectCnConnection(bool direct) {
    m_directCnConnection = direct;
    if (!m_currentUri.isEmpty()) {
        applyProxyForUri(m_currentUri);
    }
}

bool MpvAudioEngine::isLocalUri(const QString& uri) {
    const QString trimmed = uri.trimmed();
    if (trimmed.isEmpty()) {
        return true;
    }
    const qsizetype schemeEnd = trimmed.indexOf(QLatin1String("://"));
    if (schemeEnd < 0) {
        return true;
    }
    return trimmed.left(schemeEnd).compare(QLatin1String("file"), Qt::CaseInsensitive) == 0;
}

bool MpvAudioEngine::isCnDirectAudioUri(const QString& uri) {
    if (isLocalUri(uri)) {
        return false;
    }
    const QUrl url(uri.trimmed());
    const QString host = url.host().trimmed().toLower();
    if (host.isEmpty()) {
        return false;
    }
    static constexpr std::array<QLatin1StringView, 7> kCnDomains = {
        QLatin1StringView("126.net"),
        QLatin1StringView("163.com"),
        QLatin1StringView("qq.com"),
        QLatin1StringView("qpic.cn"),
        QLatin1StringView("bilivideo.com"),
        QLatin1StringView("hdslb.com"),
        QLatin1StringView("akamaized.net"),
    };
    for (const auto domain : kCnDomains) {
        if (host == domain) {
            return true;
        }
        if (host.size() > domain.size() && host.endsWith(domain) &&
            host.at(host.size() - domain.size() - 1) == QLatin1Char('.')) {
            return true;
        }
    }
    return false;
}

HttpHeaders MpvAudioEngine::normalizeHeaders(const HttpHeaders& headers) {
    HttpHeaders result;
    result.reserve(headers.size());
    for (const auto& [rawKey, rawVal] : headers) {
        std::string key = asciiLower(trimAscii(stripCrLf(rawKey)));
        std::string val = trimAscii(stripCrLf(rawVal));
        if (key.empty()) {
            continue;
        }
        result.emplace_back(std::move(key), std::move(val));
    }
    std::sort(result.begin(), result.end());
    return result;
}

bool MpvAudioEngine::headersEqual(const HttpHeaders& a, const HttpHeaders& b) {
    return a == b;
}

void MpvAudioEngine::wakeupCallback(void* ctx) {
    auto* state = static_cast<WakeupState*>(ctx);
    if (!state) {
        return;
    }
    if (state->wakeupPending.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->engine) {
        state->wakeupPending.store(false, std::memory_order_release);
        return;
    }
    QMetaObject::invokeMethod(state->engine, &MpvAudioEngine::processMpvEvents, Qt::QueuedConnection);
}

void MpvAudioEngine::setState(PlaybackState newState) {
    if (m_state == newState) {
        return;
    }
    m_state = newState;
    emit stateChanged(m_state);
}

void MpvAudioEngine::clearBuffering() {
    if (m_buffering) {
        m_buffering = false;
        emit bufferingChanged(false);
    }
}

void MpvAudioEngine::setPropertyStringAsync(const char* name, const char* value) {
    if (!m_mpv) {
        return;
    }
    const char* v = value ? value : "";
    mpv_set_property_async(m_mpv, 0, name, MPV_FORMAT_STRING, &v);
}

bool MpvAudioEngine::shouldBypassProxy(const QString& uri) const {
    return m_directCnConnection && isCnDirectAudioUri(uri);
}

void MpvAudioEngine::applyProxyForUri(const QString& uri) {
    if (!m_mpv) {
        return;
    }
    const QString desiredProxy = shouldBypassProxy(uri) ? QString{} : m_defaultHttpProxy;
    if (m_proxyInitialized && desiredProxy == m_appliedHttpProxy) {
        return;
    }
    m_proxyInitialized = true;
    m_appliedHttpProxy = desiredProxy;
    const QByteArray proxyUtf8 = desiredProxy.toUtf8();
    setPropertyStringAsync("http-proxy", proxyUtf8.constData());
}

void MpvAudioEngine::clearHeaders() {
    if (!m_mpv) {
        return;
    }
    setPropertyStringAsync("referrer", "");
    setPropertyStringAsync("user-agent", kDefaultUserAgent);

    mpv_node_list emptyList{};
    emptyList.num = 0;
    emptyList.values = nullptr;
    emptyList.keys = nullptr;

    mpv_node emptyArray{};
    emptyArray.format = MPV_FORMAT_NODE_ARRAY;
    emptyArray.u.list = &emptyList;

    mpv_set_property_async(m_mpv, 0, "http-header-fields", MPV_FORMAT_NODE, &emptyArray);
}

void MpvAudioEngine::applyHeaders(const HttpHeaders& normalizedHeaders) {
    if (!m_mpv) {
        return;
    }
    if (normalizedHeaders.empty()) {
        clearHeaders();
        return;
    }

    std::string referrer;
    std::string userAgent;
    std::vector<std::string> fields;
    fields.reserve(normalizedHeaders.size());

    for (const auto& [key, val] : normalizedHeaders) {
        if (key == "referer" || key == "referrer") {
            referrer = val;
        } else if (key == "user-agent") {
            userAgent = val;
        } else {
            fields.push_back(key + ": " + val);
        }
    }

    setPropertyStringAsync("referrer", referrer.c_str());
    setPropertyStringAsync("user-agent", userAgent.empty() ? kDefaultUserAgent : userAgent.c_str());

    // Use MPV_FORMAT_NODE_ARRAY so header values containing commas are preserved intact.
    std::vector<mpv_node> nodes(fields.size());
    for (size_t i = 0; i < fields.size(); ++i) {
        nodes[i].format = MPV_FORMAT_STRING;
        nodes[i].u.string = const_cast<char*>(fields[i].c_str());
    }

    mpv_node_list list{};
    list.num = static_cast<int>(nodes.size());
    list.values = nodes.empty() ? nullptr : nodes.data();
    list.keys = nullptr;

    mpv_node arrayNode{};
    arrayNode.format = MPV_FORMAT_NODE_ARRAY;
    arrayNode.u.list = &list;

    mpv_set_property_async(m_mpv, 0, "http-header-fields", MPV_FORMAT_NODE, &arrayNode);
}

void MpvAudioEngine::loadUriReplace(const QString& uri, const HttpHeaders& normalizedHeaders, int64_t startPosMs) {
    if (!m_mpv) {
        return;
    }

    // Invalidate any stale END_FILE / START_FILE events from previously active entries.
    if (m_activeEntryId > 0) {
        m_minValidEntryId = std::max(m_minValidEntryId, m_activeEntryId + 1);
    } else if (m_lastSeenEntryId > 0) {
        m_minValidEntryId = std::max(m_minValidEntryId, m_lastSeenEntryId + 1);
    }
    m_activeEntryId = 0;
    m_expectingAppendedStart = false;
    m_fileLoaded = false;
    m_seekPending = false;
    m_seeksInFlight = 0;
    clearBuffering();

    applyProxyForUri(uri);
    applyHeaders(normalizedHeaders);

    if (startPosMs > 0) {
        const QByteArray startStr = QString::number(static_cast<double>(startPosMs) / 1000.0, 'f', 3).toUtf8();
        setPropertyStringAsync("start", startStr.constData());
    } else {
        setPropertyStringAsync("start", "none");
    }

    int flag = 0;
    ++m_pauseInFlight;
    mpv_set_property_async(m_mpv, kReplyPause, "pause", MPV_FORMAT_FLAG, &flag);
    m_paused = false;

    const uint64_t replyId = ++m_nextReplyId;
    m_latestLoadReplyId = replyId;
    ++m_inFlightLoadReplaces;

    const QByteArray uriUtf8 = uri.toUtf8();
    const char* cmd[] = {"loadfile", uriUtf8.constData(), "replace", nullptr};
    const int rc = mpv_command_async(m_mpv, replyId, cmd);
    if (rc < 0) {
        if (m_inFlightLoadReplaces > 0) {
            --m_inFlightLoadReplaces;
        }
        setState(PlaybackState::Error);
        emit errorOccurred(QStringLiteral("libmpv loadfile failed: %1")
                               .arg(QString::fromUtf8(mpv_error_string(rc))));
        return;
    }

    m_currentUri = uri;
    m_currentHeaders = normalizedHeaders;

    const int64_t clampedStart = std::max<int64_t>(0, startPosMs);
    if (m_positionMs != clampedStart) {
        m_positionMs = clampedStart;
        emit positionChanged(m_positionMs);
    }
    if (m_durationMs != 0) {
        m_durationMs = 0;
        emit durationChanged(0);
    }

    setState(PlaybackState::Loading);
}

void MpvAudioEngine::playMedia(const QString& uri, const HttpHeaders& headers, int64_t startPosMs) {
    if (!m_mpv) {
        setState(PlaybackState::Error);
        emit errorOccurred(QStringLiteral("Audio engine is not initialized"));
        return;
    }

    const QString trimmed = uri.trimmed();
    if (trimmed.isEmpty()) {
        setState(PlaybackState::Error);
        emit errorOccurred(QStringLiteral("Cannot play empty media URI"));
        return;
    }

    clearNextMedia();

    const HttpHeaders effectiveHeaders = isLocalUri(trimmed) ? HttpHeaders{} : normalizeHeaders(headers);
    loadUriReplace(trimmed, effectiveHeaders, startPosMs);
}

void MpvAudioEngine::setNextMedia(const QString& uri, const HttpHeaders& headers) {
    if (!m_mpv) {
        return;
    }

    const QString trimmed = uri.trimmed();
    if (trimmed.isEmpty()) {
        clearNextMedia();
        return;
    }

    clearNextMedia();

    const HttpHeaders effectiveHeaders = isLocalUri(trimmed) ? HttpHeaders{} : normalizeHeaders(headers);
    m_nextUri = trimmed;
    m_nextHeaders = effectiveHeaders;
    m_hasPendingNext = true;

    // Only append directly into mpv's playlist when headers and proxy policy are identical
    // so per-track HTTP headers/referers/proxy settings never leak across sources.
    const bool engineActive =
        m_state == PlaybackState::Loading ||
        m_state == PlaybackState::Playing ||
        m_state == PlaybackState::Paused;

    const bool proxyCompatible = (shouldBypassProxy(trimmed) == shouldBypassProxy(m_currentUri));
    if (engineActive && proxyCompatible && headersEqual(effectiveHeaders, m_currentHeaders)) {
        const QByteArray uriUtf8 = trimmed.toUtf8();
        const char* cmd[] = {"loadfile", uriUtf8.constData(), "append", nullptr};
        if (mpv_command_async(m_mpv, 0, cmd) >= 0) {
            m_appendedNext = true;
        }
    }
}

void MpvAudioEngine::clearNextMedia() {
    if (m_mpv && m_appendedNext) {
        const char* cmd[] = {"playlist-clear", nullptr};
        mpv_command_async(m_mpv, 0, cmd);
    }
    m_hasPendingNext = false;
    m_appendedNext = false;
    m_nextUri.clear();
    m_nextHeaders.clear();
}

void MpvAudioEngine::pause() {
    if (!m_mpv) {
        return;
    }
    int flag = 1;
    ++m_pauseInFlight;
    mpv_set_property_async(m_mpv, kReplyPause, "pause", MPV_FORMAT_FLAG, &flag);
    m_paused = true;
    if (m_state == PlaybackState::Playing || m_state == PlaybackState::Loading) {
        setState(PlaybackState::Paused);
    }
}

void MpvAudioEngine::resume() {
    if (!m_mpv) {
        return;
    }
    int flag = 0;
    ++m_pauseInFlight;
    mpv_set_property_async(m_mpv, kReplyPause, "pause", MPV_FORMAT_FLAG, &flag);
    m_paused = false;
    if (m_state == PlaybackState::Paused) {
        setState(m_fileLoaded ? PlaybackState::Playing : PlaybackState::Loading);
    }
}

void MpvAudioEngine::stop() {
    clearNextMedia();
    if (m_activeEntryId > 0) {
        m_minValidEntryId = std::max(m_minValidEntryId, m_activeEntryId + 1);
    } else if (m_lastSeenEntryId > 0) {
        m_minValidEntryId = std::max(m_minValidEntryId, m_lastSeenEntryId + 1);
    }
    m_activeEntryId = 0;
    m_expectingAppendedStart = false;
    m_fileLoaded = false;
    m_latestLoadReplyId = ++m_nextReplyId;
    m_currentUri.clear();
    m_currentHeaders.clear();
    m_paused = false;
    m_seekPending = false;
    m_seeksInFlight = 0;

    if (m_mpv) {
        clearHeaders();
        setPropertyStringAsync("start", "none");
        const char* cmd[] = {"stop", nullptr};
        mpv_command_async(m_mpv, 0, cmd);
    }

    clearBuffering();
    if (m_positionMs != 0) {
        m_positionMs = 0;
        emit positionChanged(0);
    }
    if (m_durationMs != 0) {
        m_durationMs = 0;
        emit durationChanged(0);
    }
    setState(PlaybackState::Stopped);
}

void MpvAudioEngine::seekMs(int64_t positionMs) {
    if (!m_mpv) {
        return;
    }
    const int64_t clamped = std::max<int64_t>(0, positionMs);
    m_seekPending = true;
    m_pendingSeekTargetMs = clamped;
    m_seekTimer.restart();
    ++m_seeksInFlight;
    if (m_positionMs != clamped) {
        m_positionMs = clamped;
        emit positionChanged(m_positionMs);
    }
    const QByteArray secStr = QString::number(static_cast<double>(clamped) / 1000.0, 'f', 3).toUtf8();
    const char* cmd[] = {"seek", secStr.constData(), "absolute+exact", nullptr};
    mpv_command_async(m_mpv, kReplySeek, cmd);
}

void MpvAudioEngine::setVolume(int percent) {
    m_volume = std::clamp(percent, 0, 100);
    if (!m_mpv) {
        return;
    }
    double vol = static_cast<double>(m_volume);
    mpv_set_property_async(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE, &vol);
}

void MpvAudioEngine::setSpeed(double speed) {
    if (!std::isfinite(speed)) {
        return;
    }
    m_speed = std::clamp(speed, 0.5, 2.0);
    if (!m_mpv) {
        return;
    }
    double spd = m_speed;
    mpv_set_property_async(m_mpv, 0, "speed", MPV_FORMAT_DOUBLE, &spd);
}

void MpvAudioEngine::setEqualizer(bool enabled, const std::array<int, 10>& gainsMb) {
    m_eqEnabled = enabled;
    m_eqGains = EqualizerModel::clampedGains(gainsMb);
    const std::string filter = m_eqEnabled ? EqualizerModel::buildMpvLavfiFilter(m_eqGains) : std::string{};
    m_activeFilter = QString::fromStdString(filter);

    if (!m_mpv) {
        return;
    }
    setPropertyStringAsync("af", filter.c_str());
}

void MpvAudioEngine::processMpvEvents() {
    if (m_wakeupState) {
        m_wakeupState->wakeupPending.store(false, std::memory_order_release);
    }

    while (m_mpv) {
        mpv_event* ev = mpv_wait_event(m_mpv, 0.0);
        if (!ev || ev->event_id == MPV_EVENT_NONE) {
            break;
        }

        switch (ev->event_id) {
            case MPV_EVENT_SET_PROPERTY_REPLY:
                if (ev->reply_userdata == kReplyPause && m_pauseInFlight > 0) {
                    --m_pauseInFlight;
                }
                break;

            case MPV_EVENT_COMMAND_REPLY:
                if (ev->reply_userdata == kReplySeek) {
                    if (m_seeksInFlight > 0) {
                        --m_seeksInFlight;
                    }
                    if (ev->error < 0 && m_seeksInFlight == 0) {
                        m_seekPending = false;
                    }
                } else if (ev->reply_userdata >= kLoadReplyBase) {
                    if (m_inFlightLoadReplaces > 0) {
                        --m_inFlightLoadReplaces;
                    }
                    if (ev->reply_userdata == m_latestLoadReplyId && ev->error < 0) {
                        clearBuffering();
                        m_activeEntryId = 0;
                        m_fileLoaded = false;
                        setState(PlaybackState::Error);
                        emit errorOccurred(QStringLiteral("libmpv loadfile failed: %1")
                                               .arg(QString::fromUtf8(mpv_error_string(ev->error))));
                    }
                }
                break;

            case MPV_EVENT_PLAYBACK_RESTART:
                if (m_seeksInFlight == 0) {
                    m_seekPending = false;
                }
                break;

            case MPV_EVENT_START_FILE: {
                const auto* sf = static_cast<const mpv_event_start_file*>(ev->data);
                const int64_t entryId = sf ? sf->playlist_entry_id : 0;
                if (entryId > m_lastSeenEntryId) {
                    m_lastSeenEntryId = entryId;
                }
                if (m_currentUri.isEmpty()) {
                    break;
                }
                if (m_inFlightLoadReplaces > 1) {
                    break;
                }
                if (entryId > 0 && entryId < m_minValidEntryId) {
                    break;
                }
                m_activeEntryId = entryId;
                m_expectingAppendedStart = false;
                m_fileLoaded = false;
                m_seekPending = false;
                m_seeksInFlight = 0;
                if (!m_paused && m_state != PlaybackState::Loading) {
                    setState(PlaybackState::Loading);
                }
                break;
            }

            case MPV_EVENT_FILE_LOADED:
                if (m_currentUri.isEmpty() || m_inFlightLoadReplaces > 1 || m_activeEntryId == 0) {
                    break;
                }
                m_fileLoaded = true;
                setPropertyStringAsync("start", "none");
                setState(m_paused ? PlaybackState::Paused : PlaybackState::Playing);
                break;

            case MPV_EVENT_END_FILE: {
                const auto* ef = static_cast<const mpv_event_end_file*>(ev->data);
                if (ef) {
                    handleEndFile(ef->playlist_entry_id, ef->reason, ef->error);
                }
                break;
            }

            case MPV_EVENT_PROPERTY_CHANGE: {
                const auto* prop = static_cast<const mpv_event_property*>(ev->data);
                if (prop) {
                    handlePropertyChange(prop->name, prop->format, prop->data);
                }
                break;
            }

            case MPV_EVENT_SHUTDOWN:
                clearBuffering();
                m_activeEntryId = 0;
                m_fileLoaded = false;
                setState(PlaybackState::Stopped);
                break;

            default:
                break;
        }
    }
}

void MpvAudioEngine::handleEndFile(int64_t entryId, int reason, int errorCode) {
    if (entryId > m_lastSeenEntryId) {
        m_lastSeenEntryId = entryId;
    }

    // Always drop stale END_FILE events belonging to replaced or stopped tracks.
    if (m_currentUri.isEmpty() || m_activeEntryId == 0 ||
        (entryId > 0 && entryId != m_activeEntryId)) {
        if (reason == MPV_END_FILE_REASON_STOP || reason == MPV_END_FILE_REASON_ERROR) {
            clearBuffering();
        }
        return;
    }

    m_activeEntryId = 0;
    m_fileLoaded = false;

    if (reason == MPV_END_FILE_REASON_STOP) {
        clearBuffering();
        return;
    }

    if (reason == MPV_END_FILE_REASON_QUIT || reason == MPV_END_FILE_REASON_REDIRECT) {
        clearBuffering();
        return;
    }

    if (reason == MPV_END_FILE_REASON_ERROR) {
        clearBuffering();
        const QString err = QStringLiteral("Playback error: %1")
                                .arg(QString::fromUtf8(mpv_error_string(errorCode)));
        setState(PlaybackState::Error);
        emit errorOccurred(err);
        return;
    }

    if (reason == MPV_END_FILE_REASON_EOF) {
        clearBuffering();
        if (m_hasPendingNext) {
            const QString nextUri = std::move(m_nextUri);
            const HttpHeaders nextHeaders = std::move(m_nextHeaders);
            const bool wasAppended = m_appendedNext;

            m_hasPendingNext = false;
            m_appendedNext = false;
            m_nextUri.clear();
            m_nextHeaders.clear();

            if (wasAppended) {
                // mpv seamlessly advances to the appended playlist item.
                m_currentUri = nextUri;
                m_currentHeaders = nextHeaders;
                m_expectingAppendedStart = true;
                if (m_positionMs != 0) {
                    m_positionMs = 0;
                    emit positionChanged(0);
                }
                if (m_durationMs != 0) {
                    m_durationMs = 0;
                    emit durationChanged(0);
                }
                setState(m_paused ? PlaybackState::Paused : PlaybackState::Loading);
                emit nextTrackStarted();
            } else {
                // Headers or proxy differed; safely swap before loading next track.
                loadUriReplace(nextUri, nextHeaders, 0);
                emit nextTrackStarted();
            }
            return;
        }

        setState(PlaybackState::Stopped);
        emit trackFinished();
    }
}

void MpvAudioEngine::handlePropertyChange(const char* name, int format, const void* data) {
    if (!name || !data) {
        return;
    }

    const std::string_view prop(name);
    if (prop == "time-pos" && format == MPV_FORMAT_DOUBLE) {
        if (m_activeEntryId == 0 && !m_fileLoaded) {
            return;
        }
        const int64_t ms = secondsToMs(*static_cast<const double*>(data));
        if (m_seekPending) {
            const bool landed = std::llabs(ms - m_pendingSeekTargetMs) <= 1500;
            const bool expired = m_seekTimer.isValid() && m_seekTimer.elapsed() >= 2500;
            if (!landed && !expired) {
                return;
            }
            m_seekPending = false;
        }
        if (ms != m_positionMs) {
            m_positionMs = ms;
            emit positionChanged(m_positionMs);
        }
    } else if (prop == "duration" && format == MPV_FORMAT_DOUBLE) {
        if (m_activeEntryId == 0 && !m_fileLoaded) {
            return;
        }
        const int64_t ms = secondsToMs(*static_cast<const double*>(data));
        if (ms != m_durationMs) {
            m_durationMs = ms;
            emit durationChanged(m_durationMs);
        }
    } else if (prop == "pause" && format == MPV_FORMAT_FLAG) {
        if (m_pauseInFlight > 0) {
            return;
        }
        const bool paused = (*static_cast<const int*>(data) != 0);
        m_paused = paused;
        if (m_state == PlaybackState::Playing && paused) {
            setState(PlaybackState::Paused);
        } else if (m_state == PlaybackState::Paused && !paused) {
            setState(m_fileLoaded ? PlaybackState::Playing : PlaybackState::Loading);
        }
    } else if (prop == "paused-for-cache" && format == MPV_FORMAT_FLAG) {
        const bool buffering = (*static_cast<const int*>(data) != 0);
        if (buffering != m_buffering) {
            m_buffering = buffering;
            emit bufferingChanged(m_buffering);
        }
    } else if (prop == "idle-active" && format == MPV_FORMAT_FLAG) {
        const bool idle = (*static_cast<const int*>(data) != 0);
        if (idle && m_state != PlaybackState::Loading && m_state != PlaybackState::Error &&
            !m_hasPendingNext && !m_expectingAppendedStart && m_inFlightLoadReplaces == 0 &&
            m_activeEntryId == 0) {
            clearBuffering();
            setState(PlaybackState::Stopped);
        }
    }
}

} // namespace arris
