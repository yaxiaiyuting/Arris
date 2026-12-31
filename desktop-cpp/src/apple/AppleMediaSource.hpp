#pragma once

#include "audio/IAudioEngine.hpp"
#include <QNetworkRequest>
#include <QUrl>
#include <optional>

namespace arris::apple {

// AVPlayer can stream HTTPS directly. Tracks needing HTTP request headers
// are fetched to an app-private temporary file using Qt's TLS implementation.
std::optional<QUrl> mediaUrl(const QString& uri);
std::optional<QNetworkRequest> mediaRequest(const QUrl& url, const HttpHeaders& headers);
QString mediaSuffix(const QUrl& url);
inline constexpr qint64 maxTemporaryMediaBytes = 256LL * 1024 * 1024;

} // namespace arris::apple
