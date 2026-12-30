#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QList>

#include <cstddef>
#include <utility>

namespace arris {

namespace CryptoUtils {

inline constexpr size_t kDefaultMaxGunzipBytes = 16u * 1024u * 1024u;

QByteArray md5Hex(QByteArrayView data);
QByteArray sha256Bytes(QByteArrayView data);
QByteArray sha256Hex(QByteArrayView data);
QByteArray hmacSha256(QByteArrayView key, QByteArrayView msg);

QByteArray aes128EcbEncrypt(QByteArrayView data, QByteArrayView key16);
QByteArray aes128EcbDecrypt(QByteArrayView data, QByteArrayView key16);
QByteArray aes128CbcEncrypt(QByteArrayView data, QByteArrayView key16, QByteArrayView iv16);
QByteArray aes128CbcDecrypt(QByteArrayView data, QByteArrayView key16, QByteArrayView iv16);

/// NetEase WeAPI encryption:
///   1. Random 16-char alphanumeric secKey
///   2. params = base64(AES-128-CBC(base64(AES-128-CBC(json, presetKey, iv)), secKey, iv))
///   3. encSecKey = rawRSA(reverse(secKey)) as 256 lowercase hex chars
/// If csrfToken is non-empty and jsonUtf8 is a JSON object without "csrf_token", injects it.
std::pair<QByteArray, QByteArray> weapiEncrypt(QByteArrayView jsonUtf8,
                                               QByteArrayView csrfToken = {});

/// Deterministic variant of weapiEncrypt using an explicit 16-byte secKey (for tests).
std::pair<QByteArray, QByteArray> weapiEncryptWithKey(QByteArrayView jsonUtf8,
                                                      QByteArrayView secKey16);

/// NetEase EAPI encryption returning lowercase hex ciphertext.
/// Replaces "/eapi/" with "/api/" if present in urlPathWithApiPrefix.
QByteArray eapiEncrypt(QByteArrayView urlPathWithApiPrefix,
                       QByteArrayView compactJsonUtf8);

/// Decrypts NetEase EAPI response bytes (raw AES-128-ECB ciphertext or gzip payload).
QByteArray eapiDecrypt(QByteArrayView cipherBytes);

/// Decompresses a gzip stream (RFC 1952) with an output size safety cap.
QByteArray gunzip(QByteArrayView bytes, size_t maxBytes = kDefaultMaxGunzipBytes);

/// Generates `byteCount` cryptographically random bytes encoded as lowercase hex.
QByteArray randomHex(int byteCount);

/// JS-compatible encodeURIComponent (preserves A-Za-z0-9-_.!~*'(), uppercase %XX).
QByteArray urlEncodeComponent(QByteArrayView value);

/// Encodes key/value pairs as application/x-www-form-urlencoded.
QByteArray urlEncodeForm(const QList<std::pair<QByteArray, QByteArray>>& keyValues);

} // namespace CryptoUtils

} // namespace arris
