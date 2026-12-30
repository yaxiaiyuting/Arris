#include "core/CredentialStore.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <dpapi.h>
#endif

namespace arris::CredentialStore {

QString filePath(const QString& configDir) {
#ifdef Q_OS_WIN
    return QDir(configDir).filePath(QStringLiteral("credentials.dat"));
#else
    return QDir(configDir).filePath(QStringLiteral("credentials.json"));
#endif
}

#ifdef Q_OS_WIN
namespace {

// Keep DPAPI scoped to the logged-in user. Never fall back to plain JSON.
QByteArray transform(QByteArray bytes, bool protect) {
    if (bytes.isEmpty() || bytes.size() > MAXDWORD) return {};
    DATA_BLOB in{static_cast<DWORD>(bytes.size()), reinterpret_cast<BYTE*>(bytes.data())};
    DATA_BLOB out{};
    const BOOL ok = protect
        ? CryptProtectData(&in, L"Arris", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
        : CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    if (protect) SecureZeroMemory(in.pbData, in.cbData);
    if (!ok) return {};
    QByteArray result(reinterpret_cast<const char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return result;
}

} // namespace
#endif

QJsonObject load(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
#ifdef Q_OS_WIN
    auto payload = transform(f.readAll(), false);
    const auto doc = QJsonDocument::fromJson(payload);
    SecureZeroMemory(payload.data(), payload.size());
    return doc.object();
#else
    return QJsonDocument::fromJson(f.readAll()).object();
#endif
}

bool save(const QString& path, const QJsonObject& credentials) {
    const auto dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) return false;
    auto payload = QJsonDocument(credentials).toJson(QJsonDocument::Compact);
#ifdef Q_OS_WIN
    payload = transform(std::move(payload), true);
    if (payload.isEmpty()) return false;
#else
    if (!QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
        return false;
    }
#endif
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
#ifndef Q_OS_WIN
    // QSaveFile applies its recorded permissions at commit, even after fchmod.
    if (!f.setPermissions(QFile::ReadOwner | QFile::WriteOwner)) return false;
#endif
    return f.write(payload) == payload.size() && f.commit();
}

} // namespace arris::CredentialStore
