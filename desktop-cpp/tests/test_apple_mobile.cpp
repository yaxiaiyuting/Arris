#include <QtTest/QtTest>

#include "apple/AppleMediaSource.hpp"
#include "apple/MobileFiles.hpp"
#include "apple/MobilePaths.hpp"
#include "apple/MobileWindow.hpp"
#include "audio/MpvAudioEngine.hpp"
#include "audio/PlaybackController.hpp"
#include "providers/ArtworkCache.hpp"

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <clocale>

using namespace arris;
using namespace arris::apple;

namespace {

// 16-bit mono PCM silence. No dependency on a media server or test recording.
bool silence(const QString& file, int seconds = 12) {
    if (!QDir().mkpath(QFileInfo(file).absolutePath())) return false;
    QFile stream(file);
    if (!stream.open(QFile::WriteOnly)) return false;
    const auto count = quint32(16000 * seconds);
    QDataStream out(&stream);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + count);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(8000)
        << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << count;
    return out.status() == QDataStream::Ok && stream.write(QByteArray(count, 0)) == count;
}

void capture(QWidget& window, const QString& name) {
    QCoreApplication::processEvents();
    const auto dir = qEnvironmentVariable("ARRIS_APPLE_PREVIEW_DIR");
    if (!dir.isEmpty())
        QVERIFY(window.grab().save(QDir(dir).filePath(name + ".png")));
}

} // namespace

class AppleMobileTest final : public QObject {
    Q_OBJECT
private slots:
    void verifiedSources() {
        QTemporaryDir dir;
        const auto path = dir.filePath("流 水 #1 50% & ?.wav");
        QVERIFY(silence(path));
        const auto local = mediaUrl(path);
        QVERIFY(local && local->isLocalFile());
        QCOMPARE(local->toLocalFile(), path);
        QCOMPARE(mediaUrl(local->toString(QUrl::FullyEncoded)), local);
        for (const auto bad : {"file://remote/music", "qrc:/secret", "data:text/plain,oops",
                                "relative.wav", "ftp://host/music", "https://user:pass@host/song",
                                "https://", "http://x/%QQ", "/no/such/file.wav", ""})
            QVERIFY2(!mediaUrl(bad), bad);
        auto web = mediaUrl("http://example.org/a%20b.m4s?k=%26x");
        QVERIFY(web);
        QCOMPARE(web->toEncoded(), "https://example.org/a%20b.m4s?k=%26x");
        QCOMPARE(mediaSuffix(*web), "m4a");
        QCOMPARE(mediaSuffix(QUrl("https://test.example/music.FLAC")), "flac");
        const auto req = mediaRequest(*web, {{"User-Agent","Arris"}, {"Referer","https://example.org/"}});
        QVERIFY(req);
        QCOMPARE(req->rawHeader("User-Agent"), "Arris");
        QCOMPARE(req->attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                 int(QNetworkRequest::NoLessSafeRedirectPolicy));
        QCOMPARE(req->attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(), int(QNetworkRequest::Manual));
        QVERIFY(!mediaRequest(*web, {{"Cookie","unexpected"}}));
        QVERIFY(!mediaRequest(*web, {{"Referer","abc\r\nOther: 1"}}));
        QVERIFY(!mediaRequest(*web, {{"User-Agent",std::string("x\0y", 3)}}));
        QVERIFY(!mediaRequest(QUrl("http://example.org"), {}));
        QVERIFY(!mediaRequest(*local, {}));
    }

    void importAndRelocate() {
        QTemporaryDir dir;
        const auto a = dir.filePath("one/晴空 #2.wav");
        const auto b = dir.filePath("two/晴空 #2.wav");
        const auto bad = dir.filePath("tmp.txt");
        const auto corrupt = dir.filePath("truncated.wav");
        const auto link = dir.filePath("shortcut.wav");
        const auto root = dir.filePath("container-a/Music");
        const auto relocated = dir.filePath("container-b/Music");
        QVERIFY(silence(a));
        QVERIFY(silence(b, 9));
        QVERIFY(silence(bad));
        QFile broken(corrupt);
        QVERIFY(broken.open(QFile::WriteOnly));
        QCOMPARE(broken.write("RIFF"), 4);
        broken.close();
        QVERIFY(QFile::link(a, link));
        const auto result = importAndScan(root, {}, {a, b, a, bad, link, corrupt});
        QVERIFY(result.error.isEmpty());
        QCOMPARE(result.copied, 2);
        QCOMPARE(result.skipped, 3);
        QCOMPARE(QDir(root).entryList(QDir::Files | QDir::Hidden).size(), 2);
        QVERIFY(QFileInfo::exists(corrupt));
        QCOMPARE(result.songs.size(), size_t(2));
        QVERIFY(result.songs[0].id != result.songs[1].id);
        QCOMPARE(QFileInfo(root + "/晴空 #2.wav").size(), QFileInfo(a).size());
        QCOMPARE(QFileInfo(root + "/晴空 #2 (2).wav").size(), QFileInfo(b).size());
        QCOMPARE(importAndScan(root, {}, {a,b}).copied, 0);
        const auto bookmark = persistentPath(root + "/晴空 #2.wav", root);
        QCOMPARE(bookmark, "@Music/晴空 #2.wav");
        QCOMPARE(persistentPath(a, root), a);
        QVERIFY(QDir().mkpath(QFileInfo(relocated).absolutePath()));
        QVERIFY(QDir().rename(root, relocated));
        const auto moved = importAndScan(relocated, {}, {});
        QCOMPARE(moved.songs.size(), result.songs.size());
        QCOMPARE(moved.songs.front().id, result.songs.front().id);
        QCOMPARE(resolvePersistentPath(bookmark, relocated), relocated + "/晴空 #2.wav");
        for (const auto path : {"@Music/../out", "@Music//outside", "@Music/nested/../../out", "@Music/"})
            QVERIFY(resolvePersistentPath(path, relocated).isEmpty());
        QVERIFY(!importAndScan({}, {}, {a}).error.isEmpty());
    }

    void mobileControlsAndRestore() {
        std::setlocale(LC_NUMERIC, "C");
        QTemporaryDir dir;
        const auto a = dir.filePath("files/01 山谷的清晨.wav");
        const auto b = dir.filePath("files/02 夜航 #&% 一首很长很长的曲名用来检查手机布局.wav");
        QVERIFY(silence(a));
        QVERIFY(silence(b));
        SettingsStore settings(dir.filePath("settings.json"));
        LocalLibraryStore library(dir.filePath("library.json"));
        SavedSongsStore likes(dir.filePath("liked.json"));
        ProviderManager providers(nullptr, nullptr, nullptr, &library);
        ArtworkCache art(dir.filePath("cache"));
        MpvAudioEngine engine(nullptr, true);
        QVERIFY(engine.isValid() && engine.isNullAudioOutput());
        const auto state = dir.filePath("playback.json");
        {
            PlaybackController playback(&engine, &providers, nullptr, &settings, nullptr,
                                        &likes, nullptr, nullptr, nullptr, state);
            MobileWindow w(playback, library, likes, art, providers,
                           dir.filePath("Music"), dir.filePath("covers"));
            auto click = [&](const char* name) {
                auto* btn = w.findChild<QPushButton*>(name);
                QVERIFY2(btn && btn->isVisibleTo(&w) && btn->isEnabled(), name);
                QVERIFY2(btn->height() >= 44 && w.rect().contains(btn->mapTo(&w, btn->rect().center())), name);
                QTest::mouseClick(btn, Qt::LeftButton);
                QCoreApplication::processEvents();
            };
            w.resize(390, 844);
            w.show();
            capture(w, "launch");
            auto* list = w.findChild<QListWidget*>("songs");
            auto* progress = w.findChild<QSlider*>("progress");
            QVERIFY(list && progress);
            click("page1");
            w.scan({a,b});
            QTRY_COMPARE_WITH_TIMEOUT(list->count(), 2, 6000);
            capture(w, "library");
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                              list->visualItemRect(list->item(0)).center());
            QTRY_COMPARE_WITH_TIMEOUT(playback.playbackState(), PlaybackState::Playing, 5000);
            QCOMPARE(playback.queue().size(), 2);
            QVERIFY(playback.durationMs() > 11000);
            click("transport");
            QTRY_COMPARE(playback.playbackState(), PlaybackState::Paused);
            QTest::mouseClick(progress, Qt::LeftButton, Qt::NoModifier, progress->rect().center());
            QTRY_VERIFY_WITH_TIMEOUT(playback.positionMs() > 5400 && playback.positionMs() < 6600, 3000);
            const QPoint end(progress->width()*3/4, progress->height()/2);
            QTest::mousePress(progress, Qt::LeftButton, Qt::NoModifier, progress->rect().center());
            QTest::mouseMove(progress, end);
            QVERIFY(progress->isSliderDown());
            QTest::mouseRelease(progress, Qt::LeftButton, Qt::NoModifier, end);
            QTRY_VERIFY_WITH_TIMEOUT(playback.positionMs() > 8500 && playback.positionMs() < 9700, 3000);
            click("like");
            QVERIFY(likes.isLiked(playback.currentSong()->trackKey()));
            capture(w, "player");
            click("page1");
            click("saved");
            QCOMPARE(list->count(), 1);
            click("page3");
            QCOMPARE(list->count(), 2);
            click("next");
            QTRY_COMPARE(playback.queue().currentIndex(), 1);
            QTRY_COMPARE(playback.playbackState(), PlaybackState::Playing);
            click("page0");
            w.resize(320, 568);
            capture(w, "small");
            auto* title = w.findChild<QLabel*>("songTitle");
            QVERIFY(title && title->text().endsWith(QChar(0x2026)));
            w.resize(844, 390);
            click("page2");
            capture(w, "search-landscape");
            QVERIFY(w.findChild<QLineEdit*>("searchText")->isVisible());
            click("page3");
            capture(w, "queue-landscape");
            click("page0");
            click("transport");
            QTRY_COMPARE(playback.playbackState(), PlaybackState::Paused);
            playback.seekMs(3000);
            QTRY_VERIFY(playback.positionMs() >= 2800);
            playback.saveAndStopForExit();
        }
        PlaybackController restored(&engine, &providers, nullptr, &settings, nullptr,
                                    &likes, nullptr, nullptr, nullptr, state);
        restored.restorePlaybackState();
        QCOMPARE(restored.queue().currentIndex(), 1);
        QCOMPARE(restored.queue().size(), 2);
        QVERIFY(restored.positionMs() >= 2800);
        QCOMPARE(restored.playbackState(), PlaybackState::Stopped);
        SavedSongsStore reloaded(dir.filePath("liked.json"));
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.visibleSongs().size(), size_t(1));
    }
};

QTEST_MAIN(AppleMobileTest)
#include "test_apple_mobile.moc"
