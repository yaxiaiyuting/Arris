#include "MobileFiles.hpp"
#include "MobilePaths.hpp"
#include "core/LocalScanner.hpp"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

#include <algorithm>

namespace arris::apple {
namespace {

bool supported(const QFileInfo& file) {
    static const QStringList extensions{"mp3", "flac", "m4a", "wav", "aac"};
    return extensions.contains(file.suffix().toLower());
}

bool sameContents(const QString& lhs, const QString& rhs) {
    QFile a(lhs), b(rhs);
    if (!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly) || a.size() != b.size())
        return false;
    while (!a.atEnd()) {
        const auto data = a.read(256 * 1024);
        if (data.isEmpty() || data != b.read(data.size())) return false;
    }
    return b.atEnd() && a.error() == QFile::NoError && b.error() == QFile::NoError;
}

bool copyTrack(const QString& path, const QString& dst, const QDir& music) {
    // QFile keeps the scoped access obtained by the Qt iOS picker alive.
    // Only publish a complete, scannable file. The temporary file is hidden
    // from the library and automatically removed on errors (e.g. disk full).
    QFile source(path);
    QTemporaryFile temp(music.filePath(".arris-XXXXXX." + QFileInfo(dst).suffix()));
    if (!source.open(QIODevice::ReadOnly) || !temp.open()) return false;
    const auto expected = source.size();
    while (!source.atEnd()) {
        const auto chunk = source.read(256 * 1024);
        if (chunk.isEmpty() || temp.write(chunk) != chunk.size()) return false;
    }
    if (source.error() != QFile::NoError || temp.pos() != expected || !temp.flush()) return false;
    temp.close();
    if (!LocalScanner::scanFile(temp.fileName(), {})) return false;
    if (!temp.rename(dst)) return false; // Never replace an existing file.
    temp.setAutoRemove(false);
    return true;
}

} // namespace

LibraryScan importAndScan(const QString& root, const QString& covers, const QStringList& selected) {
    LibraryScan result;
    if (root.isEmpty() || !QDir().mkpath(root) || QFileInfo(root).isSymLink()) {
        result.error = QStringLiteral("无法打开本机音乐目录。");
        return result;
    }
    const QDir music(QFileInfo(root).canonicalFilePath());
    for (const QString& path : selected) {
        const QFileInfo src(path);
        if (!src.isFile() || !src.isReadable() || src.isSymLink() || !src.size() ||
            !supported(src)) {
            ++result.skipped;
            continue;
        }
        if (src.canonicalFilePath().startsWith(music.absolutePath() + '/')) continue;
        auto dst = music.filePath(src.fileName());
        int index = 1;
        bool duplicate = false;
        while (QFileInfo::exists(dst) || QFileInfo(dst).isSymLink()) {
            if (!QFileInfo(dst).isSymLink() && QFileInfo(dst).isFile() && sameContents(path, dst)) {
                duplicate = true;
                break;
            }
            dst = music.filePath(src.completeBaseName() + QStringLiteral(" (%1).").arg(++index) + src.suffix());
        }
        if (duplicate) continue;
        if (copyTrack(path, dst, music)) ++result.copied;
        else ++result.skipped;
    }
    QDirIterator files(music.absolutePath(), QDir::Files | QDir::NoSymLinks | QDir::Readable,
                       QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const auto path = files.next();
        if (!supported(files.fileInfo()) || !files.fileInfo().size()) continue;
        const auto canonical = files.fileInfo().canonicalFilePath();
        if (!canonical.startsWith(music.absolutePath() + '/')) continue;
        if (auto song = LocalScanner::scanFile(canonical, covers)) {
            const auto relative = music.relativeFilePath(canonical);
            song->id = makeLocalId((QStringLiteral("@Music/") + relative).toStdString());
            song->localPath = QDir(root).filePath(relative).toStdString();
            result.songs.push_back(std::move(*song));
        }
    }
    std::sort(result.songs.begin(), result.songs.end(), [](const auto& a, const auto& b) {
        return a.name == b.name ? a.id < b.id : a.name < b.name;
    });
    return result;
}

} // namespace arris::apple
