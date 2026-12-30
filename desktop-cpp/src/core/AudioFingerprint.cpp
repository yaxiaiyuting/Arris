/*
 * AudioFingerprint.cpp — Native C++20 NetEase Cloud Music shazam_v2
 * ("hyai_1.2.0_client_1.0.0") audio fingerprint generator.
 *
 * Clean-room C++20 port of the GPL-3.0 Go reference implementation:
 *   XiaoMengXinX/NeteaseCloudMusic-Audio-Recognize-Reverse
 *   https://github.com/XiaoMengXinX/NeteaseCloudMusic-Audio-Recognize-Reverse
 *
 * Copyright (C) 2026 Arris Desktop contributors
 * Based on NeteaseCloudMusic-Audio-Recognize-Reverse (GPL-3.0)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "core/AudioFingerprint.hpp"

#include <openssl/evp.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <numbers>
#include <string_view>
#include <utility>
#include <vector>

namespace arris {

namespace {

// DSP & serialization constants matching NetEase afp.wasm ("hyai_1.2.0_client_1.0.0").
constexpr int kFftLen = 2048;
constexpr int kHopLen = 160;
constexpr int kSpecBins = kFftLen / 2 + 1; // 1025
constexpr int kFreqLoBin = 25;             // 100 Hz / 3.90625 Hz
constexpr int kFreqHiBin = 1024;           // 4000 Hz (exclusive upper bin)
constexpr int kBandBins = kFreqHiBin - kFreqLoBin; // 999
constexpr int kNmsFreqRad = 30;
constexpr int kNmsTimeRad = 8;
constexpr int kFilterFreq = 10;
constexpr int kFilterTime = 5;

constexpr float kLogEps = 1.119209287026024e-06f;

constexpr std::string_view kVersionStr = "hyai_1.2.0_client_1.0.0";
constexpr std::string_view kFpVerTag = "FPVER";
constexpr std::string_view kPeakTag = "Peak";
constexpr std::array<uint8_t, 16> kAesKey = {
    '4', 'B', '9', '7', '2', '2', '1', 'F',
    '2', '7', 'F', '0', '2', '9', '0', '7'
};
constexpr size_t kAesBlockLen = 16;

// Supported NetEase /eapi/music/audio/match duration form buckets.
constexpr std::array<int, 7> kAdaptiveBuckets = {2, 3, 4, 6, 9, 12, 15};
constexpr double kAdaptiveTolerance = 1.0;
constexpr double kAdaptiveMaxSeconds = 16.0;
constexpr double kAdaptiveMinSeconds = 1.0;

// Non-fused arithmetic helpers (matching afp.wasm / Go reference barriers so
// FMA-capable targets produce bit-identical results).
inline float f32Barrier(float v) noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
    __asm__("" : "+x"(v));
    return v;
#elif (defined(__GNUC__) || defined(__clang__)) && defined(__aarch64__)
    __asm__("" : "+w"(v));
    return v;
#else
    volatile float tmp = v;
    return tmp;
#endif
}

inline double f64Barrier(double v) noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
    __asm__("" : "+x"(v));
    return v;
#elif (defined(__GNUC__) || defined(__clang__)) && defined(__aarch64__)
    __asm__("" : "+w"(v));
    return v;
#else
    volatile double tmp = v;
    return tmp;
#endif
}

inline float f32mul(float a, float b) noexcept { return f32Barrier(a * b); }
inline float f32add(float a, float b) noexcept { return f32Barrier(a + b); }
inline float f32sub(float a, float b) noexcept { return f32Barrier(a - b); }
inline float f32div(float a, float b) noexcept { return f32Barrier(a / b); }

inline double f64mul(double a, double b) noexcept { return f64Barrier(a * b); }
inline double f64add(double a, double b) noexcept { return f64Barrier(a + b); }
inline double f64sub(double a, double b) noexcept { return f64Barrier(a - b); }

struct ComplexF32 {
    float re = 0.0f;
    float im = 0.0f;
};

inline ComplexF32 cadd(ComplexF32 a, ComplexF32 b) noexcept {
    return {f32add(a.re, b.re), f32add(a.im, b.im)};
}

inline ComplexF32 csub(ComplexF32 a, ComplexF32 b) noexcept {
    return {f32sub(a.re, b.re), f32sub(a.im, b.im)};
}

inline ComplexF32 cmul(ComplexF32 a, ComplexF32 b) noexcept {
    const float rr = f32sub(f32mul(a.re, b.re), f32mul(a.im, b.im));
    const float ri = f32add(f32mul(a.re, b.im), f32mul(a.im, b.re));
    return {rr, ri};
}

// Forward-only power-of-two Cooley-Tukey FFT matching afp.wasm's embedded KISS FFT.
class KissFft {
public:
    explicit KissFft(int n) : m_n(n) {
        m_factors = factor(n);
        m_twiddles.resize(static_cast<size_t>(n));
        const double step = 2.0 * std::numbers::pi / static_cast<double>(n);
        for (int i = 0; i < n; ++i) {
            const double phase = -step * static_cast<double>(i);
            m_twiddles[static_cast<size_t>(i)] = {
                static_cast<float>(std::cos(phase)),
                static_cast<float>(std::sin(phase))
            };
        }
    }

    void exec(ComplexF32* out, const ComplexF32* in) const noexcept {
        work(out, in, 1, 1, 0);
    }

private:
    static std::vector<int> factor(int n) {
        std::vector<int> out;
        int p = 4;
        const int floorSqrt = static_cast<int>(std::floor(std::sqrt(static_cast<double>(n))));
        for (;;) {
            while (n % p != 0) {
                if (p == 4) {
                    p = 2;
                } else if (p == 2) {
                    p = 3;
                } else {
                    p += 2;
                }
                if (p > floorSqrt) {
                    p = n;
                }
            }
            n /= p;
            out.push_back(p);
            out.push_back(n);
            if (n <= 1) {
                return out;
            }
        }
    }

    void work(ComplexF32* fout,
              const ComplexF32* f,
              int fstride,
              int inStride,
              size_t factorIdx) const noexcept {
        const int p = m_factors[factorIdx];
        const int m = m_factors[factorIdx + 1];
        if (m == 1) {
            int fi = 0;
            for (int j = 0; j < p; ++j) {
                fout[j] = f[fi];
                fi += fstride * inStride;
            }
        } else {
            int fi = 0;
            for (int j = 0; j < p; ++j) {
                work(fout + j * m, f + fi, fstride * p, inStride, factorIdx + 2);
                fi += fstride * inStride;
            }
        }
        if (p == 2) {
            bfly2(fout, fstride, m);
        } else if (p == 4) {
            bfly4(fout, fstride, m);
        }
    }

    void bfly2(ComplexF32* fout, int fstride, int m) const noexcept {
        int tw = 0;
        for (int i = 0; i < m; ++i) {
            const ComplexF32 t = cmul(fout[i + m], m_twiddles[static_cast<size_t>(tw)]);
            tw += fstride;
            fout[i + m] = csub(fout[i], t);
            fout[i] = cadd(fout[i], t);
        }
    }

    void bfly4(ComplexF32* fout, int fstride, int m) const noexcept {
        int tw1 = 0;
        int tw2 = 0;
        int tw3 = 0;
        const int m2 = 2 * m;
        const int m3 = 3 * m;
        for (int i = 0; i < m; ++i) {
            const ComplexF32 s0 = cmul(fout[i + m], m_twiddles[static_cast<size_t>(tw1)]);
            const ComplexF32 s1 = cmul(fout[i + m2], m_twiddles[static_cast<size_t>(tw2)]);
            const ComplexF32 s2 = cmul(fout[i + m3], m_twiddles[static_cast<size_t>(tw3)]);
            const ComplexF32 s5 = csub(fout[i], s1);
            fout[i] = cadd(fout[i], s1);
            const ComplexF32 s3 = cadd(s0, s2);
            const ComplexF32 s4 = csub(s0, s2);
            fout[i + m2] = csub(fout[i], s3);
            tw1 += fstride;
            tw2 += fstride * 2;
            tw3 += fstride * 3;
            fout[i] = cadd(fout[i], s3);
            fout[i + m] = {f32add(s5.re, s4.im), f32sub(s5.im, s4.re)};
            fout[i + m3] = {f32sub(s5.re, s4.im), f32add(s5.im, s4.re)};
        }
    }

    int m_n = 0;
    std::vector<int> m_factors;
    std::vector<ComplexF32> m_twiddles;
};

const KissFft& sharedFft2048() {
    static const KissFft fft(kFftLen);
    return fft;
}

const std::array<float, kFftLen>& sharedHammingWindow() {
    static const std::array<float, kFftLen> win = [] {
        std::array<float, kFftLen> w{};
        for (int i = 0; i < kFftLen; ++i) {
            w[static_cast<size_t>(i)] = static_cast<float>(
                0.54 - 0.46 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) /
                                       static_cast<double>(kFftLen - 1)));
        }
        return w;
    }();
    return win;
}

// Reproduces musl float32 natural logf compiled into afp.wasm.
float logf32(float x) noexcept {
    constexpr float kLn2Hi = 0.6931381225585938f;
    constexpr float kLn2Lo = 9.05800061445916e-06f;
    constexpr float kLg1 = 0.6666666269302368f;
    constexpr float kLg2 = 0.40000972151756287f;
    constexpr float kLg3 = 0.2849878668785095f;
    constexpr float kLg4 = 0.24279078841209412f;

    uint32_t ix = std::bit_cast<uint32_t>(x);
    int32_t k = -127;
    if (ix < 0x00800000u || static_cast<int32_t>(ix) < 0) {
        if ((ix << 1) == 0u) {
            return -std::numeric_limits<float>::infinity();
        }
        if (static_cast<int32_t>(ix) < 0) {
            return std::numeric_limits<float>::quiet_NaN();
        }
        // Subnormal: scale up by 2^25
        k = -152;
        x = f32mul(x, 33554432.0f);
        ix = std::bit_cast<uint32_t>(x);
    } else if (ix > 0x7f7fffffu) {
        return x;
    } else if (ix == 0x3f800000u) {
        return 0.0f;
    }

    ix += 4913933u;
    const float dk = static_cast<float>(k + static_cast<int32_t>(ix >> 23));
    ix = (ix & 0x007fffffu) + 0x3f3504f3u;
    const float f = f32sub(std::bit_cast<float>(ix), 1.0f);
    const float s = f32div(f, f32add(f, 2.0f));
    const float z = f32mul(s, s);
    const float w = f32mul(z, z);
    const float t1 = f32mul(w, f32add(f32mul(w, kLg4), kLg2));
    const float t2 = f32mul(z, f32add(f32mul(w, kLg3), kLg1));
    const float r = f32add(t2, t1);
    const float hfsq = f32mul(f, f32mul(f, 0.5f));
    float inner = f32mul(s, f32add(hfsq, r));
    inner = f32add(f32mul(dk, kLn2Lo), inner);
    inner = f32sub(inner, hfsq);
    inner = f32add(inner, f);
    return f32add(f32mul(dk, kLn2Hi), inner);
}

struct Peak {
    int32_t bin = 0;
    int32_t frame = 0;
    float val = 0.0f;
};

// Computes frame-major power spectrogram (frames * 1025).
bool computeSpectrogram(const std::vector<float>& pcm,
                        std::vector<float>& specOut,
                        int& framesOut) {
    if (pcm.size() < static_cast<size_t>(kFftLen)) {
        return false;
    }
    const int frames = 1 + static_cast<int>((pcm.size() - static_cast<size_t>(kFftLen)) /
                                            static_cast<size_t>(kHopLen));
    specOut.resize(static_cast<size_t>(frames) * static_cast<size_t>(kSpecBins));

    const auto& fft = sharedFft2048();
    const auto& hamming = sharedHammingWindow();
    std::array<ComplexF32, kFftLen> buf{};
    std::array<ComplexF32, kFftLen> out{};

    for (int f = 0; f < frames; ++f) {
        const size_t base = static_cast<size_t>(f) * static_cast<size_t>(kHopLen);
        for (int i = 0; i < kFftLen; ++i) {
            buf[static_cast<size_t>(i)] = {
                f32mul(pcm[base + static_cast<size_t>(i)], hamming[static_cast<size_t>(i)]),
                0.0f
            };
        }
        fft.exec(out.data(), buf.data());
        const size_t row = static_cast<size_t>(f) * static_cast<size_t>(kSpecBins);
        for (int b = 0; b < kSpecBins; ++b) {
            const float re = out[static_cast<size_t>(b)].re;
            const float im = out[static_cast<size_t>(b)].im;
            specOut[row + static_cast<size_t>(b)] = f32add(f32mul(re, re), f32mul(im, im));
        }
    }

    framesOut = frames;
    return true;
}

// Runs the exact afp.wasm peak-picking pipeline on the power spectrogram.
std::vector<Peak> extractPeaks(const std::vector<float>& spec, int frames) {
    const size_t total = static_cast<size_t>(kBandBins) * static_cast<size_t>(frames);
    std::vector<float> mat(total);

    size_t idx = 0;
    for (int b = 0; b < kBandBins; ++b) {
        const size_t off = static_cast<size_t>(b + kFreqLoBin);
        for (int f = 0; f < frames; ++f) {
            const float p = spec[static_cast<size_t>(f) * static_cast<size_t>(kSpecBins) + off];
            mat[idx++] = static_cast<float>(std::sqrt(static_cast<double>(p)));
        }
    }

    double sum = 0.0;
    for (size_t i = 0; i < total; ++i) {
        float v = mat[i];
        if (v < kLogEps) {
            v = kLogEps;
        }
        const float l = logf32(v);
        mat[i] = l;
        sum += static_cast<double>(l);
    }
    const float mean = static_cast<float>(sum / static_cast<double>(total));
    for (size_t i = 0; i < total; ++i) {
        mat[i] = f32sub(mat[i], mean);
    }

    // 1. 3x3 local maxima (advancing by 2 frames after a peak, matching afp.wasm).
    std::vector<Peak> peaks;
    peaks.reserve(static_cast<size_t>(frames) * 4);
    for (int b = 0; b < kBandBins; ++b) {
        const int b0 = std::max(0, b - 1);
        const int b1 = std::min(kBandBins, b + 2);
        const size_t row = static_cast<size_t>(b) * static_cast<size_t>(frames);
        for (int f = 0; f < frames;) {
            const float c = mat[row + static_cast<size_t>(f)];
            const int f0 = std::max(0, f - 1);
            const int f1 = std::min(frames, f + 2);
            bool hasHigher = false;
            for (int bb = b0; bb < b1 && !hasHigher; ++bb) {
                const size_t r = static_cast<size_t>(bb) * static_cast<size_t>(frames);
                for (int ff = f0; ff < f1; ++ff) {
                    if (mat[r + static_cast<size_t>(ff)] > c) {
                        hasHigher = true;
                        break;
                    }
                }
            }
            if (!hasHigher) {
                peaks.push_back({static_cast<int32_t>(b), static_cast<int32_t>(f), c});
                f += 2;
            } else {
                ++f;
            }
        }
    }

    // 2. Interference filter (+-10 bins / +-5 frames).
    size_t writeIdx = 0;
    for (const Peak& p : peaks) {
        const float c = p.val;
        if (c <= 0.0f) {
            continue;
        }
        const int b0 = std::max(0, static_cast<int>(p.bin) - kFilterFreq);
        const int b1 = std::min(kBandBins, static_cast<int>(p.bin) + kFilterFreq + 1);
        const int f0 = std::max(0, static_cast<int>(p.frame) - kFilterTime);
        const int f1 = std::min(frames, static_cast<int>(p.frame) + kFilterTime + 1);
        float neighborhoodSum = 0.0f;
        int count = 0;
        for (int bb = b0; bb < b1; ++bb) {
            const size_t r = static_cast<size_t>(bb) * static_cast<size_t>(frames);
            for (int ff = f0; ff < f1; ++ff) {
                neighborhoodSum = f32add(neighborhoodSum, mat[r + static_cast<size_t>(ff)]);
                ++count;
            }
        }
        const float m = f32div(neighborhoodSum, static_cast<float>(count));
        if (m > 2.0f || f32sub(c, m) > 1.0f) {
            peaks[writeIdx++] = p;
        }
    }
    peaks.resize(writeIdx);

    // 3. Rival-maximum suppression (+-30 bins / +-8 frames).
    writeIdx = 0;
    for (const Peak& p : peaks) {
        const float c = p.val;
        const int b0 = std::max(0, static_cast<int>(p.bin) - kNmsFreqRad);
        const int b1 = std::min(kBandBins, static_cast<int>(p.bin) + kNmsFreqRad + 1);
        const int f0 = std::max(0, static_cast<int>(p.frame) - kNmsTimeRad);
        const int f1 = std::min(frames, static_cast<int>(p.frame) + kNmsTimeRad + 1);
        bool shadowed = false;
        for (int bb = b0; bb < b1 && !shadowed; ++bb) {
            const size_t r = static_cast<size_t>(bb) * static_cast<size_t>(frames);
            for (int ff = f0; ff < f1; ++ff) {
                if (mat[r + static_cast<size_t>(ff)] > c) {
                    shadowed = true;
                    break;
                }
            }
        }
        if (!shadowed) {
            peaks[writeIdx++] = {p.bin + static_cast<int32_t>(kFreqLoBin), p.frame, c};
        }
    }
    peaks.resize(writeIdx);

    std::stable_sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) {
        if (a.frame != b.frame) {
            return a.frame < b.frame;
        }
        return a.bin < b.bin;
    });
    return peaks;
}

inline void appendU32Le(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xffu));
}

inline void appendF32Le(std::vector<uint8_t>& out, float v) {
    appendU32Le(out, std::bit_cast<uint32_t>(v));
}

inline void appendStr(std::vector<uint8_t>& out, std::string_view s) {
    for (char ch : s) {
        out.push_back(static_cast<uint8_t>(ch));
    }
}

std::vector<uint8_t> buildPlaintext(const std::vector<Peak>& peaks, float durationSec) {
    std::vector<uint8_t> b;
    b.reserve(128 + peaks.size() * 12);
    appendU32Le(b, static_cast<uint32_t>(kVersionStr.size()));
    appendStr(b, kVersionStr);
    appendU32Le(b, 0u);
    appendF32Le(b, 0.0f);
    appendF32Le(b, durationSec);
    appendStr(b, kFpVerTag);
    appendU32Le(b, static_cast<uint32_t>(kVersionStr.size()));
    appendStr(b, kVersionStr);
    appendStr(b, kPeakTag);
    appendU32Le(b, static_cast<uint32_t>(peaks.size()));
    for (const Peak& p : peaks) {
        appendU32Le(b, static_cast<uint32_t>(p.bin));
        appendU32Le(b, static_cast<uint32_t>(p.frame));
        appendF32Le(b, p.val);
    }
    return b;
}

struct EvpCipherCtxDeleter {
    void operator()(EVP_CIPHER_CTX* p) const noexcept { EVP_CIPHER_CTX_free(p); }
};
using EvpCipherCtxPtr = std::unique_ptr<EVP_CIPHER_CTX, EvpCipherCtxDeleter>;

bool encryptFingerprint(const std::vector<uint8_t>& plain,
                        QByteArray& outCipher,
                        QString& errorOut) {
    // 1. Zlib deflate (level 6, windowBits 15, memLevel 8, default strategy).
    z_stream zs{};
    if (deflateInit2(&zs, 6, Z_DEFLATED, 15, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        errorOut = QStringLiteral("zlib deflateInit2 failed");
        return false;
    }

    const uLong bound = deflateBound(&zs, static_cast<uLong>(plain.size()));
    std::vector<uint8_t> compressed(static_cast<size_t>(bound) + kAesBlockLen);
    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(plain.data()));
    zs.avail_in = static_cast<uInt>(plain.size());
    zs.next_out = reinterpret_cast<Bytef*>(compressed.data());
    zs.avail_out = static_cast<uInt>(bound);

    const int rc = deflate(&zs, Z_FINISH);
    const size_t compLen = static_cast<size_t>(zs.total_out);
    deflateEnd(&zs);
    if (rc != Z_STREAM_END) {
        errorOut = QStringLiteral("zlib deflate failed");
        return false;
    }

    // 2. PKCS#7 padding to 16-byte AES block boundary.
    const size_t pad = kAesBlockLen - (compLen % kAesBlockLen);
    compressed.resize(compLen + pad);
    for (size_t i = 0; i < pad; ++i) {
        compressed[compLen + i] = static_cast<uint8_t>(pad);
    }

    // 3. AES-128-ECB encryption.
    EvpCipherCtxPtr ctx(EVP_CIPHER_CTX_new());
    if (!ctx) {
        errorOut = QStringLiteral("Failed to allocate OpenSSL EVP_CIPHER_CTX");
        return false;
    }
    if (EVP_EncryptInit_ex(ctx.get(), EVP_aes_128_ecb(), nullptr, kAesKey.data(), nullptr) != 1) {
        errorOut = QStringLiteral("OpenSSL EVP_EncryptInit_ex failed");
        return false;
    }
    EVP_CIPHER_CTX_set_padding(ctx.get(), 0);

    outCipher.resize(static_cast<qsizetype>(compressed.size()));
    int outLen1 = 0;
    int outLen2 = 0;
    if (EVP_EncryptUpdate(ctx.get(),
                          reinterpret_cast<unsigned char*>(outCipher.data()),
                          &outLen1,
                          compressed.data(),
                          static_cast<int>(compressed.size())) != 1) {
        errorOut = QStringLiteral("OpenSSL EVP_EncryptUpdate failed");
        return false;
    }
    if (EVP_EncryptFinal_ex(ctx.get(),
                            reinterpret_cast<unsigned char*>(outCipher.data()) + outLen1,
                            &outLen2) != 1) {
        errorOut = QStringLiteral("OpenSSL EVP_EncryptFinal_ex failed");
        return false;
    }
    outCipher.resize(static_cast<qsizetype>(outLen1 + outLen2));
    return true;
}

struct AdaptiveChoice {
    bool ok = false;
    double usedSec = 0.0;
    int formDuration = 0;
    QString errorMessage;
};

AdaptiveChoice chooseAdaptiveLength(double sec) {
    AdaptiveChoice res;
    if (std::isnan(sec) || std::isinf(sec)) {
        res.errorMessage = QStringLiteral("Invalid audio duration");
        return res;
    }
    if (sec < kAdaptiveMinSeconds) {
        res.errorMessage = QStringLiteral(
            "Audio too short: need at least 1.0 s (1.5 s or more recommended)");
        return res;
    }

    // Keep full clip when within +-1.0 s of any supported bucket; ties prefer larger bucket.
    int best = 0;
    double bestDiff = std::numeric_limits<double>::infinity();
    for (int b : kAdaptiveBuckets) {
        const double d = std::abs(static_cast<double>(b) - sec);
        if (d <= kAdaptiveTolerance && d <= bestDiff) {
            best = b;
            bestDiff = d;
        }
    }
    if (best != 0) {
        res.ok = true;
        res.usedSec = sec;
        res.formDuration = best;
        return res;
    }

    // Beyond the largest tolerance range: truncate to 16.0 s (form bucket 15).
    if (sec > kAdaptiveMaxSeconds) {
        res.ok = true;
        res.usedSec = kAdaptiveMaxSeconds;
        res.formDuration = kAdaptiveBuckets.back();
        return res;
    }

    // Inside a gap between adjacent buckets (e.g. 7..8 s): move minimum amount; ties pad.
    int lowerF = 0;
    int upperF = 0;
    double lowerTarget = 0.0;
    double upperTarget = 0.0;
    for (int b : kAdaptiveBuckets) {
        if (static_cast<double>(b) + kAdaptiveTolerance < sec) {
            lowerF = b;
            lowerTarget = static_cast<double>(b) + kAdaptiveTolerance;
        }
        if (static_cast<double>(b) - kAdaptiveTolerance > sec && upperF == 0) {
            upperF = b;
            upperTarget = static_cast<double>(b) - kAdaptiveTolerance;
        }
    }
    if (lowerF == 0 || upperF == 0) {
        res.ok = true;
        res.usedSec = kAdaptiveMaxSeconds;
        res.formDuration = kAdaptiveBuckets.back();
        return res;
    }

    res.ok = true;
    if (upperTarget - sec <= sec - lowerTarget) {
        res.usedSec = upperTarget;
        res.formDuration = upperF;
    } else {
        res.usedSec = lowerTarget;
        res.formDuration = lowerF;
    }
    return res;
}

} // namespace

std::vector<float> AudioFingerprint::resampleTo8k(const std::vector<float>& pcm, int srcRate) {
    if (pcm.empty() || srcRate <= 0) {
        return {};
    }
    if (srcRate == kSampleRate) {
        return pcm;
    }

    const double step = static_cast<double>(srcRate) / static_cast<double>(kSampleRate);
    const size_t n = static_cast<size_t>(std::floor(
        (static_cast<double>(pcm.size()) * static_cast<double>(kSampleRate)) /
            static_cast<double>(srcRate) +
        1e-9));
    if (n == 0) {
        return {};
    }

    std::vector<float> out(n, 0.0f);
    for (size_t i = 0; i < n; ++i) {
        const double pos = f64mul(static_cast<double>(i), step);
        const size_t k = static_cast<size_t>(pos);
        if (k >= pcm.size()) {
            break;
        }
        const float frac = static_cast<float>(f64sub(pos, static_cast<double>(k)));
        if (frac == 0.0f || k + 1 >= pcm.size()) {
            out[i] = pcm[k];
        } else {
            out[i] = f32add(f32mul(pcm[k], f32sub(1.0f, frac)), f32mul(pcm[k + 1], frac));
        }
    }
    return out;
}

FingerprintResult AudioFingerprint::generateFrom8kMono(const std::vector<float>& pcm8k,
                                                       double requestedDurationSec) {
    FingerprintResult result;
    if (pcm8k.empty()) {
        result.errorMessage = QStringLiteral("Audio buffer is empty");
        return result;
    }
    if (std::isnan(requestedDurationSec) || std::isinf(requestedDurationSec)) {
        result.errorMessage = QStringLiteral("Invalid requested duration");
        return result;
    }

    const double availableSec =
        static_cast<double>(pcm8k.size()) / static_cast<double>(kSampleRate);
    double reqSec = requestedDurationSec;
    if (reqSec <= 0.0 || reqSec > availableSec) {
        reqSec = availableSec;
    }

    const AdaptiveChoice choice = chooseAdaptiveLength(reqSec);
    if (!choice.ok) {
        result.errorMessage = choice.errorMessage;
        return result;
    }

    const size_t targetSamples =
        static_cast<size_t>(std::llround(choice.usedSec * static_cast<double>(kSampleRate)));
    if (targetSamples < static_cast<size_t>(kFftLen)) {
        result.errorMessage = QStringLiteral("Audio too short for FFT window");
        return result;
    }

    // Copy available prefix and zero-pad if adaptive length extended the clip.
    std::vector<float> window(targetSamples, 0.0f);
    const size_t copyCount = std::min(targetSamples, pcm8k.size());
    std::copy_n(pcm8k.begin(), copyCount, window.begin());

    std::vector<float> spec;
    int frames = 0;
    if (!computeSpectrogram(window, spec, frames)) {
        result.errorMessage = QStringLiteral("Failed to compute spectrogram");
        return result;
    }

    const std::vector<Peak> peaks = extractPeaks(spec, frames);
    const float embeddedDuration =
        static_cast<float>(targetSamples) / static_cast<float>(kSampleRate);
    const std::vector<uint8_t> plaintext = buildPlaintext(peaks, embeddedDuration);

    QByteArray cipher;
    QString err;
    if (!encryptFingerprint(plaintext, cipher, err)) {
        result.errorMessage = err;
        return result;
    }

    result.ok = true;
    result.audioFP = QString::fromLatin1(cipher.toBase64());
    result.durationSec = static_cast<double>(choice.formDuration);
    return result;
}

FingerprintResult AudioFingerprint::generateFrom8kF32Bytes(const QByteArray& f32le,
                                                           double requestedDurationSec) {
    const size_t sampleCount = static_cast<size_t>(f32le.size()) / sizeof(float);
    std::vector<float> pcm(sampleCount);
    const auto* bytes = reinterpret_cast<const uint8_t*>(f32le.constData());
    for (size_t i = 0; i < sampleCount; ++i) {
        const size_t off = i * 4;
        const uint32_t bits = static_cast<uint32_t>(bytes[off]) |
                              (static_cast<uint32_t>(bytes[off + 1]) << 8) |
                              (static_cast<uint32_t>(bytes[off + 2]) << 16) |
                              (static_cast<uint32_t>(bytes[off + 3]) << 24);
        pcm[i] = std::bit_cast<float>(bits);
    }
    return generateFrom8kMono(pcm, requestedDurationSec);
}

} // namespace arris
