#pragma once
#include <QDir>
#include <QStandardPaths>

namespace arris::apple {

// iOS may change the container UUID after a refresh, backup or restore.
inline QString musicDirectory() {
    const auto root = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return root.isEmpty() ? QString{} : QDir(root).filePath(QStringLiteral("Music"));
}

inline QString persistentPath(const QString& path, const QString& root) {
    if (root.isEmpty()) return path;
    const auto relative = QDir(root).relativeFilePath(path);
    if (relative == ".." || relative.startsWith("../") || QDir::isAbsolutePath(relative)) return path;
    return QStringLiteral("@Music/") + relative;
}

inline QString resolvePersistentPath(const QString& path, const QString& root) {
    if (!path.startsWith("@Music/")) return path;
    const auto relative = QDir::cleanPath(path.mid(7));
    if (root.isEmpty() || relative.isEmpty() || relative == "." || relative == ".." ||
        relative.startsWith("../") || QDir::isAbsolutePath(relative)) return {};
    return QDir(root).filePath(relative);
}

} // namespace arris::apple
