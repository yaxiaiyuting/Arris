#pragma once

#include <QByteArray>
#include <QString>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace arris::qqdes {

/// Fixed 24-byte QRC TripleDES key (three 8-byte DES keys: K1, K2, K3).
inline constexpr const char* kQrcKey = "!@#)(*$%123ZXC!@!@#)(NHL";
inline constexpr size_t kQrcKeySize = 24;

/// Default safety cap for inflated QRC payloads (8 MiB).
inline constexpr size_t kMaxInflateBytes = 8u * 1024u * 1024u;

/// Single-block (8-byte) QQ-variant DES encryption (non-standard PC-2 D-half -27 quirk
/// and little-endian 32-bit word loading). Matches Arris QqDes.kt exactly.
std::array<uint8_t, 8> desEncryptBlock(const std::array<uint8_t, 8>& key8,
                                       const std::array<uint8_t, 8>& block8) noexcept;

/// Single-block (8-byte) QQ-variant DES decryption.
std::array<uint8_t, 8> desDecryptBlock(const std::array<uint8_t, 8>& key8,
                                       const std::array<uint8_t, 8>& block8) noexcept;

/// Raw QQ-variant TripleDES ECB decryption: D(K3) -> E(K2) -> D(K1).
/// Trailing bytes shorter than 8 are copied unchanged (no PKCS unpadding).
/// Returns nullopt if key.size() != 24.
std::optional<QByteArray> tripleDesDecryptEcb(const QByteArray& cipherBytes,
                                              const QByteArray& key24 = QByteArray::fromRawData(kQrcKey, static_cast<qsizetype>(kQrcKeySize)));

/// Raw QQ-variant TripleDES ECB encryption: E(K1) -> D(K2) -> E(K3).
/// Trailing bytes shorter than 8 are copied unchanged.
/// Returns nullopt if key.size() != 24.
std::optional<QByteArray> tripleDesEncryptEcb(const QByteArray& plainBytes,
                                              const QByteArray& key24 = QByteArray::fromRawData(kQrcKey, static_cast<qsizetype>(kQrcKeySize)));

/// Inflates a zlib stream, stopping cleanly at the zlib stream end trailer and
/// ignoring any trailing padding bytes. Returns nullopt on corruption, truncation,
/// empty output, or exceeding maxBytes.
std::optional<QByteArray> inflateZlib(const QByteArray& compressed,
                                      size_t maxBytes = kMaxInflateBytes);

/// Decrypts binary QRC ciphertext with the fixed 24-byte QRC key (D(K3)->E(K2)->D(K1))
/// and inflates the resulting zlib stream. Returns the inflated UTF-8 payload bytes,
/// or nullopt on any failure.
std::optional<QByteArray> decryptQrcBytes(const QByteArray& cipherBytes);

/// Decodes a hex string, decrypts via decryptQrcBytes(), and decodes as UTF-8 text.
/// Returns nullopt on odd-length/non-hex input, block misalignment, decrypt or inflate failure.
std::optional<QString> decryptQrcHex(const QString& hexStr);

} // namespace arris::qqdes
