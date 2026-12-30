#include "audio/WindowsMediaControls.hpp"

#include <QDebug>

#include <windows.h>
#include <roapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>

#include <algorithm>
#include <chrono>
#include <mutex>

namespace arris {
namespace {

using namespace winrt::Windows::Media;
using namespace std::chrono;

// WinRT can deliver a final callback on another thread during revocation.
// Serialize posting with detachment. The queued call itself is owned by Qt.
struct RequestTarget {
    std::mutex mutex;
    WindowsMediaControls* receiver = nullptr;

    template<typename Signal, typename... Args>
    void post(Signal signal, Args... args) {
        std::lock_guard lock(mutex);
        if (auto* target = receiver) {
            QMetaObject::invokeMethod(target, [=]() { (target->*signal)(args...); },
                                      Qt::QueuedConnection);
        }
    }
};

MediaPlaybackStatus statusFor(PlaybackState state) {
    switch (state) {
    case PlaybackState::Playing: return MediaPlaybackStatus::Playing;
    case PlaybackState::Paused: return MediaPlaybackStatus::Paused;
    case PlaybackState::Loading: return MediaPlaybackStatus::Changing;
    default: return MediaPlaybackStatus::Stopped;
    }
}

} // namespace

struct WindowsMediaControls::Impl {
    // Release WinRT objects before balancing RoInitialize on the GUI thread.
    struct Apartment {
        HRESULT result = RoInitialize(RO_INIT_SINGLETHREADED);
        ~Apartment() { if (SUCCEEDED(result)) RoUninitialize(); }
    } apartment;
    SystemMediaTransportControls controls{nullptr};
    std::shared_ptr<RequestTarget> target = std::make_shared<RequestTarget>();
    winrt::event_token buttons{}, seek{};
    int64_t durationMs = 0;
    int64_t positionMs = 0;
    bool canSeek = false;

    ~Impl() {
        {
            std::lock_guard lock(target->mutex);
            target->receiver = nullptr;
        }
        if (!controls) return;
        if (buttons) controls.ButtonPressed(buttons);
        if (seek) controls.PlaybackPositionChangeRequested(seek);
        publish([&] { controls.IsEnabled(false); });
    }

    template<typename Fn>
    void publish(Fn fn) {
        try {
            fn();
        } catch (const winrt::hresult_error& e) {
            // Losing the shell/window must never interrupt audio playback.
            qWarning("SMTC update failed (0x%08x)", static_cast<unsigned>(e.code().value));
        }
    }

    void updateTimeline() {
        publish([&] {
            SystemMediaTransportControlsTimelineProperties timeline;
            using TimeSpan = winrt::Windows::Foundation::TimeSpan;
            const auto end = milliseconds(std::clamp<int64_t>(
                durationMs, 0, duration_cast<milliseconds>(TimeSpan::max()).count()));
            timeline.StartTime(TimeSpan::zero());
            timeline.EndTime(end);
            timeline.MinSeekTime(TimeSpan::zero());
            timeline.MaxSeekTime(canSeek ? end : milliseconds::zero());
            timeline.Position(std::clamp(milliseconds(positionMs), milliseconds::zero(), end));
            controls.UpdateTimelineProperties(timeline);
        });
    }
};

WindowsMediaControls::WindowsMediaControls() = default;
WindowsMediaControls::~WindowsMediaControls() = default;

bool WindowsMediaControls::attachToWindow(quintptr windowId) {
    if (!windowId || m_impl) return false;
    try {
        auto impl = std::make_unique<Impl>();
        winrt::check_hresult(impl->apartment.result);
        auto factory = winrt::get_activation_factory<SystemMediaTransportControls,
                                                     ISystemMediaTransportControlsInterop>();
        winrt::check_hresult(factory->GetForWindow(reinterpret_cast<HWND>(windowId),
            winrt::guid_of<SystemMediaTransportControls>(), winrt::put_abi(impl->controls)));
        impl->controls.IsEnabled(false);
        const auto target = impl->target;
        target->receiver = this;
        impl->buttons = impl->controls.ButtonPressed([target](const auto&, const auto& args) {
            using Button = SystemMediaTransportControlsButton;
            switch (args.Button()) {
            case Button::Play: target->post(&MediaControls::playRequested); break;
            case Button::Pause: target->post(&MediaControls::pauseRequested); break;
            case Button::Stop: target->post(&MediaControls::stopRequested); break;
            case Button::Next: target->post(&MediaControls::nextRequested); break;
            case Button::Previous: target->post(&MediaControls::previousRequested); break;
            default: break;
            }
        });
        impl->seek = impl->controls.PlaybackPositionChangeRequested(
            [target](const auto&, const auto& args) {
                const auto pos = duration_cast<microseconds>(args.RequestedPlaybackPosition());
                target->post(&MediaControls::setPositionUsRequested, pos.count());
            });
        m_impl = std::move(impl);
        return true;
    } catch (const winrt::hresult_error& e) {
        qWarning("Windows media controls unavailable (0x%08x)", static_cast<unsigned>(e.code().value));
        return false;
    }
}

void WindowsMediaControls::updatePlaybackState(PlaybackState state) {
    if (!m_impl) return;
    m_impl->publish([&] { m_impl->controls.PlaybackStatus(statusFor(state)); });
    m_impl->updateTimeline();
}

void WindowsMediaControls::updateTrack(const SongItem& song, int64_t durationMs, const QString&) {
    if (!m_impl) return;
    m_impl->durationMs = durationMs;
    m_impl->positionMs = 0;
    m_impl->publish([&] {
        auto display = m_impl->controls.DisplayUpdater();
        display.ClearAll();
        display.Type(MediaPlaybackType::Music);
        auto music = display.MusicProperties();
        music.Title(song.nameQ().toStdWString());
        music.Artist(song.artistDisplay().toStdWString());
        music.AlbumTitle(song.albumDisplay().toStdWString());
        display.Update();
    });
    m_impl->updateTimeline();
}

void WindowsMediaControls::clearTrack() {
    if (!m_impl) return;
    m_impl->durationMs = m_impl->positionMs = 0;
    m_impl->publish([&] {
        auto display = m_impl->controls.DisplayUpdater();
        display.ClearAll();
        display.Update();
        m_impl->controls.PlaybackStatus(MediaPlaybackStatus::Closed);
        m_impl->controls.IsEnabled(false);
    });
}

void WindowsMediaControls::updateDurationMs(int64_t durationMs) {
    if (!m_impl || m_impl->durationMs == durationMs) return;
    m_impl->durationMs = durationMs;
    m_impl->updateTimeline();
}

void WindowsMediaControls::updatePositionMs(int64_t positionMs) {
    if (!m_impl) return;
    const bool newSecond = m_impl->positionMs / 1000 != positionMs / 1000;
    m_impl->positionMs = positionMs;
    if (newSecond) m_impl->updateTimeline();
}

void WindowsMediaControls::notifySeeked(int64_t positionMs) {
    if (!m_impl) return;
    m_impl->positionMs = positionMs;
    m_impl->updateTimeline();
}

void WindowsMediaControls::updateCapabilities(bool next, bool previous, bool play, bool pause, bool seek) {
    if (!m_impl) return;
    m_impl->publish([&] {
        auto& controls = m_impl->controls;
        controls.IsNextEnabled(next);
        controls.IsPreviousEnabled(previous);
        controls.IsPlayEnabled(play);
        controls.IsPauseEnabled(pause);
        controls.IsStopEnabled(play || pause);
        controls.IsEnabled(play || pause);
    });
    if (m_impl->canSeek != seek) {
        m_impl->canSeek = seek;
        m_impl->updateTimeline();
    }
}

} // namespace arris
