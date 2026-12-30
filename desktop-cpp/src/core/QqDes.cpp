#include "QqDes.hpp"

#include <zlib.h>

#include <array>
#include <cstring>

namespace arris::qqdes {
namespace {

constexpr uint32_t kMaskHigh28 = 0xFFFFFFF0u;

constexpr std::array<std::array<uint8_t, 64>, 8> kSBox = {{
    // S1
    {{
        14, 4, 13, 1, 2, 15, 11, 8, 3, 10, 6, 12, 5, 9, 0, 7,
        0, 15, 7, 4, 14, 2, 13, 1, 10, 6, 12, 11, 9, 5, 3, 8,
        4, 1, 14, 8, 13, 6, 2, 11, 15, 12, 9, 7, 3, 10, 5, 0,
        15, 12, 8, 2, 4, 9, 1, 7, 5, 11, 3, 14, 10, 0, 6, 13,
    }},
    // S2
    {{
        15, 1, 8, 14, 6, 11, 3, 4, 9, 7, 2, 13, 12, 0, 5, 10,
        3, 13, 4, 7, 15, 2, 8, 15, 12, 0, 1, 10, 6, 9, 11, 5,
        0, 14, 7, 11, 10, 4, 13, 1, 5, 8, 12, 6, 9, 3, 2, 15,
        13, 8, 10, 1, 3, 15, 4, 2, 11, 6, 7, 12, 0, 5, 14, 9,
    }},
    // S3
    {{
        10, 0, 9, 14, 6, 3, 15, 5, 1, 13, 12, 7, 11, 4, 2, 8,
        13, 7, 0, 9, 3, 4, 6, 10, 2, 8, 5, 14, 12, 11, 15, 1,
        13, 6, 4, 9, 8, 15, 3, 0, 11, 1, 2, 12, 5, 10, 14, 7,
        1, 10, 13, 0, 6, 9, 8, 7, 4, 15, 14, 3, 11, 5, 2, 12,
    }},
    // S4
    {{
        7, 13, 14, 3, 0, 6, 9, 10, 1, 2, 8, 5, 11, 12, 4, 15,
        13, 8, 11, 5, 6, 15, 0, 3, 4, 7, 2, 12, 1, 10, 14, 9,
        10, 6, 9, 0, 12, 11, 7, 13, 15, 1, 3, 14, 5, 2, 8, 4,
        3, 15, 0, 6, 10, 10, 13, 8, 9, 4, 5, 11, 12, 7, 2, 14,
    }},
    // S5
    {{
        2, 12, 4, 1, 7, 10, 11, 6, 8, 5, 3, 15, 13, 0, 14, 9,
        14, 11, 2, 12, 4, 7, 13, 1, 5, 0, 15, 10, 3, 9, 8, 6,
        4, 2, 1, 11, 10, 13, 7, 8, 15, 9, 12, 5, 6, 3, 0, 14,
        11, 8, 12, 7, 1, 14, 2, 13, 6, 15, 0, 9, 10, 4, 5, 3,
    }},
    // S6
    {{
        12, 1, 10, 15, 9, 2, 6, 8, 0, 13, 3, 4, 14, 7, 5, 11,
        10, 15, 4, 2, 7, 12, 9, 5, 6, 1, 13, 14, 0, 11, 3, 8,
        9, 14, 15, 5, 2, 8, 12, 3, 7, 0, 4, 10, 1, 13, 11, 6,
        4, 3, 2, 12, 9, 5, 15, 10, 11, 14, 1, 7, 6, 0, 8, 13,
    }},
    // S7
    {{
        4, 11, 2, 14, 15, 0, 8, 13, 3, 12, 9, 7, 5, 10, 6, 1,
        13, 0, 11, 7, 4, 9, 1, 10, 14, 3, 5, 12, 2, 15, 8, 6,
        1, 4, 11, 13, 12, 3, 7, 14, 10, 15, 6, 8, 0, 5, 9, 2,
        6, 11, 13, 8, 1, 4, 10, 7, 9, 5, 0, 15, 14, 2, 3, 12,
    }},
    // S8
    {{
        13, 2, 8, 4, 6, 15, 11, 1, 10, 9, 3, 14, 5, 0, 12, 7,
        1, 15, 13, 8, 10, 3, 7, 4, 12, 5, 6, 11, 0, 14, 9, 2,
        7, 11, 4, 1, 9, 12, 14, 2, 0, 6, 10, 13, 15, 3, 5, 8,
        2, 1, 14, 7, 4, 10, 8, 13, 15, 12, 9, 0, 3, 5, 6, 11,
    }},
}};

constexpr std::array<uint8_t, 16> kRoundShift = {
    1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1
};

// PC-1 C-half (0-based from MSB) — identical to standard DES.
constexpr std::array<uint8_t, 28> kKeyPermC = {
    56, 48, 40, 32, 24, 16, 8, 0, 57, 49, 41, 33, 25, 17, 9, 1,
    58, 50, 42, 34, 26, 18, 10, 2, 59, 51, 43, 35,
};

// PC-1 D-half — identical to standard DES.
constexpr std::array<uint8_t, 28> kKeyPermD = {
    62, 54, 46, 38, 30, 22, 14, 6, 61, 53, 45, 37, 29, 21, 13, 5,
    60, 52, 44, 36, 28, 20, 12, 4, 27, 19, 11, 3,
};

// PC-2 table — identical to standard DES; the QQ quirk is the `- 27` offset in keySchedule().
constexpr std::array<uint8_t, 48> kKeyCompression = {
    13, 16, 10, 23, 0, 4, 2, 27, 14, 5, 20, 9, 22, 18, 11, 3,
    25, 7, 15, 6, 26, 19, 12, 1, 40, 51, 30, 36, 46, 54, 29, 39,
    50, 44, 32, 47, 43, 48, 38, 55, 33, 52, 45, 41, 49, 35, 28, 31,
};

using RoundKey = std::array<uint8_t, 6>;
using KeySchedule = std::array<RoundKey, 16>;

struct Halves {
    uint32_t s0 = 0;
    uint32_t s1 = 0;
};

struct TripleSchedule {
    KeySchedule first{};
    KeySchedule second{};
    KeySchedule third{};
};

constexpr uint32_t readLe32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

constexpr uint32_t sboxBit(uint32_t a) noexcept {
    return (a & 32u) | ((a & 31u) >> 1) | ((a & 1u) << 4);
}

Halves initialPermutation(const uint8_t* input) noexcept {
    const uint32_t v0 = readLe32(input);
    const uint32_t v1 = readLe32(input + 4);

    const uint32_t s0 =
        (((v1 >> 6) & 1u) << 0x1Fu) |
        (((v1 >> 0xEu) & 1u) << 0x1Eu) |
        (((v1 >> 0x16u) & 1u) << 0x1Du) |
        (((v1 >> 0x1Eu) & 1u) << 0x1Cu) |
        (((v0 >> 6) & 1u) << 0x1Bu) |
        (((v0 >> 0xEu) & 1u) << 0x1Au) |
        (((v0 >> 0x16u) & 1u) << 0x19u) |
        (((v0 >> 0x1Eu) & 1u) << 0x18u) |
        (((v1 >> 4) & 1u) << 0x17u) |
        (((v1 >> 0xCu) & 1u) << 0x16u) |
        (((v1 >> 0x14u) & 1u) << 0x15u) |
        (((v1 >> 0x1Cu) & 1u) << 0x14u) |
        (((v0 >> 4) & 1u) << 0x13u) |
        (((v0 >> 0xCu) & 1u) << 0x12u) |
        (((v0 >> 0x14u) & 1u) << 0x11u) |
        (((v0 >> 0x1Cu) & 1u) << 0x10u) |
        (((v1 >> 2) & 1u) << 0xFu) |
        (((v1 >> 0xAu) & 1u) << 0xEu) |
        (((v1 >> 0x12u) & 1u) << 0xDu) |
        (((v1 >> 0x1Au) & 1u) << 0xCu) |
        (((v0 >> 2) & 1u) << 0xBu) |
        (((v0 >> 0xAu) & 1u) << 0xAu) |
        (((v0 >> 0x12u) & 1u) << 9u) |
        (((v0 >> 0x1Au) & 1u) << 8u) |
        (((v1 >> 0) & 1u) << 7u) |
        (((v1 >> 8) & 1u) << 6u) |
        (((v1 >> 0x10u) & 1u) << 5u) |
        (((v1 >> 0x18u) & 1u) << 4u) |
        (((v0 >> 0) & 1u) << 3u) |
        (((v0 >> 8) & 1u) << 2u) |
        (((v0 >> 0x10u) & 1u) << 1u) |
        ((v0 >> 0x18u) & 1u);

    const uint32_t s1 =
        (((v1 >> 7) & 1u) << 0x1Fu) |
        (((v1 >> 0xFu) & 1u) << 0x1Eu) |
        (((v1 >> 0x17u) & 1u) << 0x1Du) |
        (((v1 >> 0x1Fu) & 1u) << 0x1Cu) |
        (((v0 >> 7) & 1u) << 0x1Bu) |
        (((v0 >> 0xFu) & 1u) << 0x1Au) |
        (((v0 >> 0x17u) & 1u) << 0x19u) |
        (((v0 >> 0x1Fu) & 1u) << 0x18u) |
        (((v1 >> 5) & 1u) << 0x17u) |
        (((v1 >> 0xDu) & 1u) << 0x16u) |
        (((v1 >> 0x15u) & 1u) << 0x15u) |
        (((v1 >> 0x1Du) & 1u) << 0x14u) |
        (((v0 >> 5) & 1u) << 0x13u) |
        (((v0 >> 0xDu) & 1u) << 0x12u) |
        (((v0 >> 0x15u) & 1u) << 0x11u) |
        (((v0 >> 0x1Du) & 1u) << 0x10u) |
        (((v1 >> 3) & 1u) << 0xFu) |
        (((v1 >> 0xBu) & 1u) << 0xEu) |
        (((v1 >> 0x13u) & 1u) << 0xDu) |
        (((v1 >> 0x1Bu) & 1u) << 0xCu) |
        (((v0 >> 3) & 1u) << 0xBu) |
        (((v0 >> 0xBu) & 1u) << 0xAu) |
        (((v0 >> 0x13u) & 1u) << 9u) |
        (((v0 >> 0x1Bu) & 1u) << 8u) |
        (((v1 >> 1) & 1u) << 7u) |
        (((v1 >> 9) & 1u) << 6u) |
        (((v1 >> 0x11u) & 1u) << 5u) |
        (((v1 >> 0x19u) & 1u) << 4u) |
        (((v0 >> 1) & 1u) << 3u) |
        (((v0 >> 9) & 1u) << 2u) |
        (((v0 >> 0x11u) & 1u) << 1u) |
        ((v0 >> 0x19u) & 1u);

    return Halves{s0, s1};
}

void inversePermutation(Halves h, uint8_t* data) noexcept {
    const uint32_t s0 = h.s0;
    const uint32_t s1 = h.s1;

    data[7] = static_cast<uint8_t>(
        (((s1 >> 0x1Cu) & 1u) << 7u) | (((s0 >> 0x1Cu) & 1u) << 6u) |
        (((s1 >> 0x14u) & 1u) << 5u) | (((s0 >> 0x14u) & 1u) << 4u) |
        (((s1 >> 0xCu) & 1u) << 3u)  | (((s0 >> 0xCu) & 1u) << 2u)  |
        (((s1 >> 4u) & 1u) << 1u)    | ((s0 >> 4u) & 1u));
    data[6] = static_cast<uint8_t>(
        (((s1 >> 0x1Du) & 1u) << 7u) | (((s0 >> 0x1Du) & 1u) << 6u) |
        (((s1 >> 0x15u) & 1u) << 5u) | (((s0 >> 0x15u) & 1u) << 4u) |
        (((s1 >> 0xDu) & 1u) << 3u)  | (((s0 >> 0xDu) & 1u) << 2u)  |
        (((s1 >> 5u) & 1u) << 1u)    | ((s0 >> 5u) & 1u));
    data[5] = static_cast<uint8_t>(
        (((s1 >> 0x1Eu) & 1u) << 7u) | (((s0 >> 0x1Eu) & 1u) << 6u) |
        (((s1 >> 0x16u) & 1u) << 5u) | (((s0 >> 0x16u) & 1u) << 4u) |
        (((s1 >> 0xEu) & 1u) << 3u)  | (((s0 >> 0xEu) & 1u) << 2u)  |
        (((s1 >> 6u) & 1u) << 1u)    | ((s0 >> 6u) & 1u));
    data[4] = static_cast<uint8_t>(
        (((s1 >> 0x1Fu) & 1u) << 7u) | (((s0 >> 0x1Fu) & 1u) << 6u) |
        (((s1 >> 0x17u) & 1u) << 5u) | (((s0 >> 0x17u) & 1u) << 4u) |
        (((s1 >> 0xFu) & 1u) << 3u)  | (((s0 >> 0xFu) & 1u) << 2u)  |
        (((s1 >> 7u) & 1u) << 1u)    | ((s0 >> 7u) & 1u));
    data[3] = static_cast<uint8_t>(
        (((s1 >> 0x18u) & 1u) << 7u) | (((s0 >> 0x18u) & 1u) << 6u) |
        (((s1 >> 0x10u) & 1u) << 5u) | (((s0 >> 0x10u) & 1u) << 4u) |
        (((s1 >> 8u) & 1u) << 3u)    | (((s0 >> 8u) & 1u) << 2u)    |
        (((s1 >> 0u) & 1u) << 1u)    | ((s0 >> 0u) & 1u));
    data[2] = static_cast<uint8_t>(
        (((s1 >> 0x19u) & 1u) << 7u) | (((s0 >> 0x19u) & 1u) << 6u) |
        (((s1 >> 0x11u) & 1u) << 5u) | (((s0 >> 0x11u) & 1u) << 4u) |
        (((s1 >> 9u) & 1u) << 3u)    | (((s0 >> 9u) & 1u) << 2u)    |
        (((s1 >> 1u) & 1u) << 1u)    | ((s0 >> 1u) & 1u));
    data[1] = static_cast<uint8_t>(
        (((s1 >> 0x1Au) & 1u) << 7u) | (((s0 >> 0x1Au) & 1u) << 6u) |
        (((s1 >> 0x12u) & 1u) << 5u) | (((s0 >> 0x12u) & 1u) << 4u) |
        (((s1 >> 0xAu) & 1u) << 3u)  | (((s0 >> 0xAu) & 1u) << 2u)  |
        (((s1 >> 2u) & 1u) << 1u)    | ((s0 >> 2u) & 1u));
    data[0] = static_cast<uint8_t>(
        (((s1 >> 0x1Bu) & 1u) << 7u) | (((s0 >> 0x1Bu) & 1u) << 6u) |
        (((s1 >> 0x13u) & 1u) << 5u) | (((s0 >> 0x13u) & 1u) << 4u) |
        (((s1 >> 0xBu) & 1u) << 3u)  | (((s0 >> 0xBu) & 1u) << 2u)  |
        (((s1 >> 3u) & 1u) << 1u)    | ((s0 >> 3u) & 1u));
}

uint32_t feistel(uint32_t state, const RoundKey& key) noexcept {
    const uint32_t t1 =
        ((state & 1u) << 0x1Fu) |
        ((state & 0xF8000000u) >> 1u) |
        ((state & 0x1F800000u) >> 3u) |
        ((state & 0x01F80000u) >> 5u) |
        ((state & 0x001F8000u) >> 7u);
    const uint32_t t2 =
        ((state & 0x0001F800u) << 0xFu) |
        ((state & 0x00001F80u) << 0xDu) |
        ((state & 0x000001F8u) << 0xBu) |
        ((state & 0x0000001Fu) << 9u) |
        ((state & 0x80000000u) >> 0x17u);

    const uint32_t k0 = ((t1 >> 24) & 0xFFu) ^ key[0];
    const uint32_t k1 = ((t1 >> 16) & 0xFFu) ^ key[1];
    const uint32_t k2 = ((t1 >> 8) & 0xFFu) ^ key[2];
    const uint32_t k3 = ((t2 >> 24) & 0xFFu) ^ key[3];
    const uint32_t k4 = ((t2 >> 16) & 0xFFu) ^ key[4];
    const uint32_t k5 = ((t2 >> 8) & 0xFFu) ^ key[5];

    const uint32_t sboxOut =
        (static_cast<uint32_t>(kSBox[0][sboxBit(k0 >> 2)]) << 28) |
        (static_cast<uint32_t>(kSBox[1][sboxBit(((k0 & 0x03u) << 4) | (k1 >> 4))]) << 24) |
        (static_cast<uint32_t>(kSBox[2][sboxBit(((k1 & 0x0Fu) << 2) | (k2 >> 6))]) << 20) |
        (static_cast<uint32_t>(kSBox[3][sboxBit(k2 & 0x3Fu)]) << 16) |
        (static_cast<uint32_t>(kSBox[4][sboxBit(k3 >> 2)]) << 12) |
        (static_cast<uint32_t>(kSBox[5][sboxBit(((k3 & 0x03u) << 4) | (k4 >> 4))]) << 8) |
        (static_cast<uint32_t>(kSBox[6][sboxBit(((k4 & 0x0Fu) << 2) | (k5 >> 6))]) << 4) |
        static_cast<uint32_t>(kSBox[7][sboxBit(k5 & 0x3Fu)]);

    return
        (((sboxOut >> 0x10u) & 1u) << 0x1Fu) |
        (((sboxOut >> 0x19u) & 1u) << 0x1Eu) |
        (((sboxOut >> 0x0Cu) & 1u) << 0x1Du) |
        (((sboxOut >> 0x0Bu) & 1u) << 0x1Cu) |
        (((sboxOut >> 0x03u) & 1u) << 0x1Bu) |
        (((sboxOut >> 0x14u) & 1u) << 0x1Au) |
        (((sboxOut >> 0x04u) & 1u) << 0x19u) |
        (((sboxOut >> 0x0Fu) & 1u) << 0x18u) |
        (((sboxOut >> 0x1Fu) & 1u) << 0x17u) |
        (((sboxOut >> 0x11u) & 1u) << 0x16u) |
        (((sboxOut >> 0x09u) & 1u) << 0x15u) |
        (((sboxOut >> 0x06u) & 1u) << 0x14u) |
        (((sboxOut >> 0x1Bu) & 1u) << 0x13u) |
        (((sboxOut >> 0x0Eu) & 1u) << 0x12u) |
        (((sboxOut >> 0x01u) & 1u) << 0x11u) |
        (((sboxOut >> 0x16u) & 1u) << 0x10u) |
        (((sboxOut >> 0x1Eu) & 1u) << 0x0Fu) |
        (((sboxOut >> 0x18u) & 1u) << 0x0Eu) |
        (((sboxOut >> 0x08u) & 1u) << 0x0Du) |
        (((sboxOut >> 0x12u) & 1u) << 0x0Cu) |
        (((sboxOut >> 0x00u) & 1u) << 0x0Bu) |
        (((sboxOut >> 0x05u) & 1u) << 0x0Au) |
        (((sboxOut >> 0x1Du) & 1u) << 9u) |
        (((sboxOut >> 0x17u) & 1u) << 8u) |
        (((sboxOut >> 0x0Du) & 1u) << 7u) |
        (((sboxOut >> 0x13u) & 1u) << 6u) |
        (((sboxOut >> 0x02u) & 1u) << 5u) |
        (((sboxOut >> 0x1Au) & 1u) << 4u) |
        (((sboxOut >> 0x0Au) & 1u) << 3u) |
        (((sboxOut >> 0x15u) & 1u) << 2u) |
        (((sboxOut >> 0x1Cu) & 1u) << 1u) |
        ((sboxOut >> 0x07u) & 1u);
}

// Non-standard QQ DES key schedule: little-endian word load and PC-2 D-half `- 27` offset
// (standard DES uses `- 28`).
KeySchedule makeKeySchedule(const uint8_t* key8, bool decrypt) noexcept {
    KeySchedule schedule{};

    const uint32_t v0 = readLe32(key8);
    const uint32_t v1 = readLe32(key8 + 4);

    uint32_t c = 0;
    uint32_t d = 0;
    for (size_t i = 0; i < kKeyPermC.size(); ++i) {
        const uint32_t b = kKeyPermC[i];
        const uint32_t bit = (b < 32u) ? ((v0 >> (31u - b)) & 1u) : ((v1 >> (63u - b)) & 1u);
        c |= bit << (31u - static_cast<uint32_t>(i));
    }
    for (size_t i = 0; i < kKeyPermD.size(); ++i) {
        const uint32_t b = kKeyPermD[i];
        const uint32_t bit = (b < 32u) ? ((v0 >> (31u - b)) & 1u) : ((v1 >> (63u - b)) & 1u);
        d |= bit << (31u - static_cast<uint32_t>(i));
    }

    for (size_t i = 0; i < 16; ++i) {
        const uint32_t s = kRoundShift[i];
        c = ((c << s) | (c >> (28u - s))) & kMaskHigh28;
        d = ((d << s) | (d >> (28u - s))) & kMaskHigh28;

        const size_t round = decrypt ? (15u - i) : i;

        for (size_t j = 0; j < 24; ++j) {
            const uint32_t bit = (c >> (31u - kKeyCompression[j])) & 1u;
            schedule[round][j / 8] |= static_cast<uint8_t>(bit << (7u - (j % 8)));
        }
        for (size_t j = 24; j < 48; ++j) {
            // QQ PC-2 quirk: `- 27` instead of standard DES `- 28`.
            const uint32_t bit = (d >> (31u - (kKeyCompression[j] - 27u))) & 1u;
            schedule[round][j / 8] |= static_cast<uint8_t>(bit << (7u - (j % 8)));
        }
    }
    return schedule;
}

Halves cryptRounds(Halves h, const KeySchedule& schedule) noexcept {
    uint32_t s0 = h.s0;
    uint32_t s1 = h.s1;
    for (size_t idx = 0; idx < 15; ++idx) {
        const uint32_t previousS1 = s1;
        s1 = feistel(s1, schedule[idx]) ^ s0;
        s0 = previousS1;
    }
    s0 = feistel(s1, schedule[15]) ^ s0;
    return Halves{s0, s1};
}

TripleSchedule makeTripleSchedule(const uint8_t* key24, bool decrypt) noexcept {
    const KeySchedule k1 = makeKeySchedule(key24, decrypt);
    const KeySchedule k2 = makeKeySchedule(key24 + 8, !decrypt);
    const KeySchedule k3 = makeKeySchedule(key24 + 16, decrypt);
    if (decrypt) {
        return TripleSchedule{k3, k2, k1};
    }
    return TripleSchedule{k1, k2, k3};
}

QByteArray cryptBlocks(const QByteArray& data, const TripleSchedule& schedule) {
    QByteArray out = data;
    const qsizetype n = out.size();
    auto* ptr = reinterpret_cast<uint8_t*>(out.data());
    for (qsizetype offset = 0; offset + 8 <= n; offset += 8) {
        const Halves initial = initialPermutation(ptr + offset);
        const Halves first = cryptRounds(initial, schedule.first);
        const Halves second = cryptRounds(first, schedule.second);
        const Halves third = cryptRounds(second, schedule.third);
        inversePermutation(third, ptr + offset);
    }
    return out;
}

int hexDigit(QChar ch) noexcept {
    const ushort u = ch.unicode();
    if (u >= '0' && u <= '9') return u - '0';
    if (u >= 'a' && u <= 'f') return u - 'a' + 10;
    if (u >= 'A' && u <= 'F') return u - 'A' + 10;
    return -1;
}

std::optional<QByteArray> decodeHex(const QString& hex) {
    if (hex.isEmpty() || (hex.size() % 2) != 0) {
        return std::nullopt;
    }
    QByteArray out;
    out.resize(hex.size() / 2);
    for (qsizetype i = 0; i < out.size(); ++i) {
        const int hi = hexDigit(hex.at(i * 2));
        const int lo = hexDigit(hex.at(i * 2 + 1));
        if (hi < 0 || lo < 0) {
            return std::nullopt;
        }
        out[i] = static_cast<char>((hi << 4) | lo);
    }
    return out;
}

const TripleSchedule& qrcDecryptSchedule() noexcept {
    static const TripleSchedule sched =
        makeTripleSchedule(reinterpret_cast<const uint8_t*>(kQrcKey), /*decrypt=*/true);
    return sched;
}

} // namespace

std::array<uint8_t, 8> desEncryptBlock(const std::array<uint8_t, 8>& key8,
                                       const std::array<uint8_t, 8>& block8) noexcept {
    std::array<uint8_t, 8> out{};
    const KeySchedule sched = makeKeySchedule(key8.data(), /*decrypt=*/false);
    const Halves h = cryptRounds(initialPermutation(block8.data()), sched);
    inversePermutation(h, out.data());
    return out;
}

std::array<uint8_t, 8> desDecryptBlock(const std::array<uint8_t, 8>& key8,
                                       const std::array<uint8_t, 8>& block8) noexcept {
    std::array<uint8_t, 8> out{};
    const KeySchedule sched = makeKeySchedule(key8.data(), /*decrypt=*/true);
    const Halves h = cryptRounds(initialPermutation(block8.data()), sched);
    inversePermutation(h, out.data());
    return out;
}

std::optional<QByteArray> tripleDesDecryptEcb(const QByteArray& cipherBytes,
                                              const QByteArray& key24) {
    if (key24.size() != static_cast<qsizetype>(kQrcKeySize)) {
        return std::nullopt;
    }
    const bool isDefaultKey = (std::memcmp(key24.constData(), kQrcKey, kQrcKeySize) == 0);
    if (isDefaultKey) {
        return cryptBlocks(cipherBytes, qrcDecryptSchedule());
    }
    return cryptBlocks(cipherBytes,
                       makeTripleSchedule(reinterpret_cast<const uint8_t*>(key24.constData()), true));
}

std::optional<QByteArray> tripleDesEncryptEcb(const QByteArray& plainBytes,
                                              const QByteArray& key24) {
    if (key24.size() != static_cast<qsizetype>(kQrcKeySize)) {
        return std::nullopt;
    }
    return cryptBlocks(plainBytes,
                       makeTripleSchedule(reinterpret_cast<const uint8_t*>(key24.constData()), false));
}

std::optional<QByteArray> inflateZlib(const QByteArray& compressed, size_t maxBytes) {
    if (compressed.isEmpty()) {
        return std::nullopt;
    }

    z_stream strm{};
    if (inflateInit(&strm) != Z_OK) {
        return std::nullopt;
    }

    const auto* srcPtr = reinterpret_cast<const Bytef*>(compressed.constData());
    const size_t totalIn = static_cast<size_t>(compressed.size());
    size_t inOffset = 0;

    QByteArray out;
    out.reserve(static_cast<qsizetype>(std::min(totalIn * 4u, maxBytes)));
    std::array<Bytef, 16384> buffer{};

    while (true) {
        if (strm.avail_in == 0 && inOffset < totalIn) {
            constexpr size_t kMaxChunk = 1u << 24;
            const size_t chunk = std::min(totalIn - inOffset, kMaxChunk);
            strm.next_in = const_cast<Bytef*>(srcPtr + inOffset);
            strm.avail_in = static_cast<uInt>(chunk);
            inOffset += chunk;
        }

        strm.next_out = buffer.data();
        strm.avail_out = static_cast<uInt>(buffer.size());

        const int ret = inflate(&strm, Z_NO_FLUSH);
        const size_t produced = buffer.size() - static_cast<size_t>(strm.avail_out);
        if (produced > 0) {
            if (static_cast<size_t>(out.size()) + produced > maxBytes) {
                inflateEnd(&strm);
                return std::nullopt;
            }
            out.append(reinterpret_cast<const char*>(buffer.data()), static_cast<qsizetype>(produced));
        }

        if (ret == Z_STREAM_END) {
            inflateEnd(&strm);
            if (out.isEmpty()) {
                return std::nullopt;
            }
            return out;
        }
        if (ret != Z_OK) {
            inflateEnd(&strm);
            return std::nullopt;
        }
        if (produced == 0 && strm.avail_in == 0 && inOffset >= totalIn) {
            // Truncated zlib stream (no Z_STREAM_END marker).
            inflateEnd(&strm);
            return std::nullopt;
        }
    }
}

std::optional<QByteArray> decryptQrcBytes(const QByteArray& cipherBytes) {
    if (cipherBytes.isEmpty() || (cipherBytes.size() % 8) != 0) {
        return std::nullopt;
    }
    const QByteArray plain = cryptBlocks(cipherBytes, qrcDecryptSchedule());
    return inflateZlib(plain, kMaxInflateBytes);
}

std::optional<QString> decryptQrcHex(const QString& hexStr) {
    const auto cipher = decodeHex(hexStr);
    if (!cipher) {
        return std::nullopt;
    }
    const auto inflated = decryptQrcBytes(*cipher);
    if (!inflated) {
        return std::nullopt;
    }
    return QString::fromUtf8(*inflated);
}

} // namespace arris::qqdes
