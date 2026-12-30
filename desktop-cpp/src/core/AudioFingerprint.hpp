/*
 * AudioFingerprint.hpp — Native C++20 NetEase Cloud Music shazam_v2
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

#pragma once

#include <QByteArray>
#include <QString>

#include <vector>

namespace arris {

struct FingerprintResult {
    bool ok = false;
    QString audioFP;          // Base64 fingerprint ready for NetEase audio/match
    double durationSec = 0.0; // Adaptive form duration (e.g. 2, 3, 4, 6, 9, 12, 15)
    QString errorMessage;
};

class AudioFingerprint {
public:
    static constexpr int kSampleRate = 8000;

    // Resamples mono float32 PCM from srcRate to 8000 Hz (48 kHz point-sampled
    // every 6th sample; other rates linearly interpolated, matching reference).
    static std::vector<float> resampleTo8k(const std::vector<float>& pcm, int srcRate);

    // Generates NetEase shazam_v2 audioFP from 8 kHz mono float32 PCM (in [-1.0, 1.0]).
    // Automatically adapts clip length to supported NetEase durations (2, 3, 4, 6, 9, 12, 15 s),
    // padding with silence or slicing as needed.
    static FingerprintResult generateFrom8kMono(const std::vector<float>& pcm8k,
                                                double requestedDurationSec = 0.0);

    // Convenience overload taking raw little-endian float32 bytes at 8000 Hz mono.
    static FingerprintResult generateFrom8kF32Bytes(const QByteArray& f32le,
                                                    double requestedDurationSec = 0.0);
};

} // namespace arris
