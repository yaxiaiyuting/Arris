#include "providers/CryptoUtils.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <memory>

namespace arris::CryptoUtils {

namespace {

constexpr char kWeapiPresetKey[] = "0CoJUm6Qyw8W8jud";
constexpr char kWeapiIv[] = "0102030405060708";
constexpr char kWeapiModulusHex[] =
    "00e0b509f6259df8642dbc35662901477df22677ec152b5ff68ace615bb7b7251"
    "52b3ab17a876aea8a5aa76d2e417629ec4ee341f56135fccf695280104e0312ec"
    "bda92557c93870114af6c9d05c4f7f0c3685b7a46bee255932575cce10b424d81"
    "3cfe4875d3e82047b97ddef52741d546b8e289dc6935b3ece0462db0a22b8e7";
constexpr unsigned long kWeapiExponent = 0x10001UL;

constexpr char kEapiKey[] = "e82ckenh8dichen8";
constexpr char kEapiPrefix[] = "nobody";
constexpr char kEapiMid[] = "use";
constexpr char kEapiSuffix[] = "md5forencrypt";
constexpr char kEapiSep[] = "-36cd479b6b5-";

constexpr char kSecKeyAlphabet[] =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

struct EvpMdCtxDeleter {
    void operator()(EVP_MD_CTX* p) const noexcept { EVP_MD_CTX_free(p); }
};
struct EvpCipherCtxDeleter {
    void operator()(EVP_CIPHER_CTX* p) const noexcept { EVP_CIPHER_CTX_free(p); }
};
struct EvpMacDeleter {
    void operator()(EVP_MAC* p) const noexcept { EVP_MAC_free(p); }
};
struct EvpMacCtxDeleter {
    void operator()(EVP_MAC_CTX* p) const noexcept { EVP_MAC_CTX_free(p); }
};
struct BnDeleter {
    void operator()(BIGNUM* p) const noexcept { BN_free(p); }
};
struct BnCtxDeleter {
    void operator()(BN_CTX* p) const noexcept { BN_CTX_free(p); }
};
struct OpenSslCharDeleter {
    void operator()(char* p) const noexcept { OPENSSL_free(p); }
};

using EvpMdCtxPtr = std::unique_ptr<EVP_MD_CTX, EvpMdCtxDeleter>;
using EvpCipherCtxPtr = std::unique_ptr<EVP_CIPHER_CTX, EvpCipherCtxDeleter>;
using EvpMacPtr = std::unique_ptr<EVP_MAC, EvpMacDeleter>;
using EvpMacCtxPtr = std::unique_ptr<EVP_MAC_CTX, EvpMacCtxDeleter>;
using BnPtr = std::unique_ptr<BIGNUM, BnDeleter>;
using BnCtxPtr = std::unique_ptr<BN_CTX, BnCtxDeleter>;
using OpenSslCharPtr = std::unique_ptr<char, OpenSslCharDeleter>;

QByteArray digestBytes(const EVP_MD* md, QByteArrayView data) {
    if (!md) return {};
    EvpMdCtxPtr ctx(EVP_MD_CTX_new());
    if (!ctx) return {};
    if (EVP_DigestInit_ex(ctx.get(), md, nullptr) != 1) return {};
    if (!data.isEmpty() &&
        EVP_DigestUpdate(ctx.get(), data.data(), static_cast<size_t>(data.size())) != 1) {
        return {};
    }
    unsigned char out[EVP_MAX_MD_SIZE];
    unsigned int outLen = 0;
    if (EVP_DigestFinal_ex(ctx.get(), out, &outLen) != 1) return {};
    return QByteArray(reinterpret_cast<const char*>(out), static_cast<qsizetype>(outLen));
}

QByteArray cipherTransform(const EVP_CIPHER* cipher,
                           bool encrypt,
                           QByteArrayView data,
                           QByteArrayView key16,
                           QByteArrayView iv16,
                           bool useIv) {
    if (!cipher || key16.size() != 16) return {};
    if (useIv && iv16.size() != 16) return {};
    if (data.size() > std::numeric_limits<int>::max() - 32) return {};

    EvpCipherCtxPtr ctx(EVP_CIPHER_CTX_new());
    if (!ctx) return {};

    const auto* keyPtr = reinterpret_cast<const unsigned char*>(key16.data());
    const auto* ivPtr = useIv ? reinterpret_cast<const unsigned char*>(iv16.data()) : nullptr;

    const int initOk = encrypt
        ? EVP_EncryptInit_ex(ctx.get(), cipher, nullptr, keyPtr, ivPtr)
        : EVP_DecryptInit_ex(ctx.get(), cipher, nullptr, keyPtr, ivPtr);
    if (initOk != 1) return {};

    const int blockSize = EVP_CIPHER_CTX_block_size(ctx.get());
    QByteArray out(data.size() + blockSize + 1, Qt::Uninitialized);
    auto* outPtr = reinterpret_cast<unsigned char*>(out.data());
    const auto* inPtr = reinterpret_cast<const unsigned char*>(data.data());
    const int inLen = static_cast<int>(data.size());

    int len1 = 0;
    const int updOk = encrypt
        ? EVP_EncryptUpdate(ctx.get(), outPtr, &len1, inPtr, inLen)
        : EVP_DecryptUpdate(ctx.get(), outPtr, &len1, inPtr, inLen);
    if (updOk != 1) return {};

    int len2 = 0;
    const int finOk = encrypt
        ? EVP_EncryptFinal_ex(ctx.get(), outPtr + len1, &len2)
        : EVP_DecryptFinal_ex(ctx.get(), outPtr + len1, &len2);
    if (finOk != 1) return {};

    out.resize(static_cast<qsizetype>(len1 + len2));
    return out;
}

QByteArray randomSecKey16() {
    constexpr int kLen = 16;
    constexpr size_t kAlphaLen = sizeof(kSecKeyAlphabet) - 1;
    std::array<unsigned char, kLen> buf{};
    if (RAND_bytes(buf.data(), kLen) != 1) {
        return QByteArray("0123456789abcdef", kLen);
    }
    QByteArray key(kLen, Qt::Uninitialized);
    for (int i = 0; i < kLen; ++i) {
        key[i] = kSecKeyAlphabet[buf[static_cast<size_t>(i)] % kAlphaLen];
    }
    return key;
}

QByteArray weapiRsaEncryptHex(QByteArrayView secKey16) {
    QByteArray reversed(secKey16.size(), Qt::Uninitialized);
    for (qsizetype i = 0; i < secKey16.size(); ++i) {
        reversed[i] = secKey16[secKey16.size() - 1 - i];
    }

    BnCtxPtr bnCtx(BN_CTX_new());
    BIGNUM* modRaw = nullptr;
    if (!bnCtx || BN_hex2bn(&modRaw, kWeapiModulusHex) == 0 || !modRaw) {
        BN_free(modRaw);
        return {};
    }
    BnPtr mod(modRaw);
    BnPtr exp(BN_new());
    BnPtr msg(BN_bin2bn(reinterpret_cast<const unsigned char*>(reversed.data()),
                        static_cast<int>(reversed.size()),
                        nullptr));
    BnPtr res(BN_new());
    if (!exp || !msg || !res) return {};
    if (BN_set_word(exp.get(), kWeapiExponent) != 1) return {};
    if (BN_mod_exp(res.get(), msg.get(), exp.get(), mod.get(), bnCtx.get()) != 1) return {};

    OpenSslCharPtr hexRaw(BN_bn2hex(res.get()));
    if (!hexRaw) return {};
    QByteArray hex = QByteArray(hexRaw.get()).toLower();
    if (hex.size() < 256) {
        hex.prepend(QByteArray(256 - hex.size(), '0'));
    }
    return hex;
}

bool isGzipMagic(QByteArrayView data) noexcept {
    return data.size() >= 2 &&
           static_cast<unsigned char>(data[0]) == 0x1F &&
           static_cast<unsigned char>(data[1]) == 0x8B;
}

bool isUnreservedUriComponent(unsigned char c) noexcept {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
        return true;
    }
    switch (c) {
        case '-': case '_': case '.': case '!': case '~':
        case '*': case '\'': case '(': case ')':
            return true;
        default:
            return false;
    }
}

} // namespace

QByteArray md5Hex(QByteArrayView data) {
    return digestBytes(EVP_md5(), data).toHex();
}

QByteArray sha256Bytes(QByteArrayView data) {
    return digestBytes(EVP_sha256(), data);
}

QByteArray sha256Hex(QByteArrayView data) {
    return sha256Bytes(data).toHex();
}

QByteArray hmacSha256(QByteArrayView key, QByteArrayView msg) {
    EvpMacPtr mac(EVP_MAC_fetch(nullptr, "HMAC", nullptr));
    if (!mac) return {};
    EvpMacCtxPtr ctx(EVP_MAC_CTX_new(mac.get()));
    if (!ctx) return {};

    char digestName[] = "SHA256";
    OSSL_PARAM params[2];
    params[0] = OSSL_PARAM_construct_utf8_string(OSSL_MAC_PARAM_DIGEST, digestName, 0);
    params[1] = OSSL_PARAM_construct_end();

    if (EVP_MAC_init(ctx.get(),
                     reinterpret_cast<const unsigned char*>(key.data()),
                     static_cast<size_t>(key.size()),
                     params) != 1) {
        return {};
    }
    if (!msg.isEmpty() &&
        EVP_MAC_update(ctx.get(),
                       reinterpret_cast<const unsigned char*>(msg.data()),
                       static_cast<size_t>(msg.size())) != 1) {
        return {};
    }
    size_t outLen = 0;
    if (EVP_MAC_final(ctx.get(), nullptr, &outLen, 0) != 1 || outLen == 0) {
        return {};
    }
    QByteArray out(static_cast<qsizetype>(outLen), Qt::Uninitialized);
    if (EVP_MAC_final(ctx.get(),
                      reinterpret_cast<unsigned char*>(out.data()),
                      &outLen,
                      outLen) != 1) {
        return {};
    }
    out.resize(static_cast<qsizetype>(outLen));
    return out;
}

QByteArray aes128EcbEncrypt(QByteArrayView data, QByteArrayView key16) {
    return cipherTransform(EVP_aes_128_ecb(), true, data, key16, {}, false);
}

QByteArray aes128EcbDecrypt(QByteArrayView data, QByteArrayView key16) {
    return cipherTransform(EVP_aes_128_ecb(), false, data, key16, {}, false);
}

QByteArray aes128CbcEncrypt(QByteArrayView data, QByteArrayView key16, QByteArrayView iv16) {
    return cipherTransform(EVP_aes_128_cbc(), true, data, key16, iv16, true);
}

QByteArray aes128CbcDecrypt(QByteArrayView data, QByteArrayView key16, QByteArrayView iv16) {
    return cipherTransform(EVP_aes_128_cbc(), false, data, key16, iv16, true);
}

std::pair<QByteArray, QByteArray> weapiEncryptWithKey(QByteArrayView jsonUtf8,
                                                      QByteArrayView secKey16) {
    if (secKey16.size() != 16) return {};
    const QByteArrayView presetKey(kWeapiPresetKey, 16);
    const QByteArrayView iv(kWeapiIv, 16);

    const QByteArray layer1 = aes128CbcEncrypt(jsonUtf8, presetKey, iv).toBase64();
    if (layer1.isEmpty()) return {};
    const QByteArray params = aes128CbcEncrypt(layer1, secKey16, iv).toBase64();
    if (params.isEmpty()) return {};
    const QByteArray encSecKey = weapiRsaEncryptHex(secKey16);
    if (encSecKey.size() != 256) return {};
    return {params, encSecKey};
}

std::pair<QByteArray, QByteArray> weapiEncrypt(QByteArrayView jsonUtf8,
                                               QByteArrayView csrfToken) {
    QByteArray effective;
    QByteArrayView payload = jsonUtf8;
    if (!csrfToken.isEmpty()) {
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(
            QByteArray(jsonUtf8.data(), jsonUtf8.size()), &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            QJsonObject obj = doc.object();
            if (!obj.contains(QStringLiteral("csrf_token"))) {
                obj.insert(QStringLiteral("csrf_token"), QString::fromUtf8(csrfToken));
                effective = QJsonDocument(obj).toJson(QJsonDocument::Compact);
                payload = effective;
            }
        }
    }
    const QByteArray secKey = randomSecKey16();
    return weapiEncryptWithKey(payload, secKey);
}

QByteArray eapiEncrypt(QByteArrayView urlPathWithApiPrefix,
                       QByteArrayView compactJsonUtf8) {
    QByteArray apiPath(urlPathWithApiPrefix.data(), urlPathWithApiPrefix.size());
    apiPath.replace("/eapi/", "/api/");

    QByteArray signInput;
    signInput.reserve(static_cast<qsizetype>(sizeof(kEapiPrefix) - 1) + apiPath.size() +
                      static_cast<qsizetype>(sizeof(kEapiMid) - 1) + compactJsonUtf8.size() +
                      static_cast<qsizetype>(sizeof(kEapiSuffix) - 1));
    signInput.append(kEapiPrefix);
    signInput.append(apiPath);
    signInput.append(kEapiMid);
    signInput.append(compactJsonUtf8);
    signInput.append(kEapiSuffix);

    const QByteArray digest = md5Hex(signInput);

    QByteArray plain;
    plain.reserve(apiPath.size() + 2 * static_cast<qsizetype>(sizeof(kEapiSep) - 1) +
                  compactJsonUtf8.size() + digest.size());
    plain.append(apiPath);
    plain.append(kEapiSep);
    plain.append(compactJsonUtf8);
    plain.append(kEapiSep);
    plain.append(digest);

    return aes128EcbEncrypt(plain, QByteArrayView(kEapiKey, 16)).toHex();
}

QByteArray eapiDecrypt(QByteArrayView cipherBytes) {
    if (cipherBytes.isEmpty()) return {};
    if (isGzipMagic(cipherBytes)) {
        return gunzip(cipherBytes);
    }
    QByteArray decrypted = aes128EcbDecrypt(cipherBytes, QByteArrayView(kEapiKey, 16));
    if (decrypted.isEmpty()) return {};
    if (isGzipMagic(decrypted)) {
        return gunzip(decrypted);
    }
    return decrypted;
}

QByteArray gunzip(QByteArrayView bytes, size_t maxBytes) {
    if (bytes.isEmpty() || maxBytes == 0) return {};

    z_stream strm{};
    if (inflateInit2(&strm, 16 + MAX_WBITS) != Z_OK) {
        return {};
    }

    struct ZStreamGuard {
        z_stream* s;
        ~ZStreamGuard() { inflateEnd(s); }
    } guard{&strm};

    strm.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(bytes.data()));
    strm.avail_in = static_cast<uInt>(std::min<size_t>(
        static_cast<size_t>(bytes.size()), std::numeric_limits<uInt>::max()));

    constexpr size_t kChunkSize = 16384;
    std::array<unsigned char, kChunkSize> buf{};
    QByteArray out;
    out.reserve(std::min<qsizetype>(bytes.size() * 3, static_cast<qsizetype>(maxBytes)));

    for (;;) {
        strm.next_out = buf.data();
        strm.avail_out = static_cast<uInt>(buf.size());

        const int ret = inflate(&strm, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            return {};
        }

        const size_t produced = buf.size() - static_cast<size_t>(strm.avail_out);
        if (produced > 0) {
            if (static_cast<size_t>(out.size()) + produced > maxBytes) {
                return {};
            }
            out.append(reinterpret_cast<const char*>(buf.data()), static_cast<qsizetype>(produced));
        }

        if (ret == Z_STREAM_END) {
            return out;
        }
        if (strm.avail_in == 0 && strm.avail_out > 0) {
            return {};
        }
    }
}

QByteArray randomHex(int byteCount) {
    if (byteCount <= 0) return {};
    QByteArray raw(byteCount, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char*>(raw.data()), byteCount) != 1) {
        return {};
    }
    return raw.toHex();
}

QByteArray urlEncodeComponent(QByteArrayView value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    QByteArray out;
    out.reserve(value.size());
    for (char ch : value) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80 && isUnreservedUriComponent(c)) {
            out.append(ch);
        } else {
            out.append('%');
            out.append(kHex[c >> 4]);
            out.append(kHex[c & 0x0F]);
        }
    }
    return out;
}

QByteArray urlEncodeForm(const QList<std::pair<QByteArray, QByteArray>>& keyValues) {
    QByteArray out;
    bool first = true;
    for (const auto& [k, v] : keyValues) {
        if (!first) out.append('&');
        first = false;
        out.append(urlEncodeComponent(k));
        out.append('=');
        out.append(urlEncodeComponent(v));
    }
    return out;
}

} // namespace arris::CryptoUtils
