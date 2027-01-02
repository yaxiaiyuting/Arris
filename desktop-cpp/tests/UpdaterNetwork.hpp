#pragma once

#include "providers/DesktopUpdater.hpp"

#include <QBuffer>
#include <QQueue>

namespace arris::test {

// Exercise the updater's real QNetworkReply callbacks without contacting a
// release service, a mirror, or the user's normal network.
struct Response {
    QByteArray data;
    int status = 200;
    bool holdOpen = false;
};

class UpdateReply final : public QNetworkReply {
public:
    UpdateReply(const QNetworkRequest& request, const Response& response, QObject* parent)
        : QNetworkReply(parent) {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
        m_buffer.setData(response.data);
        m_buffer.open(QIODevice::ReadOnly);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        QTimer::singleShot(0, this, [this, hold = response.holdOpen] {
            if (isFinished()) return;
            if (bytesAvailable()) emit readyRead();
            if (!isFinished() && !hold) finish();
        });
    }

    void abort() override {
        if (isFinished()) return;
        setError(OperationCanceledError, QStringLiteral("Cancelled"));
        finish();
    }

    qint64 bytesAvailable() const override {
        return m_buffer.bytesAvailable() + QNetworkReply::bytesAvailable();
    }

private:
    qint64 readData(char* data, qint64 size) override {
        return m_buffer.read(data, size);
    }
    void finish() {
        setFinished(true);
        emit finished();
    }
    QBuffer m_buffer;
};

class UpdaterNetwork final : public QNetworkAccessManager {
public:
    QQueue<Response> responses;
    QList<QUrl> requests;

private:
    QNetworkReply* createRequest(Operation, const QNetworkRequest& req, QIODevice*) override {
        requests.append(req.url());
        const auto next = responses.isEmpty() ? Response{{}, 404} : responses.dequeue();
        return new UpdateReply(req, next, this);
    }
};

inline DesktopUpdateAsset updateAsset(const QString& name, const QByteArray& bytes) {
    return {name, DesktopUpdater::classifyAssetPlatform(name),
            QStringLiteral("https://arris.de5.net/get/") + name,
            QStringLiteral("https://github.com/yaxiaiyuting/Arris/releases/download/desktop-v1.0.1/") + name,
            QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()),
            bytes.size()};
}

} // namespace arris::test
