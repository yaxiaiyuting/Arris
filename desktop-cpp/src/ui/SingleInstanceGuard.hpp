#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class QLocalServer;
class QLockFile;

namespace arris {

class SingleInstanceGuard : public QObject {
    Q_OBJECT
public:
    explicit SingleInstanceGuard(const QString& serverName,
                                 const QString& lockFilePath,
                                 QObject* parent = nullptr);
    ~SingleInstanceGuard() override;

    static QString serverNameForConfigDir(const QString& cfgDir);

    bool tryAcquirePrimary();
    bool notifyPrimary(const QStringList& paths, int timeoutMs = 1500) const;

signals:
    void activationRequested(const QStringList& paths);

private:
    void handleNewConnection();

    QString m_serverName;
    QString m_lockFilePath;
    std::unique_ptr<QLockFile> m_lockFile;
    QLocalServer* m_server = nullptr;
    bool m_isPrimary = false;
};

} // namespace arris
