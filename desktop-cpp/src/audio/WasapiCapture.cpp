#include "audio/WasapiCapture.hpp"
#include "audio/AudioCapture.hpp"

#include <QDeadlineTimer>
#include <QScopeGuard>

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <cstring>

namespace arris {
namespace {

using Microsoft::WRL::ComPtr;

// Use the mix format supplied by the endpoint. In particular, loopback does
// not guarantee that the device can deliver 8 kHz mono samples directly.
AVSampleFormat sampleFormat(const WAVEFORMATEX& format) {
    auto tag = format.wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE) {
        if (format.cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
            return AV_SAMPLE_FMT_NONE;
        }
        const auto& ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format);
        if (ext.SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) tag = WAVE_FORMAT_IEEE_FLOAT;
        if (ext.SubFormat == KSDATAFORMAT_SUBTYPE_PCM) tag = WAVE_FORMAT_PCM;
    }
    if (tag == WAVE_FORMAT_IEEE_FLOAT && format.wBitsPerSample == 32) return AV_SAMPLE_FMT_FLT;
    if (tag == WAVE_FORMAT_PCM) {
        switch (format.wBitsPerSample) {
        case 8: return AV_SAMPLE_FMT_U8;
        case 16: return AV_SAMPLE_FMT_S16;
        case 24: // Packed 24-bit samples are expanded below.
        case 32: return AV_SAMPLE_FMT_S32;
        }
    }
    return AV_SAMPLE_FMT_NONE;
}

} // namespace

WasapiCapture::WasapiCapture(bool loopback, int seconds)
    : m_loopback(loopback), m_seconds(seconds) {}

WasapiCapture::~WasapiCapture() {
    requestInterruption();
    wait();
}

void WasapiCapture::run() {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(result)) {
        result = record();
        CoUninitialize();
    }
    if (isInterruptionRequested()) return;
    if (FAILED(result)) {
        const auto detail = m_loopback ? QStringLiteral("请检查默认播放设备并播放声音")
                                       : QStringLiteral("请检查默认麦克风和 Windows 麦克风权限");
        emit failed(QStringLiteral("音频采集失败（0x%1），%2")
                        .arg(static_cast<quint32>(result), 8, 16, QLatin1Char('0')).arg(detail));
    } else {
        emit completed();
    }
}

HRESULT WasapiCapture::record() {
    ComPtr<IMMDeviceEnumerator> devices;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(devices.GetAddressOf()));
    if (FAILED(hr)) return hr;
    ComPtr<IMMDevice> device;
    hr = devices->GetDefaultAudioEndpoint(m_loopback ? eRender : eCapture, eMultimedia, &device);
    if (FAILED(hr)) return hr;
    ComPtr<IAudioClient> client;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void**>(client.GetAddressOf()));
    if (FAILED(hr)) return hr;
    WAVEFORMATEX* mix = nullptr;
    hr = client->GetMixFormat(&mix);
    if (FAILED(hr)) return hr;
    const auto freeMix = qScopeGuard([&] { CoTaskMemFree(mix); });
    const auto fmt = sampleFormat(*mix);
    if (fmt == AV_SAMPLE_FMT_NONE || !mix->nChannels || !mix->nSamplesPerSec ||
        mix->nBlockAlign != mix->nChannels * (mix->wBitsPerSample / 8)) {
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }

    AVChannelLayout source{};
    av_channel_layout_default(&source, mix->nChannels);
    const auto freeLayout = qScopeGuard([&] { av_channel_layout_uninit(&source); });
    AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
    SwrContext* swr = nullptr;
    const auto freeResampler = qScopeGuard([&] { swr_free(&swr); });
    if (swr_alloc_set_opts2(&swr, &mono, AV_SAMPLE_FMT_FLT, AudioCapture::kSampleRate,
                            &source, fmt, mix->nSamplesPerSec, 0, nullptr) < 0 ||
        swr_init(swr) < 0) {
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }

    const DWORD flags = m_loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0;
    constexpr REFERENCE_TIME bufferDuration = 100 * 10000; // 100 ms
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, bufferDuration, 0, mix, nullptr);
    if (FAILED(hr)) return hr;
    ComPtr<IAudioCaptureClient> capture;
    hr = client->GetService(IID_PPV_ARGS(capture.GetAddressOf()));
    if (FAILED(hr)) return hr;
    if (isInterruptionRequested()) return S_OK;
    hr = client->Start();
    if (FAILED(hr)) return hr;
    const auto stopClient = qScopeGuard([&] { client->Stop(); });

    // A newly opened endpoint may take a moment to deliver its first packet.
    // Count the recording from that packet, with a separate timeout for a
    // silent loopback device that produces no packets at all.
    QDeadlineTimer deadline(3000);
    const int total = m_seconds * AudioCapture::kSampleRate;
    int remaining = total;
    while (!isInterruptionRequested() && remaining > 0 && !deadline.hasExpired()) {
        UINT32 frames = 0;
        hr = capture->GetNextPacketSize(&frames);
        if (FAILED(hr)) return hr;
        if (!frames) {
            msleep(10);
            continue;
        }
        BYTE* data = nullptr;
        DWORD packetFlags = 0;
        hr = capture->GetBuffer(&data, &frames, &packetFlags, nullptr, nullptr);
        if (hr == AUDCLNT_S_BUFFER_EMPTY) continue;
        if (FAILED(hr)) return hr;

        const bool packed = mix->wBitsPerSample == 24;
        const qsizetype count = qsizetype(frames) * mix->nChannels;
        QByteArray input;
        if (packetFlags & AUDCLNT_BUFFERFLAGS_SILENT) {
            input.fill(fmt == AV_SAMPLE_FMT_U8 ? char(128) : 0, count * av_get_bytes_per_sample(fmt));
            data = reinterpret_cast<BYTE*>(input.data());
        } else if (packed && data) {
            input.fill(0, count * 4);
            for (qsizetype i = 0; i < count; ++i) {
                std::memcpy(input.data() + 4 * i + 1, data + 3 * i, 3);
            }
            data = reinterpret_cast<BYTE*>(input.data());
        }
        const int capacity = std::min(remaining, swr_get_out_samples(swr, frames));
        if (!data || capacity <= 0) {
            capture->ReleaseBuffer(frames);
            return E_FAIL;
        }
        QByteArray pcm(capacity * AudioCapture::kBytesPerSample, Qt::Uninitialized);
        auto* output = reinterpret_cast<uint8_t*>(pcm.data());
        const uint8_t* samples = data;
        const int produced = swr_convert(swr, &output, capacity, &samples, frames);
        hr = capture->ReleaseBuffer(frames);
        if (FAILED(hr)) return hr;
        if (produced < 0) return E_FAIL;
        if (produced > 0) {
            if (remaining == total) deadline.setRemainingTime(m_seconds * 1000 + 500);
            remaining -= produced;
            pcm.truncate(produced * AudioCapture::kBytesPerSample);
            emit pcmReady(pcm);
        }
    }
    return S_OK;
}

} // namespace arris
