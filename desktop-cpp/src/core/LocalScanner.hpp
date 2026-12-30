#pragma once

#include "Models.hpp"

#include <QString>
#include <QStringList>

#include <atomic>
#include <optional>
#include <vector>

namespace arris {

class LocalScanner {
public:
    static constexpr qsizetype kMaxCoverBytes = 4 * 1024 * 1024;

    static QStringList supportedExtensions();
    static bool isSupportedExtension(const QString& path);

    static std::optional<SongItem> scanFile(const QString& path, const QString& coverCacheDir = {});
    static std::vector<SongItem> scanDirectory(const QString& dirPath,
                                               const QString& coverCacheDir = {},
                                               const std::atomic<bool>* cancelFlag = nullptr);
    static std::vector<SongItem> scanDirectories(const QStringList& dirPaths,
                                                 const QString& coverCacheDir = {},
                                                 const std::atomic<bool>* cancelFlag = nullptr);
};

} // namespace arris
