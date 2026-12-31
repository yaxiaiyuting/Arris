#pragma once

#include "core/Models.hpp"
#include <QStringList>

namespace arris::apple {

struct LibraryScan {
    std::vector<SongItem> songs;
    int copied = 0;
    int skipped = 0;
    QString error;
};

// Called off the GUI thread. No files outside the selected set are imported.
LibraryScan importAndScan(const QString& root, const QString& covers, const QStringList& selected);

} // namespace arris::apple
