#pragma once

#include <QJsonObject>
#include <QString>

namespace arris::CredentialStore {

QString filePath(const QString& configDir);
QJsonObject load(const QString& path);
bool save(const QString& path, const QJsonObject& credentials);

} // namespace arris::CredentialStore
