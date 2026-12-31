#include "MobileWindow.hpp"
#include "MobileFiles.hpp"

#include "audio/PlaybackController.hpp"
#include "core/LocalScanner.hpp"
#include "providers/ArtworkCache.hpp"
#include "ui/widgets/ArrisIcons.hpp"

#include <QButtonGroup>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScroller>
#include <QSlider>
#include <QStackedWidget>
#include <QStyleOptionSlider>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cmath>

namespace arris::apple {
namespace {

const QColor mint("#9BE9C4");
const QColor ink("#11271F");
const QColor bright("#F0F6F4");
const QColor muted("#A2B7AE");

QString timeLabel(qint64 ms) {
    const auto seconds = std::max<qint64>(0, ms) / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

QLabel* label(QWidget* parent, const QString& text, const char* style = "") {
    auto* out = new QLabel(text, parent);
    out->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    out->setTextFormat(Qt::PlainText);
    out->setStyleSheet(QString::fromLatin1(style));
    out->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return out;
}

QPushButton* button(QWidget* host, const QString& name, const QString& text) {
    auto* result = new QPushButton(text, host);
    result->setObjectName(name);
    result->setAccessibleName(text);
    result->setMinimumHeight(44);
    result->setFocusPolicy(Qt::NoFocus);
    result->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return result;
}

void glyph(QPushButton* btn, ArrisIcon icon, const QColor& color, int size = 23) {
    btn->setIcon(ArrisIcons::toQIcon(icon, color, size));
    btn->setIconSize({size, size});
}

QPushButton* iconButton(QWidget* host, const QString& name, const QString& title, ArrisIcon icon) {
    auto* result = button(host, name, title);
    result->setText({});
    result->setFixedSize(46, 46);
    glyph(result, icon, bright);
    return result;
}

QString sourceLabel(const SongItem& song) {
    switch (song.resolvedSource()) {
    case MusicSource::Local: return QStringLiteral("本机");
    case MusicSource::Bilibili: return QStringLiteral("哔哩哔哩");
    case MusicSource::QqMusic: return QStringLiteral("QQ 音乐");
    default: return QStringLiteral("网易云");
    }
}

// The desktop slider pages one step on a groove click. A player needs to
// scrub to the finger location, including when the gesture is just a tap.
class SeekSlider final : public QSlider {
public:
    explicit SeekSlider(QWidget* parent) : QSlider(Qt::Horizontal, parent) {}

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return event->ignore();
        setSliderDown(true);
        moveTo(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!isSliderDown()) return event->ignore();
        moveTo(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || !isSliderDown()) return event->ignore();
        moveTo(event);
        setSliderDown(false);
    }

private:
    void moveTo(QMouseEvent* event) {
        QStyleOptionSlider opt;
        initStyleOption(&opt);
        const auto handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
        const int span = std::max(1, width() - handle.width());
        setSliderPosition(QStyle::sliderValueFromPosition(minimum(), maximum(),
                          qRound(event->position().x()) - handle.width()/2, span, opt.upsideDown));
        event->accept();
    }
};

class TrackDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {10, 62}; }
    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const auto rect = option.rect.adjusted(0, 2, 0, -2);
        const bool playing = index.data(Qt::UserRole + 1).toBool();
        painter->setPen(Qt::NoPen);
        if (playing || option.state.testFlag(QStyle::State_Selected)) {
            painter->setBrush(QColor("#1B352D"));
            painter->drawRoundedRect(rect, 13, 13);
        }
        if (playing) {
            ArrisIcons::draw(*painter, ArrisIcon::AudioWave, QRectF(rect.left()+10, rect.center().y()-10, 20, 20), mint);
        } else {
            painter->setPen(muted);
            QFont rank = option.font;
            rank.setPixelSize(12);
            painter->setFont(rank);
            painter->drawText(rect.adjusted(1, 0, 0, 0).left(), rect.top(), 38, rect.height(),
                              Qt::AlignCenter, QString::number(index.row()+1));
        }
        const int x = rect.left() + 42, width = std::max(0, rect.width() - 52);
        auto draw = [&](int y, const QString& line, int px, const QColor& color, bool strong) {
            QFont font = option.font;
            font.setPixelSize(px);
            font.setWeight(strong ? QFont::DemiBold : QFont::Normal);
            painter->setFont(font);
            painter->setPen(color);
            painter->drawText(QRect(x, rect.top() + y, width, 22), Qt::AlignLeft | Qt::AlignVCenter,
                              QFontMetrics(font).elidedText(line, Qt::ElideRight, width));
        };
        draw(7, index.data().toString(), 16, playing ? mint : bright, true);
        draw(30, index.data(Qt::UserRole).toString(), 12, muted, false);
        painter->restore();
    }
};

} // namespace

class AlbumTile final : public QWidget {
public:
    explicit AlbumTile(QWidget* parent) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    }
    void display(const QPixmap& cover) { photo = cover; update(); }

protected:
    void paintEvent(QPaintEvent*) override {
        const int side = std::min({width() - 8, height() - 8, 480});
        if (side < 4) return;
        const QRectF box((width()-side)/2.0, (height()-side)/2.0, side, side);
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const qreal r = std::min(28.0, side * 0.09);
        QPainterPath tile;
        tile.addRoundedRect(box, r, r);
        p.setClipPath(tile);
        if (!photo.isNull()) {
            const auto n = std::min(photo.width(), photo.height());
            p.drawPixmap(box, photo, QRectF((photo.width()-n)/2.0, (photo.height()-n)/2.0, n, n));
        } else {
            QLinearGradient g(box.topLeft(), box.bottomRight());
            g.setColorAt(0, QColor("#294E42"));
            g.setColorAt(0.62, QColor("#132D27"));
            g.setColorAt(1, QColor("#204636"));
            p.fillRect(box, g);
            p.translate(box.center());
            p.scale(side/300.0, side/300.0);
            p.setBrush(QColor("#0D1B18"));
            p.setPen(QColor("#456D5B"));
            p.drawEllipse(QPointF(), 131, 131);
            p.setBrush(Qt::NoBrush);
            for (int i = 58; i <= 128; i += 4) {
                p.setPen(QPen(QColor(136,216,177,i%3 ? 33 : 72), 0.8));
                p.drawEllipse(QPointF(), i, i);
            }
            QPainterPath center;
            center.addEllipse(QPointF(), 52, 52);
            p.setClipPath(center, Qt::IntersectClip);
            p.drawPixmap(QRect(-52, -52, 104, 104), logo);
        }
    }
private:
    QPixmap photo;
    QPixmap logo = QIcon(":/icons/tux-launcher.svg").pixmap(256);
};

MobileWindow::MobileWindow(PlaybackController& controller, LocalLibraryStore& local,
                           SavedSongsStore& liked, ArtworkCache& art, ProviderManager& service,
                           QString root, QString cache, QWidget* parent)
    : QWidget(parent), player(controller), library(local), saved(liked), artwork(art), providers(service),
      musicDirectory(std::move(root)), covers(std::move(cache)) {
    setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea);
    setObjectName("mobileArris");
    setWindowTitle("Arris");
    build();
    connect(&player, &PlaybackController::currentSongChanged, this, [this] { updateSong(); });
    connect(&player, &PlaybackController::playbackStateChanged, this, [this] { updateControls(); });
    connect(&player, &PlaybackController::queueChanged, this, [this] {
        if (page == Page::Queue) updateList();
    });
    connect(&player, &PlaybackController::queueModeChanged, this, [this] { updateControls(); });
    connect(&player, &PlaybackController::activeLyricLineChanged, this, [this](const QString& line) {
        lyric->setText(line);
    });
    connect(&player, &PlaybackController::positionChanged, this, &MobileWindow::updateProgress);
    connect(&player, &PlaybackController::statusMessage, this, &MobileWindow::notify);
    updateSong();
    setPage(Page::Playing);
}

void MobileWindow::build() {
    setStyleSheet(QStringLiteral(R"(
        QWidget#mobileArris {background:#0C1614; color:#F0F6F4;}
        QLabel {color:#F0F6F4; background:transparent; font-size:14px;}
        QPushButton {font-size:15px; font-weight:600; background:transparent;
                     border:none; color:#A2B7AE; padding:0; border-radius:14px;}
        QPushButton:pressed {background:#29453C;}
        QPushButton:checked {background:#203F35; color:#9BE9C4;}
        QPushButton:disabled {color:#60756B;}
        QPushButton#transport {background:#9BE9C4; border-radius:32px;}
        QPushButton#transport:pressed {background:#68C6A3;}
        QPushButton#add, QPushButton#find, QPushButton#startImport {background:#9BE9C4; color:#11271F;}
        QPushButton#add:pressed, QPushButton#find:pressed, QPushButton#startImport:pressed {background:#68C6A3;}
        QPushButton#rescan, QPushButton#saved {background:#1A302A; color:#B6E5CB;}
        QLineEdit {background:#192C27; color:#F0F6F4; border:1px solid #315345;
                   border-radius:14px; padding:0 12px; font-size:16px; selection-background-color:#305E4E;}
        QListWidget {background:transparent; color:#F0F6F4; border:none; outline:none;}
        QSlider::groove:horizontal {height:5px; border-radius:2px; background:#2A423B;}
        QSlider::sub-page:horizontal {background:#9BE9C4; border-radius:2px;}
        QSlider::handle:horizontal {background:#E1F9EA; width:16px; margin:-6px 0; border-radius:8px;}
    )"));
    auto* body = new QVBoxLayout(this);
    body->setSizeConstraint(QLayout::SetNoConstraint);
    body->setContentsMargins(18, 9, 18, 14);
    body->setSpacing(7);
    brand = new QWidget(this);
    auto* headline = new QHBoxLayout(brand);
    headline->setContentsMargins(2, 0, 2, 0);
    auto* wordmark = label(brand, "Arris", "font-size:25px;font-weight:800;letter-spacing:0.7px;");
    wordmark->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    headline->addWidget(wordmark, 1);
    auto* chip = label(brand, "1.0.1   /   预览版", "color:#95B7A9;font-size:12px;");
    chip->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    headline->addWidget(chip, 1);
    brand->setFixedHeight(38);
    body->addWidget(brand);
    auto* nav = new QHBoxLayout;
    nav->setSpacing(4);
    const QStringList names{"播放", "曲库", "搜索", "队列"};
    for (int i = 0; i < 4; ++i) {
        auto* tab = button(this, QStringLiteral("page%1").arg(i), names.at(i));
        tab->setCheckable(true);
        tab->setMinimumWidth(42);
        nav->addWidget(tab, 1);
        tabs[i] = tab;
        connect(tab, &QPushButton::clicked, this, [this,i] { setPage(Page(i)); });
    }
    body->addLayout(nav);

    content = new QStackedWidget(this);
    content->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    auto* playing = new QWidget(content);
    auto* details = new QVBoxLayout(playing);
    details->setContentsMargins(0, 2, 0, 0);
    details->setSpacing(6);
    cover = new AlbumTile(playing);
    details->addWidget(cover, 1);
    title = label(playing, {}, "font-size:24px;font-weight:700;");
    title->setObjectName("songTitle");
    artist = label(playing, {}, "font-size:15px;color:#A6C2B5;");
    lyric = label(playing, {}, "font-size:16px;color:#9BE9C4;font-weight:500;");
    lyric->setFixedHeight(43);
    lyric->setWordWrap(true);
    details->addWidget(title);
    details->addWidget(artist);
    details->addWidget(lyric);
    auto* start = button(playing, "startImport", "从文件导入");
    start->setFixedWidth(160);
    connect(start, &QPushButton::clicked, this, &MobileWindow::importFiles);
    details->addWidget(start, 0, Qt::AlignHCenter);
    content->addWidget(playing);

    auto* browser = new QWidget(content);
    auto* stack = new QVBoxLayout(browser);
    stack->setContentsMargins(0, 4, 0, 0);
    stack->setSpacing(8);
    libraryTools = new QWidget(browser);
    auto* lib = new QHBoxLayout(libraryTools);
    lib->setContentsMargins(0,0,0,0);
    addButton = button(libraryTools, "add", "导入");
    refreshButton = button(libraryTools, "rescan", "刷新");
    savedButton = button(libraryTools, "saved", "我的收藏");
    lib->addWidget(addButton);
    lib->addWidget(refreshButton);
    lib->addWidget(savedButton);
    connect(addButton, &QPushButton::clicked, this, &MobileWindow::importFiles);
    connect(refreshButton, &QPushButton::clicked, this, [this] { favorites = false; scan(); });
    connect(savedButton, &QPushButton::clicked, this, [this] { favorites = !favorites; updateList(); });
    stack->addWidget(libraryTools);

    searchTools = new QWidget(browser);
    auto* tools = new QHBoxLayout(searchTools);
    tools->setContentsMargins(0,0,0,0);
    query = new QLineEdit(searchTools);
    query->setObjectName("searchText");
    query->setClearButtonEnabled(true);
    query->setPlaceholderText("输入歌名或歌手");
    query->setFixedHeight(44);
    query->setMinimumWidth(0);
    tools->addWidget(query, 1);
    auto* find = button(searchTools, "find", "搜索");
    find->setFixedWidth(66);
    tools->addWidget(find);
    stack->addWidget(searchTools);
    connect(find, &QPushButton::clicked, this, &MobileWindow::search);
    connect(query, &QLineEdit::returnPressed, this, &MobileWindow::search);
    connect(query, &QLineEdit::textEdited, this, [this] {
        ++searchGeneration;
        results.clear();
        searchHint.clear();
        updateList();
    });
    empty = label(browser, {}, "font-size:15px;color:#A2B7AE;");
    empty->setWordWrap(true);
    empty->setObjectName("empty");
    stack->addWidget(empty, 1);
    list = new QListWidget(browser);
    list->setObjectName("songs");
    list->setItemDelegate(new TrackDelegate(list));
    list->setUniformItemSizes(true);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setFocusPolicy(Qt::NoFocus);
    QScroller::grabGesture(list->viewport(), QScroller::TouchGesture);
    connect(list, &QListWidget::itemClicked, this, [this](auto* item) { playRow(list->row(item)); });
    stack->addWidget(list, 1);
    content->addWidget(browser);
    body->addWidget(content, 1);

    message = label(this, {});
    message->setObjectName("notice");
    message->setWordWrap(true);
    message->setMaximumHeight(44);
    message->hide();
    messageTimeout = new QTimer(this);
    messageTimeout->setSingleShot(true);
    connect(messageTimeout, &QTimer::timeout, message, &QWidget::hide);
    body->addWidget(message);
    footer = label(this, {}, "font-size:15px;font-weight:600;");
    body->addWidget(footer);
    seek = new SeekSlider(this);
    seek->setObjectName("progress");
    seek->setAccessibleName("播放进度");
    seek->setRange(0, 10000);
    seek->setFixedHeight(44);
    connect(seek, &QSlider::sliderMoved, this, [this](int value) {
        elapsed->setText(timeLabel(std::llround(player.durationMs() * (value / 10000.0))));
    });
    connect(seek, &QSlider::sliderReleased, this, [this] {
        player.seekMs(std::llround(player.durationMs() * (seek->value() / 10000.0)));
    });
    body->addWidget(seek);
    auto* times = new QHBoxLayout;
    elapsed = label(this, "0:00", "font-size:12px;color:#A2B7AE;");
    elapsed->setAlignment(Qt::AlignLeft);
    duration = label(this, "0:00", "font-size:12px;color:#A2B7AE;");
    duration->setAlignment(Qt::AlignRight);
    times->addWidget(elapsed, 1);
    times->addWidget(duration, 1);
    body->addLayout(times);

    auto* transport = new QHBoxLayout;
    transport->setSpacing(2);
    modeButton = iconButton(this, "mode", "播放模式", ArrisIcon::RepeatAll);
    auto* prev = iconButton(this, "previous", "上一首", ArrisIcon::Previous);
    playButton = iconButton(this, "transport", "播放", ArrisIcon::Play);
    playButton->setFixedSize(64, 64);
    auto* next = iconButton(this, "next", "下一首", ArrisIcon::Next);
    likeButton = iconButton(this, "like", "收藏", ArrisIcon::HeartOutline);
    for (auto* b : {modeButton, prev, playButton, next, likeButton}) {
        if (b != modeButton) transport->addStretch();
        transport->addWidget(b);
    }
    connect(prev, &QPushButton::clicked, &player, &PlaybackController::previous);
    connect(next, &QPushButton::clicked, this, [this] { player.next(); });
    connect(playButton, &QPushButton::clicked, this, [this] {
        if (player.currentSong()) player.togglePlayPause();
        else if (!library.songs().empty()) player.playList(library.songs());
        else setPage(Page::Library);
    });
    connect(modeButton, &QPushButton::clicked, this, [this] {
        player.cycleQueueMode();
        notify(modeDisplayName(player.queue().mode()));
    });
    connect(likeButton, &QPushButton::clicked, this, [this] {
        if (const auto song = player.currentSong()) {
            notify(saved.toggleLike(*song) ? "已加入收藏" : "已取消收藏");
            updateControls();
            if (page == Page::Library && favorites) updateList();
        }
    });
    body->addLayout(transport);
}

void MobileWindow::setPage(Page value) {
    page = value;
    for (int i = 0; i < 4; ++i) tabs[i]->setChecked(i == int(page));
    if (page != Page::Search) query->clearFocus();
    content->setCurrentIndex(page == Page::Playing ? 0 : 1);
    libraryTools->setVisible(page == Page::Library);
    searchTools->setVisible(page == Page::Search);
    updateLayoutMode();
    if (page != Page::Playing) updateList();
}

void MobileWindow::updateList() {
    if (page == Page::Playing) return;
    QString hint;
    if (page == Page::Library) {
        savedButton->setText(favorites ? "本机音乐" : "我的收藏");
        listed = favorites ? saved.visibleSongs() : library.songs();
        hint = favorites ? "点播放页的爱心收藏歌曲" : "从「文件」导入音频，或把歌曲放进\nArris 的 Music 目录后点刷新";
        if (scanning) hint = "正在读取本机音乐…";
    } else if (page == Page::Search) {
        listed = results;
        hint = searchHint.isEmpty() ? QStringLiteral("搜索网易云音乐、QQ 音乐和哔哩哔哩") : searchHint;
    } else {
        listed = player.queue().songs();
        hint = "从曲库或搜索结果选择一首歌";
    }
    list->clear();
    empty->setText(hint);
    empty->setVisible(listed.empty());
    list->setVisible(!listed.empty());
    const auto current = player.currentSong();
    for (const auto& song : listed) {
        auto* item = new QListWidgetItem(song.nameQ(), list);
        const QString by = song.artistDisplay();
        const QString detail = by.isEmpty() ? sourceLabel(song) : by + "    ·    " + sourceLabel(song);
        item->setData(Qt::UserRole, detail);
        item->setData(Qt::UserRole + 1, current && current->trackKey() == song.trackKey());
        item->setData(Qt::AccessibleTextRole, song.nameQ() + " " + detail);
    }
    if (page == Page::Queue && player.queue().currentIndex() >= 0)
        list->scrollToItem(list->item(player.queue().currentIndex()), QAbstractItemView::PositionAtCenter);
}

void MobileWindow::playRow(int row) {
    if (row < 0 || row >= static_cast<int>(listed.size())) return;
    const bool alreadyQueued = page == Page::Queue;
    setPage(Page::Playing);
    if (alreadyQueued) player.playIndex(row);
    else player.playList(listed, row);
}

void MobileWindow::notify(const QString& text, bool error) {
    if (text.isEmpty()) return;
    message->setText(text);
    message->setStyleSheet(error ? "font-size:13px;color:#FFBEA6;" : "font-size:13px;color:#9BE9C4;");
    message->show();
    messageTimeout->start(error ? 5000 : 2400);
}

void MobileWindow::scan(const QStringList& imports) {
    if (scanning) return;
    scanning = true;
    refreshButton->setEnabled(false);
    addButton->setEnabled(false);
    if (page == Page::Library) updateList();
    auto* work = new QFutureWatcher<LibraryScan>(this);
    connect(work, &QFutureWatcher<LibraryScan>::finished, this, [this, work, requested = !imports.empty()] {
        work->deleteLater();
        const auto result = work->result();
        scanning = false;
        refreshButton->setEnabled(true);
        addButton->setEnabled(true);
        if (!result.error.isEmpty()) {
            notify(result.error, true);
        } else {
            library.setSongs(result.songs);
            if (requested || result.skipped) {
                auto summary = QStringLiteral("新导入 %1 首，本机共 %2 首").arg(result.copied).arg(result.songs.size());
                if (result.skipped) summary += QStringLiteral("，跳过 %1 个文件").arg(result.skipped);
                notify(summary, result.skipped != 0);
            }
        }
        if (page == Page::Library) updateList();
        updateLayoutMode();
    });
    work->setFuture(QtConcurrent::run(importAndScan, musicDirectory, covers, imports));
}

void MobileWindow::importFiles() {
    if (scanning) {
        notify(QStringLiteral("正在读取曲库，请稍后导入。"));
        return;
    }
    // Qt registers the iOS security-scoped URLs from the document picker.
    // Use Qt file I/O to keep our own copy under Documents/Music.
    auto* picker = new QFileDialog(this, QStringLiteral("导入音频"));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setFileMode(QFileDialog::ExistingFiles);
    picker->setAcceptMode(QFileDialog::AcceptOpen);
    picker->setNameFilter(QStringLiteral("音频 (*.mp3 *.flac *.m4a *.wav *.aac)"));
    connect(picker, &QFileDialog::filesSelected, this, [this](const QStringList& paths) {
        if (paths.isEmpty()) return;
        favorites = false;
        setPage(Page::Library);
        scan(paths);
    });
    picker->open();
}

void MobileWindow::search() {
    const auto keywords = query->text().trimmed();
    if (keywords.isEmpty()) return;
    query->clearFocus();
    const auto generation = ++searchGeneration;
    results.clear();
    searchHint = "正在搜索…";
    updateList();
    QPointer<MobileWindow> guard(this);
    providers.searchAllProgressive(keywords, SearchType::Songs, 1, 24,
        [guard, generation](const SearchResult& result) {
            if (!guard || generation != guard->searchGeneration) return;
            guard->results = result.songs;
            bool pending = false, online = false;
            for (const auto& status : result.statuses) {
                pending |= status.pending;
                online |= status.ok;
            }
            guard->searchHint = pending ? "正在搜索…" : (online ? "没有找到匹配的歌曲" : "暂时无法搜索，请检查网络后重试");
            if (guard->page == Page::Search) guard->updateList();
        });
}

void MobileWindow::updateSong() {
    const auto song = player.currentSong();
    const auto generation = ++coverGeneration;
    cover->display({});
    if (song) {
        if (!song->coverUrl().isEmpty()) {
            QPointer<MobileWindow> guard(this);
            artwork.loadImage(song->coverUrl(), 768, [guard, generation](const QPixmap& image) {
                if (guard && guard->coverGeneration == generation) guard->cover->display(image);
            });
        }
        lyric->setText(player.currentLyricLine());
    } else {
        lyric->clear();
    }
    updateLayoutMode();
    updateControls();
    updateProgress(player.positionMs(), player.durationMs());
    if (page != Page::Playing) updateList();
}

void MobileWindow::updateControls() {
    const auto song = player.currentSong();
    const bool active = player.playbackState() == PlaybackState::Playing ||
                        player.playbackState() == PlaybackState::Loading;
    glyph(playButton, active ? ArrisIcon::Pause : ArrisIcon::Play, ink, 31);
    playButton->setAccessibleName(active ? "暂停" : "播放");
    const bool liked = song && saved.isLiked(song->trackKey());
    likeButton->setEnabled(song.has_value());
    glyph(likeButton, liked ? ArrisIcon::HeartFilled : ArrisIcon::HeartOutline, liked ? mint : muted);
    likeButton->setAccessibleName(liked ? "取消收藏" : "收藏");
    ArrisIcon icon = ArrisIcon::RepeatAll;
    switch (player.queue().mode()) {
    case QueueMode::Single: icon = ArrisIcon::RepeatOne; break;
    case QueueMode::Shuffle: icon = ArrisIcon::Shuffle; break;
    case QueueMode::Line: icon = ArrisIcon::RepeatLine; break;
    case QueueMode::Infinity: icon = ArrisIcon::InfinityFm; break;
    default: break;
    }
    glyph(modeButton, icon, mint);
    modeButton->setAccessibleName(modeDisplayName(player.queue().mode()));
}

void MobileWindow::updateProgress(qint64 current, qint64 total) {
    seek->setEnabled(total > 0);
    if (!seek->isSliderDown()) {
        seek->setValue(total > 0 ? int(std::clamp(current * 10000.0 / total, 0.0, 10000.0)) : 0);
        elapsed->setText(timeLabel(current));
    }
    duration->setText(timeLabel(total));
}

void MobileWindow::updateLayoutMode() {
    const auto song = player.currentSong();
    const bool playing = page == Page::Playing;
    const int usable = contentsRect().height();
    compact = usable < 500;
    brand->setVisible(!compact);
    footer->setVisible(!playing && !compact && song.has_value());
    lyric->setVisible(song && !compact);
    cover->setVisible(!compact);
    artist->setVisible(!compact || usable >= 360);
    auto* start = findChild<QPushButton*>("startImport");
    start->setVisible(!song && (!compact || usable >= 345));
    const int available = std::max(1, contentsRect().width() - 40);
    const QString titleText = song ? song->nameQ() : QStringLiteral("从一首歌开始");
    const QString by = song ? song->artistDisplay() : QStringLiteral("导入本机音乐，或搜索喜欢的歌");
    title->setText(title->fontMetrics().elidedText(titleText, Qt::ElideRight, available));
    artist->setText(artist->fontMetrics().elidedText(by, Qt::ElideRight, available));
    footer->setText(footer->fontMetrics().elidedText(
        by.isEmpty() ? titleText : titleText + "  ·  " + by, Qt::ElideRight, available));
}

void MobileWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateLayoutMode();
}

} // namespace arris::apple
