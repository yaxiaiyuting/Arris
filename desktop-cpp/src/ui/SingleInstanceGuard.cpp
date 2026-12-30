#include "ui/SingleInstanceGuard.hpp"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QThread>
#include <QTimer>
#include <QUrl>

namespace arris {

namespace {

constexpr int kMaxPayloadBytes = 64 * 1024;

QString normalizeActivationPath(const QString& raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return {};
    const QUrl url(trimmed);
    if (url.isValid() && !url.scheme().isEmpty() && !QFileInfo::exists(trimmed)) {
        return trimmed;
    }
    const QFileInfo fi(trimmed);
    return fi.exists() ? fi.absoluteFilePath() : trimmed;
}

} // namespace

SingleInstanceGuard::SingleInstanceGuard(const QString& serverName,
                                         const QString& lockFilePath,
                                         QObject* parent)
    : QObject(parent)
    , m_serverName(serverName)
    , m_lockFilePath(lockFilePath) {}

SingleInstanceGuard::~SingleInstanceGuard() {
    if (m_server) {
        m_server->close();
        delete m_server;
        m_server = nullptr;
    }
    if (m_isPrimary) {
        QLocalServer::removeServer(m_serverName);
        m_isPrimary = false;
    }
    if (m_lockFile) {
        m_lockFile->unlock();
        m_lockFile.reset();
    }
}

QString SingleInstanceGuard::serverNameForConfigDir(const QString& cfgDir) {
    const QByteArray digest = QCryptographicHash::hash(
        QDir::cleanPath(cfgDir).toUtf8(), QCryptographicHash::Sha256);
    return QStringLiteral("arris-desktop-") + QString::fromLatin1(digest.toHex().left(16));
}

bool SingleInstanceGuard::tryAcquirePrimary() {
    if (m_isPrimary) return true;

    QDir().mkpath(QFileInfo(m_lockFilePath).absolutePath());
    auto lock = std::make_unique<QLockFile>(m_lockFilePath);
    lock->setStaleLockTime(0);
    if (!lock->tryLock(0)) {
        return false;
    }

    // Safe to remove any stale local socket once we hold the lock file.
    QLocalServer::removeServer(m_serverName);

    auto* server = new QLocalServer(this);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server->listen(m_serverName)) {
        delete server;
        lock->unlock();
        return false;
    }

    connect(server, &QLocalServer::newConnection, this, &SingleInstanceGuard::handleNewConnection);
    m_lockFile = std::move(lock);
    m_server = server;
    m_isPrimary = true;
    return true;
}

bool SingleInstanceGuard::notifyPrimary(const QStringList& paths, int timeoutMs) const {
    QJsonArray jsonPaths;
    for (const QString& p : paths) {
        const QString norm = normalizeActivationPath(p);
        if (!norm.isEmpty()) jsonPaths.append(norm);
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("activate"), true);
    obj.insert(QStringLiteral("paths"), jsonPaths);
    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';

    QElapsedTimer timer;
    timer.start();
    while (true) {
        QLocalSocket socket;
        socket.connectToServer(m_serverName);
        const int remaining = std::max(50, timeoutMs - static_cast<int>(timer.elapsed()));
        if (socket.waitForConnected(std::min(200, remaining))) {
            socket.write(payload);
            socket.flush();
            while (socket.bytesToWrite() > 0) {
                if (!socket.waitForBytesWritten(500)) {
                    return false;
                }
            }
            QByteArray ack;
            while (ack.size() < 64) {
                ack.append(socket.readAll());
                if (ack.contains('\n')) break;
                if (socket.state() != QLocalSocket::ConnectedState) break;
                if (!socket.waitForReadyRead(300)) {
                    ack.append(socket.readAll());
                    break;
                }
            }
            socket.disconnectFromServer();
            return ack.startsWith("OK\n") || ack.trimmed() == "OK";
        }
        if (timer.elapsed() >= timeoutMs) {
            return false;
        }
        QThread::msleep(25);
    }
}

void SingleInstanceGuard::handleNewConnection() {
    while (m_server && m_server->hasPendingConnections()) {
        QLocalSocket* client = m_server->nextPendingConnection();
        if (!client) continue;

        auto buffer = std::make_shared<QByteArray>();
        auto handled = std::make_shared<bool>(false);

        auto processBuffer = [this, client, buffer, handled]() {
            if (*handled) return;
            const int nl = buffer->indexOf('\n');
            if (nl < 0) return;
            *handled = true;

            QStringList paths;
            const QByteArray line = buffer->left(nl).trimmed();
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
            if (err.error == QJsonParseError::NoError && doc.isObject()) {
                const QJsonArray arr = doc.object().value(QStringLiteral("paths")).toArray();
                for (const QJsonValue& val : arr) {
                    if (val.isString()) {
                        const QString s = val.toString().trimmed();
                        if (!s.isEmpty()) paths.push_back(s);
                    }
                }
            }

            client->write("OK\n");
            client->flush();
            QTimer::singleShot(1000, client, &QLocalSocket::disconnectFromServer);
            emit activationRequested(paths);
        };

        connect(client, &QLocalSocket::readyRead, this, [client, buffer, handled, processBuffer]() {
            if (*handled) return;
            const QByteArray chunk = client->readAll();
            if (buffer->size() + chunk.size() > kMaxPayloadBytes) {
                *handled = true;
                client->disconnectFromServer();
                client->deleteLater();
                return;
            }
            buffer->append(chunk);
            processBuffer();
        });

        connect(client, &QLocalSocket::disconnected, client, [client, buffer, handled, processBuffer]() {
            if (!*handled && !buffer->isEmpty()) {
                buffer->append('\n');
                processBuffer();
            }
            client->deleteLater();
        });

        if (client->bytesAvailable() > 0) {
            buffer->append(client->readAll());
            processBuffer();
        }
    }
}

} // namespace arris
