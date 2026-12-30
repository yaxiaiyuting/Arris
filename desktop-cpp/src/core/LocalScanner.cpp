#include "LocalScanner.hpp"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QUrl>

#include <cstring>

#include <taglib/attachedpictureframe.h>
#include <taglib/audioproperties.h>
#include <taglib/fileref.h>
#include <taglib/flacfile.h>
#include <taglib/flacpicture.h>
#include <taglib/id3v2tag.h>
#include <taglib/mp4coverart.h>
#include <taglib/mp4file.h>
#include <taglib/mpegfile.h>
#include <taglib/tag.h>

namespace arris {

namespace {

QString tagStringToQ(const TagLib::String& s) {
    if (s.isEmpty()) return {};
    return QString::fromStdString(s.to8Bit(true)).trimmed();
}

bool isUrlReferenceMime(const TagLib::String& mime) {
    return tagStringToQ(mime) == QStringLiteral("-->");
}

bool isValidImageMagic(const QByteArray& data) {
    const auto sz = data.size();
    if (sz < 4 || sz > LocalScanner::kMaxCoverBytes) return false;
    const auto* b = reinterpret_cast<const unsigned char*>(data.constData());
    // JPEG: FF D8 FF
    if (b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) return true;
    // PNG: 89 50 4E 47 0D 0A 1A 0A
    if (sz >= 8 && b[0] == 0x89 && b[1] == 0x50 && b[2] == 0x4E && b[3] == 0x47 &&
        b[4] == 0x0D && b[5] == 0x0A && b[6] == 0x1A && b[7] == 0x0A) {
        return true;
    }
    // WebP: RIFF....WEBP
    if (sz >= 12 && std::memcmp(b, "RIFF", 4) == 0 && std::memcmp(b + 8, "WEBP", 4) == 0) {
        return true;
    }
    // GIF: GIF87a / GIF89a
    if (sz >= 6 && (std::memcmp(b, "GIF87a", 6) == 0 || std::memcmp(b, "GIF89a", 6) == 0)) {
        return true;
    }
    // BMP: BM
    if (b[0] == 'B' && b[1] == 'M') return true;
    return false;
}

QByteArray copyBounded(const TagLib::ByteVector& vec) {
    if (vec.isEmpty()) return {};
    if (static_cast<qsizetype>(vec.size()) > LocalScanner::kMaxCoverBytes) return {};
    QByteArray out(vec.data(), static_cast<qsizetype>(vec.size()));
    if (!isValidImageMagic(out)) return {};
    return out;
}

QByteArray extractFlacCoverFromFile(TagLib::FLAC::File* file) {
    if (!file || !file->isValid()) return {};
    const auto pics = file->pictureList();
    if (pics.isEmpty()) return {};

    const TagLib::FLAC::Picture* chosen = nullptr;
    for (const auto* pic : pics) {
        if (!pic || pic->data().isEmpty()) continue;
        if (isUrlReferenceMime(pic->mimeType())) continue;
        if (static_cast<qsizetype>(pic->data().size()) > LocalScanner::kMaxCoverBytes) continue;
        if (!chosen) chosen = pic;
        if (pic->type() == TagLib::FLAC::Picture::FrontCover) {
            chosen = pic;
            break;
        }
    }
    if (!chosen) return {};
    return copyBounded(chosen->data());
}

QByteArray extractMp3CoverFromFile(TagLib::MPEG::File* file) {
    if (!file || !file->isValid()) return {};
    auto* id3 = file->ID3v2Tag(false);
    if (!id3) return {};

    // Const-safe lookup: avoids FrameListMap::operator[] mutation/UB.
    const auto frames = id3->frameList("APIC");
    if (frames.isEmpty()) return {};

    const TagLib::ID3v2::AttachedPictureFrame* chosen = nullptr;
    for (auto* frame : frames) {
        auto* pic = dynamic_cast<const TagLib::ID3v2::AttachedPictureFrame*>(frame);
        if (!pic || pic->picture().isEmpty()) continue;
        if (isUrlReferenceMime(pic->mimeType())) continue;
        if (static_cast<qsizetype>(pic->picture().size()) > LocalScanner::kMaxCoverBytes) continue;
        if (!chosen) chosen = pic;
        if (pic->type() == TagLib::ID3v2::AttachedPictureFrame::FrontCover) {
            chosen = pic;
            break;
        }
    }
    if (!chosen) return {};
    return copyBounded(chosen->picture());
}

QByteArray extractMp4CoverFromFile(TagLib::MP4::File* file) {
    if (!file || !file->isValid() || !file->tag()) return {};
    auto* tag = file->tag();
    if (!tag->contains("covr")) return {};
    const auto list = tag->item("covr").toCoverArtList();
    for (const auto& art : list) {
        if (art.data().isEmpty()) continue;
        if (static_cast<qsizetype>(art.data().size()) > LocalScanner::kMaxCoverBytes) continue;
        QByteArray out = copyBounded(art.data());
        if (!out.isEmpty()) return out;
    }
    return {};
}

QString extractAndCacheCover(const QFileInfo& sourceInfo,
                             const QString& canonicalPath,
                             TagLib::File* openedFile,
                             const QString& coverCacheDir) {
    if (coverCacheDir.isEmpty() || !openedFile) return {};

    // Include source mtime and file size in the cache key so re-tagged files invalidate stale covers.
    const int64_t mtimeMs = sourceInfo.lastModified().toMSecsSinceEpoch();
    const int64_t fileSize = sourceInfo.size();
    const std::string keyInput = canonicalPath.toStdString() + "|" +
                                 std::to_string(mtimeMs) + "|" +
                                 std::to_string(fileSize);
    const uint64_t hash = fnv1a64(keyInput);
    const QString fileName = QStringLiteral("%1.img").arg(hash, 16, 16, QLatin1Char('0'));
    const QString coverPath = QDir::cleanPath(coverCacheDir + QLatin1Char('/') + fileName);

    const QFileInfo existing(coverPath);
    if (existing.exists() && existing.size() > 0) {
        return coverPath;
    }

    QByteArray coverData;
    try {
        if (auto* flac = dynamic_cast<TagLib::FLAC::File*>(openedFile)) {
            coverData = extractFlacCoverFromFile(flac);
        } else if (auto* mpeg = dynamic_cast<TagLib::MPEG::File*>(openedFile)) {
            coverData = extractMp3CoverFromFile(mpeg);
        } else if (auto* mp4 = dynamic_cast<TagLib::MP4::File*>(openedFile)) {
            coverData = extractMp4CoverFromFile(mp4);
        }
    } catch (...) {
        return {};
    }

    if (coverData.isEmpty()) return {};

    if (!QDir().mkpath(coverCacheDir)) return {};
    QSaveFile out(coverPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return {};
    if (out.write(coverData) != coverData.size()) {
        out.cancelWriting();
        return {};
    }
    if (!out.commit()) return {};
    return coverPath;
}

} // namespace

QStringList LocalScanner::supportedExtensions() {
    static const QStringList kExts = {
        QStringLiteral("flac"),
        QStringLiteral("mp3"),
        QStringLiteral("m4a"),
        QStringLiteral("ogg"),
        QStringLiteral("opus"),
        QStringLiteral("wav"),
        QStringLiteral("aac"),
        QStringLiteral("ape"),
    };
    return kExts;
}

bool LocalScanner::isSupportedExtension(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    return supportedExtensions().contains(ext);
}

std::optional<SongItem> LocalScanner::scanFile(const QString& path, const QString& coverCacheDir) {
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) return std::nullopt;
    if (!isSupportedExtension(fi.fileName())) return std::nullopt;

    QString canonicalPath = fi.canonicalFilePath();
    if (canonicalPath.isEmpty()) canonicalPath = fi.absoluteFilePath();
    const std::string canonicalUtf8 = canonicalPath.toStdString();

    SongItem item;
    item.id = makeLocalId(canonicalUtf8);
    item.source = std::string(sourceKey(MusicSource::Local));
    item.localPath = canonicalUtf8;

    QString title;
    QString artist;
    QString albumName;
    QString coverPath;

    try {
#ifdef Q_OS_WIN
        const auto nativePath = QDir::toNativeSeparators(canonicalPath).toStdWString();
        TagLib::FileRef ref(nativePath.c_str(), true, TagLib::AudioProperties::Fast);
#else
        const QByteArray nativePath = QFile::encodeName(canonicalPath);
        TagLib::FileRef ref(nativePath.constData(), true, TagLib::AudioProperties::Fast);
#endif
        if (ref.isNull() || !ref.file() || !ref.file()->isValid()) {
            return std::nullopt;
        }
        const auto* tag = ref.tag();
        const auto* props = ref.audioProperties();
        const bool hasAudioProps =
            props && (props->lengthInMilliseconds() > 0 ||
                      props->sampleRate() > 0 ||
                      props->bitrate() > 0);
        if (!hasAudioProps && (!tag || tag->isEmpty())) {
            return std::nullopt;
        }
        if (tag) {
            title = tagStringToQ(tag->title());
            artist = tagStringToQ(tag->artist());
            albumName = tagStringToQ(tag->album());
        }
        if (props) {
            const int durMs = props->lengthInMilliseconds();
            if (durMs > 0) {
                item.durationMs = static_cast<int64_t>(durMs);
            }
        }
        if (!coverCacheDir.isEmpty()) {
            coverPath = extractAndCacheCover(fi, canonicalPath, ref.file(), coverCacheDir);
        }
    } catch (...) {
        return std::nullopt;
    }

    if (title.isEmpty()) {
        title = fi.completeBaseName();
    }
    item.name = title.toStdString();

    if (!artist.isEmpty()) {
        ArtistItem ar;
        ar.name = artist.toStdString();
        item.artists.push_back(std::move(ar));
    }

    if (!albumName.isEmpty() || !coverPath.isEmpty()) {
        AlbumItem al;
        if (!albumName.isEmpty()) al.name = albumName.toStdString();
        if (!coverPath.isEmpty()) {
            al.picUrl = QUrl::fromLocalFile(coverPath).toString().toStdString();
        }
        item.album = std::move(al);
    }

    return item;
}

std::vector<SongItem> LocalScanner::scanDirectory(const QString& dirPath,
                                                  const QString& coverCacheDir,
                                                  const std::atomic<bool>* cancelFlag) {
    std::vector<SongItem> out;
    if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) return out;
    const QFileInfo rootInfo(dirPath);
    if (!rootInfo.exists() || !rootInfo.isDir()) return out;

    QSet<QString> seenPaths;
    QDirIterator it(dirPath, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) break;
        const QString filePath = it.next();
        if (!isSupportedExtension(filePath)) continue;
        const QFileInfo fi(filePath);
        const QString key = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
        if (seenPaths.contains(key)) continue;
        seenPaths.insert(key);

        if (auto item = scanFile(key, coverCacheDir)) {
            out.push_back(std::move(*item));
        }
    }
    return out;
}

std::vector<SongItem> LocalScanner::scanDirectories(const QStringList& dirPaths,
                                                    const QString& coverCacheDir,
                                                    const std::atomic<bool>* cancelFlag) {
    std::vector<SongItem> out;
    QSet<int64_t> seenIds;
    for (const auto& dir : dirPaths) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) break;
        auto items = scanDirectory(dir, coverCacheDir, cancelFlag);
        for (auto& item : items) {
            if (!seenIds.contains(item.id)) {
                seenIds.insert(item.id);
                out.push_back(std::move(item));
            }
        }
    }
    return out;
}

} // namespace arris
