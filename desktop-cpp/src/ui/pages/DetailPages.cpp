#include "ui/pages/DetailPages.hpp"

#include "core/LocalStore.hpp"
#include "providers/ArtworkCache.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisIcons.hpp"
#include "ui/widgets/ArrisWidgets.hpp"
#include "ui/widgets/SongListView.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace arris {

namespace {

constexpr int kDetailMaxWidth = 1040;
constexpr int kHeaderCoverSize = 200;

QString transparentScrollStyle(ThemeManager* theme) {
    const auto& pal = theme->palette();
    const QString handle = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.30).name(QColor::HexArgb);
    return QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollArea > QWidget > QWidget { background: transparent; }"
        "QScrollBar:vertical { width: 8px; background: transparent; margin: 2px; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 28px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
        .arg(handle);
}

QString formatYearMonth(int64_t ms) {
    if (ms <= 0) return {};
    return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd"));
}

QWidget* buildFixedShell(QWidget* parent, QVBoxLayout** outInnerLay) {
    auto* root = new QHBoxLayout(parent);
    root->setContentsMargins(28, 20, 28, 24);
    root->setSpacing(0);

    auto* inner = new QWidget(parent);
    inner->setMaximumWidth(kDetailMaxWidth);
    inner->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* innerLay = new QVBoxLayout(inner);
    innerLay->setContentsMargins(0, 0, 0, 0);
    innerLay->setSpacing(18);

    root->addStretch(1);
    root->addWidget(inner, 100);
    root->addStretch(1);

    if (outInnerLay) *outInnerLay = innerLay;
    return inner;
}

void updateStatusCard(ThemeManager* theme,
                      QVBoxLayout* targetLayout,
                      const QString& title,
                      const QString& subtitle,
                      const std::function<void()>& onRetry) {
    const auto& pal = theme->palette();
    auto* box = new QWidget();
    auto* lay = new QVBoxLayout(box);
    lay->setContentsMargins(36, 40, 36, 40);
    lay->setSpacing(10);

    auto* tLbl = new QLabel(title, box);
    tLbl->setAlignment(Qt::AlignCenter);
    tLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    tLbl->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600; color: %1; background: transparent;")
                            .arg(pal.onSurface.name()));
    lay->addWidget(tLbl);

    if (!subtitle.isEmpty()) {
        auto* sLbl = new QLabel(subtitle, box);
        sLbl->setAlignment(Qt::AlignCenter);
        sLbl->setWordWrap(true);
        sLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        sLbl->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;")
                                .arg(pal.onSurfaceVariant.name()));
        lay->addWidget(sLbl);
    }

    if (onRetry) {
        auto* btn = new ArrisButton(QStringLiteral("重试"), theme, ArrisButton::Style::Secondary, box);
        btn->setFocusPolicy(Qt::NoFocus);
        QObject::connect(btn, &QPushButton::clicked, btn, onRetry);
        lay->addWidget(btn, 0, Qt::AlignHCenter);
    }

    targetLayout->addStretch(1);
    targetLayout->addWidget(box);
    targetLayout->addStretch(1);
}

QString buildMenuStylesheet(ThemeManager* theme) {
    const auto& pal = theme->palette();
    const QString bg = pal.surfaceContainerHigh.name();
    const QString border = ThemeManager::withAlpha(pal.outlineVariant, 0.75).name(QColor::HexArgb);
    const QString hoverBg = ThemeManager::withAlpha(pal.primary, 0.16).name(QColor::HexArgb);
    return QStringLiteral(
        "QMenu {"
        "  background-color: %1;"
        "  border: 1px solid %2;"
        "  border-radius: 12px;"
        "  padding: 6px;"
        "  color: %3;"
        "  font-size: 13px;"
        "}"
        "QMenu::item {"
        "  padding: 7px 18px 7px 14px;"
        "  border-radius: 8px;"
        "}"
        "QMenu::item:selected {"
        "  background-color: %4;"
        "  color: %5;"
        "}"
        "QMenu::item:disabled {"
        "  color: %6;"
        "}"
        "QMenu::separator {"
        "  height: 1px;"
        "  background-color: %2;"
        "  margin: 5px 10px;"
        "}")
        .arg(bg,
             border,
             pal.onSurface.name(),
             hoverBg,
             pal.accentInk.name(),
             ThemeManager::withAlpha(pal.onSurfaceVariant, 0.5).name(QColor::HexArgb));
}

void clearLayoutRecursive(QLayout* layout) {
    if (!layout) return;
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        } else if (QLayout* sub = item->layout()) {
            clearLayoutRecursive(sub);
        }
        delete item;
    }
}

class VectorArrisButton final : public ArrisButton {
public:
    VectorArrisButton(const QString& text,
                      ArrisIcon icon,
                      ThemeManager* theme,
                      Style style = Style::Primary,
                      QWidget* parent = nullptr)
        : ArrisButton(text, theme, style, parent)
        , m_btnTheme(theme)
        , m_btnStyle(style)
        , m_icon(icon) {
        setFocusPolicy(Qt::NoFocus);
    }

    QSize sizeHint() const override {
        const QFontMetrics fm(font());
        const int iconSpace = (m_icon != ArrisIcon::None) ? (14 + 6) : 0;
        const int minH = (m_btnStyle == Style::Ghost) ? 34 : 40;
        return {fm.horizontalAdvance(text()) + iconSpace + 34, std::max(minH, fm.height() + 16)};
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = m_btnTheme->palette();

        QColor bg, fg, border;
        switch (m_btnStyle) {
            case Style::Primary:
                bg = pal.primary;
                fg = pal.onPrimary;
                border = Qt::transparent;
                break;
            case Style::Secondary:
                bg = pal.surfaceVariant;
                fg = pal.onSurface;
                border = pal.outlineVariant;
                break;
            case Style::Ghost:
                bg = Qt::transparent;
                fg = pal.accentInk;
                border = ThemeManager::withAlpha(pal.outlineVariant, 0.8);
                break;
            case Style::HeroCream:
                bg = QColor(0xE2, 0xF2, 0xC8);
                fg = pal.pine;
                border = Qt::transparent;
                break;
        }

        if (!isEnabled()) {
            bg = ThemeManager::withAlpha(pal.surfaceVariant, 0.85);
            fg = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.55);
            border = ThemeManager::withAlpha(pal.outlineVariant, 0.5);
        } else if (isDown()) {
            bg = ThemeManager::lerpColor(bg, fg, 0.14);
        } else if (underMouse()) {
            bg = (m_btnStyle == Style::Ghost)
                     ? ThemeManager::withAlpha(pal.accentInk, 0.10)
                     : ThemeManager::lerpColor(bg, fg, 0.08);
        }

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const double rad = r.height() * 0.5;
        p.setBrush(bg);
        p.setPen(border.alpha() > 0 ? QPen(border, 1.0) : Qt::NoPen);
        p.drawRoundedRect(r, rad, rad);

        QFont f = font();
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(fg);

        const QFontMetrics fm(f);
        const int textW = fm.horizontalAdvance(text());
        const double iconSize = (m_icon == ArrisIcon::ChevronLeft) ? 16.0 : 13.0;
        const double gap = (m_icon != ArrisIcon::None && !text().isEmpty()) ? 6.0 : 0.0;
        const double totalW = (m_icon != ArrisIcon::None ? iconSize : 0.0) + gap + textW;
        double x = r.center().x() - totalW * 0.5;

        if (m_icon != ArrisIcon::None) {
            const QRectF iconRect(x, r.center().y() - iconSize * 0.5, iconSize, iconSize);
            ArrisIcons::draw(p, m_icon, iconRect, fg, 1.9);
            x += iconSize + gap;
        }
        p.drawText(QRectF(x, r.top(), textW + 2.0, r.height()),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   text());
    }

private:
    ThemeManager* m_btnTheme = nullptr;
    Style m_btnStyle = Style::Primary;
    ArrisIcon m_icon = ArrisIcon::None;
};

} // namespace

// ---------------------------------------------------------------------------
// DetailHeader
// ---------------------------------------------------------------------------
DetailHeader::DetailHeader(ThemeManager* theme, bool circularCover, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    auto* topRow = new QHBoxLayout();
    topRow->setContentsMargins(0, 0, 0, 0);
    m_backBtn = new ArrisBackButton(m_theme, QStringLiteral("返回"), 42, this);
    connect(m_backBtn, &QAbstractButton::clicked, this, &DetailHeader::backClicked);
    topRow->addWidget(m_backBtn);
    topRow->addStretch(1);
    root->addLayout(topRow);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(26);

    m_cover = new RoundedCoverWidget(m_theme, kHeaderCoverSize, circularCover, this);
    body->addWidget(m_cover, 0, Qt::AlignTop);

    auto* meta = new QVBoxLayout();
    meta->setContentsMargins(0, 4, 0, 4);
    meta->setSpacing(8);

    m_eyebrow = new QLabel(this);
    m_title = new QLabel(this);
    m_title->setWordWrap(true);
    m_subtitle = new QLabel(this);
    m_subtitle->setWordWrap(true);
    m_description = new QLabel(this);
    m_description->setWordWrap(true);
    m_description->setMaximumHeight(64);
    m_description->hide();

    m_actionsLayout = new QHBoxLayout();
    m_actionsLayout->setContentsMargins(0, 8, 0, 0);
    m_actionsLayout->setSpacing(10);

    m_playAllBtn = new VectorArrisButton(QStringLiteral("播放全部"),
                                         ArrisIcon::Play,
                                         m_theme,
                                         ArrisButton::Style::Primary,
                                         this);
    connect(m_playAllBtn, &QPushButton::clicked, this, &DetailHeader::playAllClicked);
    m_actionsLayout->addWidget(m_playAllBtn);
    m_actionsLayout->addStretch(1);

    meta->addWidget(m_eyebrow);
    meta->addWidget(m_title);
    meta->addWidget(m_subtitle);
    meta->addWidget(m_description);
    meta->addStretch(1);
    meta->addLayout(m_actionsLayout);
    body->addLayout(meta, 1);

    root->addLayout(body);
    applyTheme();
    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &DetailHeader::applyTheme);
    }
}

void DetailHeader::applyTheme() {
    const auto& pal = m_theme->palette();
    m_eyebrow->setStyleSheet(QStringLiteral(
        "font-size: 11px; font-weight: 700; letter-spacing: 1px; color: %1; background: transparent;")
        .arg(pal.accentInk.name()));
    m_title->setStyleSheet(QStringLiteral(
        "font-size: 30px; font-weight: 700; color: %1; background: transparent;")
        .arg(pal.onBackground.name()));
    m_subtitle->setStyleSheet(QStringLiteral(
        "font-size: 13px; font-weight: 500; color: %1; background: transparent;")
        .arg(pal.onSurfaceVariant.name()));
    m_description->setStyleSheet(QStringLiteral(
        "font-size: 12px; color: %1; background: transparent;")
        .arg(pal.onSurfaceVariant.name()));
}

void DetailHeader::setCircularCover(bool circular) { m_cover->setCircular(circular); }
void DetailHeader::setArtwork(const QPixmap& pixmap) { m_cover->setPixmap(pixmap); }
void DetailHeader::clearArtwork(const QString& fallbackTitle) {
    m_cover->clearImage();
    m_cover->setFallbackTitle(fallbackTitle);
}
void DetailHeader::setEyebrow(const QString& eyebrow) { m_eyebrow->setText(eyebrow); }
void DetailHeader::setTitle(const QString& title) { m_title->setText(title); }
void DetailHeader::setSubtitle(const QString& subtitle) { m_subtitle->setText(subtitle); }
void DetailHeader::setDescription(const QString& description) {
    const QString trimmed = description.trimmed();
    m_description->setText(trimmed);
    m_description->setVisible(!trimmed.isEmpty());
}
void DetailHeader::setPlayAllText(const QString& text) { m_playAllBtn->setText(text); }
void DetailHeader::setPlayAllEnabled(bool enabled) { m_playAllBtn->setEnabled(enabled); }

ArrisButton* DetailHeader::addSecondaryAction(const QString& text) {
    auto* btn = new ArrisButton(text, m_theme, ArrisButton::Style::Secondary, this);
    btn->setFocusPolicy(Qt::NoFocus);
    const int insertPos = std::max(1, m_actionsLayout->count() - 1);
    m_actionsLayout->insertWidget(insertPos, btn);
    return btn;
}

void DetailHeader::clearSecondaryActions() {
    while (m_actionsLayout->count() > 2) {
        QLayoutItem* item = m_actionsLayout->takeAt(1);
        if (QWidget* w = item->widget()) { w->hide(); w->setParent(nullptr); w->deleteLater(); }
        delete item;
    }
}

// ---------------------------------------------------------------------------
// PlaylistDetailPage (virtualized SongListView)
// ---------------------------------------------------------------------------
PlaylistDetailPage::PlaylistDetailPage(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    QVBoxLayout* innerLay = nullptr;
    QWidget* inner = buildFixedShell(this, &innerLay);

    m_header = new DetailHeader(m_theme, false, inner);
    connect(m_header, &DetailHeader::backClicked, this, &PlaylistDetailPage::backRequested);
    connect(m_header, &DetailHeader::playAllClicked, this, [this]() {
        if (!m_songs.empty()) emit playListRequested(m_songs, 0);
    });
    m_saveLocalBtn = m_header->addSecondaryAction(QStringLiteral("保存到本地歌单"));
    connect(m_saveLocalBtn, &QPushButton::clicked, this, [this]() {
        if (!m_songs.empty()) emit saveAsLocalRequested(m_playlist, m_songs);
    });
    innerLay->addWidget(m_header);

    m_listCard = new ArrisSurface(m_theme, AppShapes::Large, false, inner);
    auto* cardLay = new QVBoxLayout(m_listCard);
    cardLay->setContentsMargins(6, 6, 6, 6);
    cardLay->setSpacing(0);

    m_bodyStack = new QStackedWidget(m_listCard);

    m_statusHost = new QWidget(m_bodyStack);
    m_statusLayout = new QVBoxLayout(m_statusHost);
    m_statusLayout->setContentsMargins(0, 0, 0, 0);
    m_statusLayout->setSpacing(0);
    m_bodyStack->addWidget(m_statusHost);

    m_songListView = new SongListView(m_theme, SongRowDelegate::Style::List, m_bodyStack);
    m_songListView->viewport()->setAutoFillBackground(false);
    connect(m_songListView, &SongListView::songActivated, this,
            [this](const SongItem&, int sourceIndex) {
                if (!m_songs.empty()) {
                    const int idx = std::clamp(sourceIndex, 0, static_cast<int>(m_songs.size()) - 1);
                    emit playListRequested(m_songs, idx);
                }
            });
    connect(m_songListView, &SongListView::playNextClicked, this, &PlaylistDetailPage::insertNextRequested);
    connect(m_songListView, &SongListView::moreClicked, this, &PlaylistDetailPage::songMoreRequested);
    m_bodyStack->addWidget(m_songListView);

    cardLay->addWidget(m_bodyStack);
    innerLay->addWidget(m_listCard, 1);

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            if (m_bodyStack->currentIndex() == 0) {
                updateBodyView();
            }
        });
    }
}

void PlaylistDetailPage::setArtworkCache(ArtworkCache* cache) {
    m_artwork = cache;
    if (m_songListView) {
        m_songListView->setArtworkCache(cache);
    }
}

void PlaylistDetailPage::setPlaylist(const Playlist& playlist, const std::vector<SongItem>& songs) {
    m_isDaily = false;
    m_loading = false;
    m_error.clear();
    m_playlist = playlist;
    m_songs = songs;

    m_header->setEyebrow(QStringLiteral("歌单 · %1").arg(sourceFriendlyName(playlist.key.source)));
    m_header->setTitle(playlist.nameQ());
    const int displayCount = songs.empty() ? playlist.trackCount : static_cast<int>(songs.size());
    m_header->setSubtitle(QStringLiteral("%1 首曲目").arg(displayCount));
    m_header->setDescription(playlist.description ? QString::fromStdString(*playlist.description) : QString{});
    m_header->setPlayAllEnabled(!songs.empty());
    m_saveLocalBtn->setVisible(!songs.empty());

    m_header->clearArtwork(playlist.nameQ());
    loadHeaderCover(playlist.coverUrlQ());

    m_songListView->setSongs(m_songs, true);
    m_songListView->setActiveSong(m_currentKey);
    m_songListView->scrollToTop();
    updateBodyView();
}

void PlaylistDetailPage::setDaily(const std::vector<SongItem>& songs) {
    m_isDaily = true;
    m_loading = false;
    m_error.clear();
    m_playlist = Playlist{};
    m_playlist.name = "每日推荐";
    m_playlist.trackCount = static_cast<int>(songs.size());
    m_songs = songs;

    const QString today = QDateTime::currentDateTime().toString(QStringLiteral("MM 月 dd 日"));
    m_header->setEyebrow(QStringLiteral("今日精选 · %1").arg(today));
    m_header->setTitle(QStringLiteral("每日推荐"));
    m_header->setSubtitle(QStringLiteral("共 %1 首 · 根据你的听歌口味每日更新").arg(songs.size()));
    m_header->setDescription(QStringLiteral("精选可能合拍的新鲜旋律与久违老歌。"));
    m_header->setPlayAllEnabled(!songs.empty());
    m_saveLocalBtn->setVisible(!songs.empty());

    m_header->clearArtwork(QStringLiteral("每日推荐"));
    loadHeaderCover(songs.empty() ? QString{} : songs.front().coverUrl());

    m_songListView->setSongs(m_songs, true);
    m_songListView->setActiveSong(m_currentKey);
    m_songListView->scrollToTop();
    updateBodyView();
}

void PlaylistDetailPage::setLoading(bool loading) {
    m_loading = loading;
    if (loading) m_error.clear();
    updateBodyView();
}

void PlaylistDetailPage::setError(const QString& error) {
    m_error = error;
    m_loading = false;
    updateBodyView();
}

void PlaylistDetailPage::setCurrentSong(const std::optional<TrackKey>& key) {
    m_currentKey = key;
    if (m_songListView) {
        m_songListView->setActiveSong(key);
    }
}

void PlaylistDetailPage::updateBodyView() {
    if (!m_songs.empty()) {
        m_bodyStack->setCurrentIndex(1);
        return;
    }

    clearLayout(m_statusLayout);
    if (m_loading) {
        updateStatusCard(m_theme, m_statusLayout, QStringLiteral("正在加载曲目列表…"), {}, {});
    } else if (!m_error.isEmpty()) {
        updateStatusCard(m_theme, m_statusLayout, QStringLiteral("加载失败"), m_error, [this]() {
            emit retryRequested();
        });
    } else {
        updateStatusCard(m_theme, m_statusLayout,
                         m_isDaily ? QStringLiteral("今日暂无推荐曲目") : QStringLiteral("歌单暂无曲目"),
                         QStringLiteral("稍后下拉或点击重试再看看。"),
                         [this]() { emit retryRequested(); });
    }
    m_bodyStack->setCurrentIndex(0);
}

void PlaylistDetailPage::loadHeaderCover(const QString& url) {
    const uint64_t gen = ++m_coverGen;
    if (!m_artwork || url.isEmpty()) return;
    QPointer<PlaylistDetailPage> self(this);
    m_artwork->loadImage(url, kHeaderCoverSize, [self, gen](const QPixmap& pix) {
        if (self && gen == self->m_coverGen && !pix.isNull()) {
            self->m_header->setArtwork(pix);
        }
    });
}

void PlaylistDetailPage::clearLayout(QLayout* layout) {
    clearLayoutRecursive(layout);
}

// ---------------------------------------------------------------------------
// AlbumDetailPage (virtualized SongListView)
// ---------------------------------------------------------------------------
AlbumDetailPage::AlbumDetailPage(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    QVBoxLayout* innerLay = nullptr;
    QWidget* inner = buildFixedShell(this, &innerLay);

    m_header = new DetailHeader(m_theme, false, inner);
    connect(m_header, &DetailHeader::backClicked, this, &AlbumDetailPage::backRequested);
    connect(m_header, &DetailHeader::playAllClicked, this, [this]() {
        if (!m_displaySongs.empty()) emit playListRequested(m_displaySongs, 0);
    });
    m_artistBtn = m_header->addSecondaryAction(QStringLiteral("查看歌手"));
    m_artistBtn->hide();
    connect(m_artistBtn, &QPushButton::clicked, this, [this]() {
        if (!m_album.artist) return;
        ArtistDetail ar;
        ar.source = m_album.source;
        ar.id = m_album.artist->id.value_or(0);
        ar.name = m_album.artist->name;
        ar.mid = m_album.artist->mid;
        emit openArtistRequested(ar);
    });
    innerLay->addWidget(m_header);

    m_listCard = new ArrisSurface(m_theme, AppShapes::Large, false, inner);
    auto* cardLay = new QVBoxLayout(m_listCard);
    cardLay->setContentsMargins(6, 6, 6, 6);
    cardLay->setSpacing(0);

    m_bodyStack = new QStackedWidget(m_listCard);

    m_statusHost = new QWidget(m_bodyStack);
    m_statusLayout = new QVBoxLayout(m_statusHost);
    m_statusLayout->setContentsMargins(0, 0, 0, 0);
    m_statusLayout->setSpacing(0);
    m_bodyStack->addWidget(m_statusHost);

    m_songListView = new SongListView(m_theme, SongRowDelegate::Style::List, m_bodyStack);
    m_songListView->viewport()->setAutoFillBackground(false);
    connect(m_songListView, &SongListView::songActivated, this,
            [this](const SongItem&, int sourceIndex) {
                if (!m_displaySongs.empty()) {
                    const int idx = std::clamp(sourceIndex, 0, static_cast<int>(m_displaySongs.size()) - 1);
                    emit playListRequested(m_displaySongs, idx);
                }
            });
    connect(m_songListView, &SongListView::playNextClicked, this, &AlbumDetailPage::insertNextRequested);
    connect(m_songListView, &SongListView::moreClicked, this, &AlbumDetailPage::songMoreRequested);
    m_bodyStack->addWidget(m_songListView);

    cardLay->addWidget(m_bodyStack);
    innerLay->addWidget(m_listCard, 1);

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            if (m_bodyStack->currentIndex() == 0) {
                updateBodyView();
            }
        });
    }
}

void AlbumDetailPage::setArtworkCache(ArtworkCache* cache) {
    m_artwork = cache;
    if (m_songListView) {
        m_songListView->setArtworkCache(cache);
    }
}

void AlbumDetailPage::setAlbum(const AlbumDetail& album) {
    m_album = album;
    m_loading = false;
    m_error.clear();

    m_header->setEyebrow(QStringLiteral("专辑 · %1").arg(sourceFriendlyName(album.source)));
    m_header->setTitle(QString::fromStdString(album.name));

    QStringList metaParts;
    if (album.artist && !album.artist->name.empty()) {
        metaParts.push_back(album.artist->nameQ());
        m_artistBtn->setText(QStringLiteral("歌手：%1").arg(album.artist->nameQ()));
        m_artistBtn->setVisible(album.artist->id.has_value() || album.artist->mid.has_value());
    } else {
        m_artistBtn->hide();
    }
    if (album.publishTimeMs && *album.publishTimeMs > 0) {
        metaParts.push_back(formatYearMonth(*album.publishTimeMs));
    }
    if (album.company && !album.company->empty()) {
        metaParts.push_back(QString::fromStdString(*album.company));
    }
    const int count = album.songs.empty() ? album.size.value_or(0) : static_cast<int>(album.songs.size());
    if (count > 0) metaParts.push_back(QStringLiteral("%1 首").arg(count));
    m_header->setSubtitle(metaParts.join(QStringLiteral(" · ")));
    m_header->setDescription(album.description ? QString::fromStdString(*album.description) : QString{});
    m_header->setPlayAllEnabled(!album.songs.empty());

    m_header->clearArtwork(QString::fromStdString(album.name));
    loadHeaderCover(album.picUrl ? QString::fromStdString(*album.picUrl) : QString{});

    // Propagate album cover URL to tracks that lack their own album artwork
    m_displaySongs = m_album.songs;
    if (m_album.picUrl && !m_album.picUrl->empty()) {
        for (auto& s : m_displaySongs) {
            if (!s.album) {
                AlbumItem ai;
                ai.id = m_album.id;
                ai.name = m_album.name;
                ai.mid = m_album.mid;
                ai.picUrl = m_album.picUrl;
                s.album = std::move(ai);
            } else if (!s.album->picUrl || s.album->picUrl->empty()) {
                s.album->picUrl = m_album.picUrl;
            }
        }
    }

    m_songListView->setSongs(m_displaySongs, true);
    m_songListView->setActiveSong(m_currentKey);
    m_songListView->scrollToTop();
    updateBodyView();
}

void AlbumDetailPage::setLoading(bool loading) {
    m_loading = loading;
    if (loading) m_error.clear();
    updateBodyView();
}

void AlbumDetailPage::setError(const QString& error) {
    m_error = error;
    m_loading = false;
    updateBodyView();
}

void AlbumDetailPage::setCurrentSong(const std::optional<TrackKey>& key) {
    m_currentKey = key;
    if (m_songListView) {
        m_songListView->setActiveSong(key);
    }
}

void AlbumDetailPage::updateBodyView() {
    if (!m_displaySongs.empty()) {
        m_bodyStack->setCurrentIndex(1);
        return;
    }

    clearLayout(m_statusLayout);
    if (m_loading) {
        updateStatusCard(m_theme, m_statusLayout, QStringLiteral("正在加载专辑曲目…"), {}, {});
    } else if (!m_error.isEmpty()) {
        updateStatusCard(m_theme, m_statusLayout, QStringLiteral("加载失败"), m_error, [this]() {
            emit retryRequested();
        });
    } else {
        updateStatusCard(m_theme, m_statusLayout, QStringLiteral("暂无曲目"), {}, [this]() {
            emit retryRequested();
        });
    }
    m_bodyStack->setCurrentIndex(0);
}

void AlbumDetailPage::loadHeaderCover(const QString& url) {
    const uint64_t gen = ++m_coverGen;
    if (!m_artwork || url.isEmpty()) return;
    QPointer<AlbumDetailPage> self(this);
    m_artwork->loadImage(url, kHeaderCoverSize, [self, gen](const QPixmap& pix) {
        if (self && gen == self->m_coverGen && !pix.isNull()) {
            self->m_header->setArtwork(pix);
        }
    });
}

void AlbumDetailPage::clearLayout(QLayout* layout) {
    clearLayoutRecursive(layout);
}

// ---------------------------------------------------------------------------
// ArtistDetailPage — DetailHeader + ArrisSegmentedTabs + SongListView / Album Grid
// ---------------------------------------------------------------------------
ArtistDetailPage::ArtistDetailPage(ThemeManager* theme, QWidget* parent)
    : QWidget(parent), m_theme(theme) {
    QVBoxLayout* innerLay = nullptr;
    m_inner = buildFixedShell(this, &innerLay);

    m_header = new DetailHeader(m_theme, true, m_inner);
    connect(m_header, &DetailHeader::backClicked, this, &ArtistDetailPage::backRequested);
    connect(m_header, &DetailHeader::playAllClicked, this, [this]() {
        if (!m_artist.hotSongs.empty()) emit playListRequested(m_artist.hotSongs, 0);
    });
    innerLay->addWidget(m_header);

    m_tabs = new ArrisSegmentedTabs(
        QStringList{QStringLiteral("热门单曲"), QStringLiteral("专辑作品")},
        m_theme, 0, m_inner);
    connect(m_tabs, &ArrisSegmentedTabs::currentChanged, this, [this](int) {
        updateViews();
    });
    innerLay->addWidget(m_tabs);

    m_bodyStack = new QStackedWidget(m_inner);

    // Index 0: Full-page loading/error status card
    m_statusCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_bodyStack);
    m_statusLayout = new QVBoxLayout(m_statusCard);
    m_statusLayout->setContentsMargins(8, 8, 8, 8);
    m_statusLayout->setSpacing(0);
    m_bodyStack->addWidget(m_statusCard);

    // Index 1: Virtualized Hot Songs card
    m_songsCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_bodyStack);
    auto* songsCardLay = new QVBoxLayout(m_songsCard);
    songsCardLay->setContentsMargins(6, 6, 6, 6);
    songsCardLay->setSpacing(0);

    m_songsStack = new QStackedWidget(m_songsCard);
    m_songsEmptyHost = new QWidget(m_songsStack);
    m_songsEmptyLayout = new QVBoxLayout(m_songsEmptyHost);
    m_songsEmptyLayout->setContentsMargins(0, 0, 0, 0);
    m_songsEmptyLayout->setSpacing(0);
    m_songsStack->addWidget(m_songsEmptyHost);

    m_songListView = new SongListView(m_theme, SongRowDelegate::Style::List, m_songsStack);
    m_songListView->viewport()->setAutoFillBackground(false);
    connect(m_songListView, &SongListView::songActivated, this,
            [this](const SongItem&, int sourceIndex) {
                if (!m_artist.hotSongs.empty()) {
                    const int idx = std::clamp(sourceIndex, 0, static_cast<int>(m_artist.hotSongs.size()) - 1);
                    emit playListRequested(m_artist.hotSongs, idx);
                }
            });
    connect(m_songListView, &SongListView::playNextClicked, this, &ArtistDetailPage::insertNextRequested);
    connect(m_songListView, &SongListView::moreClicked, this, &ArtistDetailPage::songMoreRequested);
    m_songsStack->addWidget(m_songListView);

    songsCardLay->addWidget(m_songsStack);
    m_bodyStack->addWidget(m_songsCard);

    // Index 2: Scrollable dynamic-column Albums grid
    m_albumsScroll = new QScrollArea(m_bodyStack);
    m_albumsScroll->setWidgetResizable(true);
    m_albumsScroll->setFrameShape(QFrame::NoFrame);
    m_albumsScroll->viewport()->setAutoFillBackground(false);
    m_albumsScroll->setStyleSheet(transparentScrollStyle(m_theme));

    m_albumsHost = new QWidget(m_albumsScroll);
    m_albumsHost->setAttribute(Qt::WA_TranslucentBackground, true);
    m_albumsLayout = new QVBoxLayout(m_albumsHost);
    m_albumsLayout->setContentsMargins(0, 0, 4, 16);
    m_albumsLayout->setSpacing(0);
    m_albumsScroll->setWidget(m_albumsHost);
    m_bodyStack->addWidget(m_albumsScroll);

    innerLay->addWidget(m_bodyStack, 1);

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this]() {
            m_albumsScroll->setStyleSheet(transparentScrollStyle(m_theme));
            if (m_bodyStack->currentIndex() == 0) {
                updateViews();
            } else if (m_bodyStack->currentIndex() == 1 && m_songsStack->currentIndex() == 0) {
                updateViews();
            } else if (m_bodyStack->currentIndex() == 2) {
                rebuildAlbumsGrid();
            }
        });
    }
}

void ArtistDetailPage::setArtworkCache(ArtworkCache* cache) {
    m_artwork = cache;
    if (m_songListView) {
        m_songListView->setArtworkCache(cache);
    }
    if (!m_artist.albums.empty()) {
        rebuildAlbumsGrid();
    }
}

void ArtistDetailPage::setArtist(const ArtistDetail& artist) {
    m_artist = artist;
    m_loading = false;
    m_error.clear();

    m_header->setEyebrow(QStringLiteral("歌手 · %1").arg(sourceFriendlyName(artist.source)));
    m_header->setTitle(QString::fromStdString(artist.name));

    QStringList meta;
    const int songCount = artist.musicSize.value_or(static_cast<int>(artist.hotSongs.size()));
    const int albumCount = artist.albumSize.value_or(static_cast<int>(artist.albums.size()));
    if (songCount > 0) meta.push_back(QStringLiteral("%1 首单曲").arg(songCount));
    if (albumCount > 0) meta.push_back(QStringLiteral("%1 张专辑").arg(albumCount));
    m_header->setSubtitle(meta.join(QStringLiteral(" · ")));
    m_header->setDescription(artist.briefDesc ? QString::fromStdString(*artist.briefDesc) : QString{});
    m_header->setPlayAllEnabled(!artist.hotSongs.empty());

    m_header->clearArtwork(QString::fromStdString(artist.name));
    const QString pic = artist.picUrl
                            ? QString::fromStdString(*artist.picUrl)
                            : (artist.cover ? QString::fromStdString(*artist.cover) : QString{});
    loadHeaderCover(pic);

    m_songListView->setSongs(m_artist.hotSongs, true);
    m_songListView->setActiveSong(m_currentKey);
    m_songListView->scrollToTop();
    if (m_albumsScroll && m_albumsScroll->verticalScrollBar()) {
        m_albumsScroll->verticalScrollBar()->setValue(0);
    }

    if (m_artist.hotSongs.empty() && !m_artist.albums.empty()) {
        m_tabs->setCurrentIndex(1, false);
    } else {
        m_tabs->setCurrentIndex(0, false);
    }

    rebuildAlbumsGrid();
    updateViews();
}

void ArtistDetailPage::setLoading(bool loading) {
    m_loading = loading;
    if (loading) m_error.clear();
    updateViews();
}

void ArtistDetailPage::setError(const QString& error) {
    m_error = error;
    m_loading = false;
    updateViews();
}

void ArtistDetailPage::setCurrentSong(const std::optional<TrackKey>& key) {
    m_currentKey = key;
    if (m_songListView) {
        m_songListView->setActiveSong(key);
    }
}

void ArtistDetailPage::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!m_artist.albums.empty()) {
        const int cols = computeAlbumColumns();
        if (cols != m_lastAlbumCols) {
            rebuildAlbumsGrid();
        }
    }
}

int ArtistDetailPage::computeAlbumColumns() const {
    int w = 0;
    if (m_albumsScroll && m_albumsScroll->viewport()->width() > 64) {
        w = m_albumsScroll->viewport()->width();
    } else if (m_inner && m_inner->width() > 64) {
        w = m_inner->width();
    } else {
        w = std::max(320, width() - 56);
    }
    return std::clamp((w + 14) / 172, 2, 5);
}

void ArtistDetailPage::updateViews() {
    if (m_loading && m_artist.hotSongs.empty() && m_artist.albums.empty()) {
        m_tabs->hide();
        clearLayout(m_statusLayout);
        updateStatusCard(m_theme, m_statusLayout, QStringLiteral("正在加载歌手主页…"), {}, {});
        m_bodyStack->setCurrentIndex(0);
        return;
    }
    if (!m_error.isEmpty() && m_artist.hotSongs.empty() && m_artist.albums.empty()) {
        m_tabs->hide();
        clearLayout(m_statusLayout);
        updateStatusCard(m_theme, m_statusLayout, QStringLiteral("加载失败"), m_error, [this]() {
            emit retryRequested();
        });
        m_bodyStack->setCurrentIndex(0);
        return;
    }

    m_tabs->show();
    if (m_tabs->currentIndex() == 0) {
        if (m_artist.hotSongs.empty()) {
            clearLayout(m_songsEmptyLayout);
            updateStatusCard(m_theme, m_songsEmptyLayout,
                             QStringLiteral("暂无热门单曲"),
                             QStringLiteral("可切换到“专辑作品”浏览该歌手的全部专辑。"),
                             {});
            m_songsStack->setCurrentIndex(0);
        } else {
            m_songsStack->setCurrentIndex(1);
        }
        m_bodyStack->setCurrentIndex(1);
    } else {
        m_bodyStack->setCurrentIndex(2);
    }
}

void ArtistDetailPage::rebuildAlbumsGrid() {
    clearLayout(m_albumsLayout);
    if (m_artist.albums.empty()) {
        auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, m_albumsHost);
        auto* cardLay = new QVBoxLayout(card);
        cardLay->setContentsMargins(8, 8, 8, 8);
        updateStatusCard(m_theme, cardLay, QStringLiteral("暂无专辑作品"), {}, {});
        m_albumsLayout->addWidget(card);
        m_albumsLayout->addStretch(1);
        return;
    }

    const auto& pal = m_theme->palette();
    const int cols = computeAlbumColumns();
    m_lastAlbumCols = cols;

    auto* gridWrap = new QWidget(m_albumsHost);
    auto* grid = new QGridLayout(gridWrap);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(14);
    for (int c = 0; c < cols; ++c) {
        grid->setColumnStretch(c, 1);
    }

    for (int i = 0; i < static_cast<int>(m_artist.albums.size()); ++i) {
        const auto album = m_artist.albums[static_cast<size_t>(i)];
        auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, gridWrap);
        card->setClickable(true);
        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(12, 12, 12, 12);
        lay->setSpacing(6);

        auto* cover = new RoundedCoverWidget(m_theme, 136, false, card);
        cover->setFallbackTitle(QString::fromStdString(album.name));
        lay->addWidget(cover, 0, Qt::AlignHCenter);
        if (album.picUrl) {
            loadCover(cover, QString::fromStdString(*album.picUrl), 136);
        }

        auto* nameLbl = new QLabel(QString::fromStdString(album.name), card);
        nameLbl->setWordWrap(true);
        nameLbl->setMaximumHeight(44);
        nameLbl->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;")
                                   .arg(pal.onSurface.name()));
        lay->addWidget(nameLbl);

        QString dateStr = album.publishTimeMs ? formatYearMonth(*album.publishTimeMs) : QString{};
        if (dateStr.isEmpty()) dateStr = sourceShortLabel(album.source);
        auto* dateLbl = new QLabel(dateStr, card);
        dateLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; background: transparent;")
                                   .arg(pal.onSurfaceVariant.name()));
        lay->addWidget(dateLbl);

        connect(card, &ArrisSurface::clicked, this, [this, album]() {
            emit openAlbumRequested(album);
        });
        grid->addWidget(card, i / cols, i % cols);
    }
    m_albumsLayout->addWidget(gridWrap);
    m_albumsLayout->addStretch(1);
}

void ArtistDetailPage::loadHeaderCover(const QString& url) {
    const uint64_t gen = ++m_coverGen;
    if (!m_artwork || url.isEmpty()) return;
    QPointer<ArtistDetailPage> self(this);
    m_artwork->loadImage(url, kHeaderCoverSize, [self, gen](const QPixmap& pix) {
        if (self && gen == self->m_coverGen && !pix.isNull()) {
            self->m_header->setArtwork(pix);
        }
    });
}

void ArtistDetailPage::loadCover(RoundedCoverWidget* target, const QString& url, int sizePx) {
    if (!m_artwork || !target || url.isEmpty()) return;
    QPointer<RoundedCoverWidget> guard(target);
    m_artwork->loadImage(url, sizePx, [guard](const QPixmap& pix) {
        if (guard && !pix.isNull()) guard->setPixmap(pix);
    });
}

void ArtistDetailPage::clearLayout(QLayout* layout) {
    clearLayoutRecursive(layout);
}

// ---------------------------------------------------------------------------
// SongContextMenu (heap-allocated, non-blocking popup, single authoritative like toggle)
// ---------------------------------------------------------------------------
void showSongContextMenu(QWidget* parent,
                         const QPoint& globalPos,
                         const SongItem& song,
                         ThemeManager* theme,
                         SavedSongsStore* savedStore,
                         LocalPlaylistStore* playlistStore,
                         const SongContextMenuActions& actions) {
    auto* menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const ArrisPalette pal = theme ? theme->palette() : ArrisPalette{};
    if (theme) {
        menu->setStyleSheet(buildMenuStylesheet(theme));
    }

    const QString artistHeader = song.artistDisplay();
    const QString headerTitle = artistHeader.isEmpty()
        ? song.nameQ()
        : QStringLiteral("%1 — %2").arg(song.nameQ(), artistHeader);
    QAction* actHeader = menu->addAction(headerTitle);
    actHeader->setEnabled(false);
    menu->addSeparator();

    const QColor iconColor = pal.onSurface;
    const QColor accentColor = pal.accentInk;

    if (actions.playNow) {
        QAction* actPlay = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Play, iconColor, 16), QStringLiteral("立即播放"));
        QObject::connect(actPlay, &QAction::triggered, menu, [fn = actions.playNow]() { fn(); });
    }
    if (actions.playNext) {
        QAction* actNext = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Next, iconColor, 16), QStringLiteral("下一首播放"));
        QObject::connect(actNext, &QAction::triggered, menu, [fn = actions.playNext]() { fn(); });
    }
    if (actions.addToQueue) {
        QAction* actQueue = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Plus, iconColor, 16), QStringLiteral("加入播放队列"));
        QObject::connect(actQueue, &QAction::triggered, menu, [fn = actions.addToQueue]() { fn(); });
    }

    menu->addSeparator();

    const bool liked = savedStore ? savedStore->isLiked(song.trackKey()) : false;
    QAction* actLike = menu->addAction(
        ArrisIcons::toQIcon(liked ? ArrisIcon::HeartFilled : ArrisIcon::HeartOutline, liked ? accentColor : iconColor, 16),
        liked ? QStringLiteral("取消喜欢") : QStringLiteral("喜欢"));
    actLike->setEnabled(savedStore != nullptr || static_cast<bool>(actions.toggleLike));
    QObject::connect(actLike, &QAction::triggered, menu,
                     [savedStore, song, liked, toggleFn = actions.toggleLike]() {
                         if (toggleFn) {
                             toggleFn(!liked);
                         } else if (savedStore) {
                             savedStore->toggleLike(song);
                             savedStore->save();
                         }
                     });

    QMenu* plMenu = menu->addMenu(ArrisIcons::toQIcon(ArrisIcon::FolderMusic, iconColor, 16), QStringLiteral("添加到本地歌单"));
    if (theme) {
        plMenu->setStyleSheet(buildMenuStylesheet(theme));
    }
    if (playlistStore) {
        const auto& playlists = playlistStore->playlists();
        for (const auto& pl : playlists) {
            const PlaylistKey key = pl.key;
            QAction* act = plMenu->addAction(QString::fromStdString(pl.name));
            QObject::connect(act, &QAction::triggered, menu,
                             [playlistStore, key, song, addFn = actions.addToPlaylist]() {
                                 if (addFn) {
                                     addFn(key);
                                 } else {
                                     playlistStore->addTrack(key, song);
                                     playlistStore->save();
                                 }
                             });
        }
        if (!playlists.empty()) plMenu->addSeparator();
    }
    QAction* actNewPl = plMenu->addAction(ArrisIcons::toQIcon(ArrisIcon::Plus, accentColor, 16), QStringLiteral("新建歌单…"));
    QObject::connect(actNewPl, &QAction::triggered, menu,
                     [safeParent = QPointer<QWidget>(parent),
                      playlistStore,
                      song,
                      createFn = actions.createPlaylistAndAdd]() {
                         bool ok = false;
                         const QString name = QInputDialog::getText(
                             safeParent.data(),
                             QStringLiteral("新建本地歌单"),
                             QStringLiteral("歌单名称："),
                             QLineEdit::Normal,
                             {},
                             &ok).trimmed();
                         if (!ok || name.isEmpty()) return;
                         if (createFn) {
                             createFn(name);
                         } else if (playlistStore) {
                             const LocalPlaylist created = playlistStore->createPlaylist(name.toStdString());
                             playlistStore->addTrack(created.key, song);
                             playlistStore->save();
                         }
                     });

    if (actions.cacheOffline) {
        QAction* actCache = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Download, iconColor, 16), QStringLiteral("缓存到本地"));
        QObject::connect(actCache, &QAction::triggered, menu, [fn = actions.cacheOffline]() { fn(); });
    }

    const bool hasAlbum = song.album && (song.album->id.has_value() || song.album->mid.has_value());
    const bool hasArtist = !song.artists.empty() && (song.artists.front().id.has_value() || song.artists.front().mid.has_value());
    if ((hasAlbum && actions.openAlbum) || (hasArtist && actions.openArtist)) {
        menu->addSeparator();
        if (hasAlbum && actions.openAlbum) {
            QAction* actAlbum = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Disc, iconColor, 16), QStringLiteral("查看专辑"));
            QObject::connect(actAlbum, &QAction::triggered, menu, [fn = actions.openAlbum]() { fn(); });
        }
        if (hasArtist && actions.openArtist) {
            QAction* actArtist = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::User, iconColor, 16), QStringLiteral("查看歌手"));
            QObject::connect(actArtist, &QAction::triggered, menu, [fn = actions.openArtist]() { fn(); });
        }
    }

    menu->addSeparator();
    QAction* actCopy = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Copy, iconColor, 16), QStringLiteral("复制歌名与歌手"));
    QObject::connect(actCopy, &QAction::triggered, menu, [song]() {
        const QString artist = song.artistDisplay();
        const QString text = artist.isEmpty()
                                 ? song.nameQ()
                                 : QStringLiteral("%1 - %2").arg(song.nameQ(), artist);
        if (auto* cb = QGuiApplication::clipboard()) {
            cb->setText(text);
        }
    });

    menu->addSeparator();
    QAction* actSource = menu->addAction(
        QStringLiteral("来源 · %1").arg(sourceFriendlyName(song.resolvedSource())));
    actSource->setEnabled(false);

    menu->popup(globalPos);
}

// ---------------------------------------------------------------------------
// PlaylistContextMenu (right-click actions for remote & local playlists)
// ---------------------------------------------------------------------------
void showPlaylistContextMenu(QWidget* parent,
                             const QPoint& globalPos,
                             const Playlist& playlist,
                             ThemeManager* theme,
                             const PlaylistContextMenuActions& actions) {
    auto* menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const ArrisPalette pal = theme ? theme->palette() : ArrisPalette{};
    if (theme) {
        menu->setStyleSheet(buildMenuStylesheet(theme));
    }

    const QString headerTitle = playlist.trackCount > 0
        ? QStringLiteral("%1 · %2 首").arg(playlist.nameQ()).arg(playlist.trackCount)
        : playlist.nameQ();
    QAction* actHeader = menu->addAction(headerTitle);
    actHeader->setEnabled(false);
    menu->addSeparator();

    const QColor iconColor = pal.onSurface;
    const QColor dangerColor(0xEF, 0x44, 0x44);

    if (actions.playNow) {
        QAction* actPlay = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Play, iconColor, 16), QStringLiteral("立即播放"));
        QObject::connect(actPlay, &QAction::triggered, menu, [fn = actions.playNow]() { fn(); });
    }
    if (actions.openDetail) {
        QAction* actOpen = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::ListView, iconColor, 16), QStringLiteral("打开歌单详情"));
        QObject::connect(actOpen, &QAction::triggered, menu, [fn = actions.openDetail]() { fn(); });
    }
    if (actions.addToQueue) {
        QAction* actQueue = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Plus, iconColor, 16), QStringLiteral("加入播放队列"));
        QObject::connect(actQueue, &QAction::triggered, menu, [fn = actions.addToQueue]() { fn(); });
    }

    menu->addSeparator();

    const bool isLocal = playlist.key.isLocalOnly();
    if (!isLocal && actions.importToLibrary) {
        QAction* actImport = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::FolderMusic, iconColor, 16), QStringLiteral("导入到本地音乐库"));
        QObject::connect(actImport, &QAction::triggered, menu, [fn = actions.importToLibrary]() { fn(); });
    }
    if (isLocal && actions.duplicatePlaylist) {
        QAction* actDup = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Copy, iconColor, 16), QStringLiteral("复制歌单"));
        QObject::connect(actDup, &QAction::triggered, menu, [fn = actions.duplicatePlaylist]() { fn(); });
    }
    if (actions.saveAllSongs) {
        QAction* actLikeAll = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::HeartOutline, iconColor, 16), QStringLiteral("收藏全部歌曲到「喜欢」"));
        QObject::connect(actLikeAll, &QAction::triggered, menu, [fn = actions.saveAllSongs]() { fn(); });
    }

    QAction* actCopyLink = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Copy, iconColor, 16), QStringLiteral("复制歌单名称与链接"));
    QObject::connect(actCopyLink, &QAction::triggered, menu, [playlist]() {
        QString text = playlist.nameQ();
        const QString id = QString::fromStdString(playlist.key.id);
        if (playlist.key.source == MusicSource::Netease && !id.isEmpty()) {
            text += QStringLiteral("\nhttps://music.163.com/#/playlist?id=%1").arg(id);
        } else if (playlist.key.source == MusicSource::QqMusic && !id.isEmpty()) {
            text += QStringLiteral("\nhttps://y.qq.com/n/ryqq/playlist/%1").arg(id);
        }
        if (auto* cb = QGuiApplication::clipboard()) {
            cb->setText(text);
        }
    });

    if (isLocal && (actions.renamePlaylist || actions.deletePlaylist)) {
        menu->addSeparator();
        if (actions.renamePlaylist) {
            QAction* actRename = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Edit, iconColor, 16), QStringLiteral("重命名歌单"));
            QObject::connect(actRename, &QAction::triggered, menu, [fn = actions.renamePlaylist]() { fn(); });
        }
        if (actions.deletePlaylist) {
            QAction* actDelete = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Trash, dangerColor, 16), QStringLiteral("删除歌单"));
            QObject::connect(actDelete, &QAction::triggered, menu, [fn = actions.deletePlaylist]() { fn(); });
        }
    }

    menu->addSeparator();
    QAction* actSource = menu->addAction(
        QStringLiteral("来源 · %1").arg(sourceFriendlyName(playlist.key.source)));
    actSource->setEnabled(false);

    menu->popup(globalPos);
}

} // namespace arris
