#include "AppleMediaSource.hpp"

#include <QDir>
#include <QFileInfo>
#include <QNetworkRequest>
#include <QStringList>

namespace arris::apple {

std::optional<QUrl> mediaUrl(const QString& uri) {
    if (uri.isEmpty() || uri.contains(QChar::Null)) return std::nullopt;
    auto url = QDir::isAbsolutePath(uri) ? QUrl::fromLocalFile(uri) : QUrl(uri, QUrl::StrictMode);
    if (!url.isValid() || !url.userInfo().isEmpty()) return std::nullopt;
    if (url.isLocalFile()) {
        const QFileInfo info(url.toLocalFile());
        if (!url.host().isEmpty() || !info.isAbsolute() || !info.isFile() || !info.isReadable())
            return std::nullopt;
        return QUrl::fromLocalFile(info.absoluteFilePath());
    }
    if (url.host().isEmpty()) return std::nullopt;
    if (url.scheme() == QStringLiteral("http")) url.setScheme(QStringLiteral("https"));
    if (url.scheme() != QStringLiteral("https")) return std::nullopt;
    return url;
}

std::optional<QNetworkRequest> mediaRequest(const QUrl& url, const HttpHeaders& headers) {
    if (!url.isValid() || url.scheme() != QStringLiteral("https") || url.host().isEmpty() ||
        !url.userInfo().isEmpty()) return std::nullopt;
    QNetworkRequest request(url);
    request.setTransferTimeout(20000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    for (const auto& [key, value] : headers) {
        const auto name = QByteArray::fromStdString(key).toLower();
        const auto bytes = QByteArray::fromStdString(value);
        if ((name != "user-agent" && name != "referer") ||
            bytes.contains('\r') || bytes.contains('\n') || bytes.contains('\0')) return std::nullopt;
        request.setRawHeader(name, bytes);
    }
    return request;
}

QString mediaSuffix(const QUrl& url) {
    static const QStringList supported{"m4a", "mp4", "mp3", "flac", "aac", "wav", "aiff", "caf"};
    const auto ext = QFileInfo(url.path()).suffix().toLower();
    // Bilibili returns audio-only fragmented MP4 with an .m4s extension.
    return supported.contains(ext) ? ext : QStringLiteral("m4a");
}

} // namespace arris::apple
