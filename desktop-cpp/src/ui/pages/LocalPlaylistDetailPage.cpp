#include "ui/pages/LocalPlaylistDetailPage.hpp"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QLinearGradient>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QSignalBlocker>

#include <algorithm>

namespace arris {

namespace {

class TintedHeaderWidget final : public QWidget {
public:
    explicit TintedHeaderWidget(ThemeManager* theme, QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme) {}

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};
        const QColor top = ThemeManager::lerpColor(palette.background, palette.primary, 0.10);
        const QColor bottom = palette.background;
        QLinearGradient grad(0, 0, 0, height());
        grad.setColorAt(0.0, top);
        grad.setColorAt(1.0, bottom);
        p.fillRect(rect(), grad);
    }

private:
    ThemeManager* m_theme = nullptr;
};

class DetailIconTextButton final : public QPushButton {
public:
    enum class Variant : uint8_t { Primary, Ghost };

    DetailIconTextButton(ArrisIcon icon,
                         const QString& text,
                         ThemeManager* theme,
                         Variant variant = Variant::Primary,
                         bool iconAfter = false,
                         QWidget* parent = nullptr)
        : QPushButton(text, parent),
          m_icon(icon),
          m_theme(theme),
          m_variant(variant),
          m_iconAfter(iconAfter) {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setMinimumHeight(variant == Variant::Primary ? 40 : 36);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

    QSize sizeHint() const override {
        const QFontMetrics fm(font());
        const int padX = (m_variant == Variant::Primary) ? 36 : 26;
        return {15 + 6 + fm.horizontalAdvance(text()) + padX,
                std::max(m_variant == Variant::Primary ? 40 : 36, fm.height() + 16)};
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; update(); }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};

        QColor bg = (m_variant == Variant::Primary) ? pal.primary : Qt::transparent;
        QColor fg = (m_variant == Variant::Primary) ? pal.onPrimary : pal.accentInk;
        QColor border = (m_variant == Variant::Primary) ? Qt::transparent : pal.outlineVariant;

        if (!isEnabled()) {
            bg = ThemeManager::withAlpha(pal.surfaceVariant, 0.85);
            fg = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.55);
            border = ThemeManager::withAlpha(pal.outlineVariant, 0.45);
        } else if (isDown()) {
            bg = ThemeManager::lerpColor(bg, fg, 0.14);
        } else if (m_hovered) {
            bg = (m_variant == Variant::Ghost)
                ? ThemeManager::withAlpha(pal.accentInk, 0.10)
                : ThemeManager::lerpColor(bg, fg, 0.08);
        }

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setBrush(bg);
        p.setPen(border.alpha() > 0 ? QPen(border, 1.0) : Qt::NoPen);
        p.drawRoundedRect(r, r.height() * 0.5, r.height() * 0.5);

        QFont f = font();
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        const QFontMetrics fm(f);
        const int iconPx = 15;
        const int gap = 6;
        const int textW = fm.horizontalAdvance(text());
        const double startX = (width() - (iconPx + gap + textW)) * 0.5;
        p.setPen(fg);
        if (m_iconAfter) {
            p.drawText(QRectF(startX, 0, textW + 2, height()), Qt::AlignLeft | Qt::AlignVCenter, text());
            ArrisIcons::draw(p, m_icon, QRectF(startX + textW + gap, (height() - iconPx) * 0.5, iconPx, iconPx), fg, 1.85);
        } else {
            ArrisIcons::draw(p, m_icon, QRectF(startX, (height() - iconPx) * 0.5, iconPx, iconPx), fg, 1.85);
            p.drawText(QRectF(startX + iconPx + gap, 0, textW + 2, height()), Qt::AlignLeft | Qt::AlignVCenter, text());
        }
    }

private:
    ArrisIcon m_icon = ArrisIcon::None;
    ThemeManager* m_theme = nullptr;
    Variant m_variant = Variant::Primary;
    bool m_iconAfter = false;
    bool m_hovered = false;
};

} // namespace

LocalPlaylistDetailPage::LocalPlaylistDetailPage(ThemeManager* theme,
                                                 LocalPlaylistStore* store,
                                                 ArtworkCache* artworkCache,
                                                 QWidget* parent)
    : QWidget(parent),
      m_theme(theme),
      m_store(store),
      m_artworkCache(artworkCache) {
    m_filterTimer.setSingleShot(true);
    m_filterTimer.setInterval(120);
    connect(&m_filterTimer, &QTimer::timeout, this, &LocalPlaylistDetailPage::applyFilter);

    buildUi();
    updateThemeStyles();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this] {
            updateThemeStyles();
            if (m_headerWidget) m_headerWidget->update();
        });
    }
}

void LocalPlaylistDetailPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Subtle tinted header (lerp(bg, primary, 0.10) -> bg)
    m_headerWidget = new TintedHeaderWidget(m_theme, this);
    auto* headerOuter = new QVBoxLayout(m_headerWidget);
    headerOuter->setContentsMargins(28, 16, 28, 18);
    headerOuter->setSpacing(14);

    auto* topBar = new QHBoxLayout();
    auto* backBtn = new ArrisBackButton(m_theme, QStringLiteral("返回音乐库"), 42, m_headerWidget);
    connect(backBtn, &QAbstractButton::clicked, this, &LocalPlaylistDetailPage::backRequested);
    topBar->addWidget(backBtn);
    topBar->addStretch();
    headerOuter->addLayout(topBar);

    auto* heroRow = new QHBoxLayout();
    heroRow->setSpacing(24);

    m_cover = new RoundedCoverWidget(m_theme, 112, false, m_headerWidget);
    m_cover->setProtrudingVinyl(true);
    m_cover->setFallbackTitle(QStringLiteral("本地歌单"));

    auto* infoCol = new QVBoxLayout();
    infoCol->setSpacing(6);
    infoCol->addStretch();

    m_eyebrowLabel = new QLabel(QStringLiteral("本地歌单"), m_headerWidget);
    m_eyebrowLabel->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 700; letter-spacing: 1px; background: transparent;"));

    m_titleLabel = new QLabel(QStringLiteral("本地歌单"), m_headerWidget);
    m_titleLabel->setStyleSheet(QStringLiteral("font-size: 26px; font-weight: 700; background: transparent;"));
    m_titleLabel->setWordWrap(true);

    m_metaLabel = new QLabel(QStringLiteral("0 首歌曲"), m_headerWidget);
    m_metaLabel->setStyleSheet(QStringLiteral("font-size: 13px; background: transparent;"));

    auto* actionsRow = new QHBoxLayout();
    actionsRow->setSpacing(10);
    actionsRow->setContentsMargins(0, 8, 0, 0);

    m_playAllBtn = new DetailIconTextButton(
        ArrisIcon::Play,
        QStringLiteral("播放全部"),
        m_theme,
        DetailIconTextButton::Variant::Primary,
        false,
        m_headerWidget);
    connect(m_playAllBtn, &QPushButton::clicked, this, [this] {
        if (!m_songListView) return;
        const auto visible = m_songListView->songModel()->visibleSongs();
        if (!visible.empty()) {
            emit playSongRequested(visible.front(), visible);
        }
    });

    m_selectBtn = new ArrisButton(QStringLiteral("多选"), m_theme, ArrisButton::Style::Secondary, m_headerWidget);
    connect(m_selectBtn, &QPushButton::clicked, this, [this] {
        toggleSelectionMode(!m_selectionMode);
    });

    m_menuBtn = new ArrisIconButton(ArrisIcon::MoreHorizontal, m_theme, 38, false, m_headerWidget);
    m_menuBtn->setToolTip(QStringLiteral("管理歌单"));
    connect(m_menuBtn, &QPushButton::clicked, this, [this] {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose, true);
        const ArrisPalette p = m_theme ? m_theme->palette() : ArrisPalette{};
        if (m_theme) {
            menu->setStyleSheet(
                QStringLiteral("QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 12px; padding: 6px; font-size: 13px; }"
                               "QMenu::item { padding: 7px 18px 7px 14px; border-radius: 8px; }"
                               "QMenu::item:selected { background: %4; color: %5; }"
                               "QMenu::separator { height: 1px; background: %3; margin: 5px 10px; }")
                    .arg(p.surfaceContainerHigh.name(), p.onSurface.name(),
                         ThemeManager::withAlpha(p.outlineVariant, 0.75).name(QColor::HexArgb),
                         ThemeManager::withAlpha(p.primary, 0.16).name(QColor::HexArgb),
                         p.accentInk.name()));
        }
        auto* addAct = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Plus, p.onSurface, 16), QStringLiteral("添加歌曲"));
        auto* renameAct = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Edit, p.onSurface, 16), QStringLiteral("重命名"));
        menu->addSeparator();
        auto* clearAct = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::ClearAll, p.onSurface, 16), QStringLiteral("清空歌单"));
        auto* deleteAct = menu->addAction(ArrisIcons::toQIcon(ArrisIcon::Trash, QColor(0xEF, 0x44, 0x44), 16), QStringLiteral("删除歌单"));

        connect(addAct, &QAction::triggered, this, [this] { emit addSongsRequested(m_playlistKey); });
        connect(renameAct, &QAction::triggered, this, &LocalPlaylistDetailPage::onRenamePlaylist);
        connect(clearAct, &QAction::triggered, this, &LocalPlaylistDetailPage::onClearPlaylist);
        connect(deleteAct, &QAction::triggered, this, &LocalPlaylistDetailPage::onDeletePlaylist);

        menu->popup(m_menuBtn->mapToGlobal(QPoint(0, m_menuBtn->height() + 4)));
    });

    actionsRow->addWidget(m_playAllBtn);
    actionsRow->addWidget(m_selectBtn);
    actionsRow->addWidget(m_menuBtn);
    actionsRow->addStretch();

    infoCol->addWidget(m_eyebrowLabel);
    infoCol->addWidget(m_titleLabel);
    infoCol->addWidget(m_metaLabel);
    infoCol->addLayout(actionsRow);
    infoCol->addStretch();

    heroRow->addWidget(m_cover);
    heroRow->addLayout(infoCol, 1);
    headerOuter->addLayout(heroRow);
    root->addWidget(m_headerWidget);

    // Pinned multi-select bar
    m_selectionBarWrap = new QWidget(this);
    m_selectionBarWrap->setVisible(false);
    auto* selOuterLayout = new QHBoxLayout(m_selectionBarWrap);
    selOuterLayout->setContentsMargins(28, 6, 28, 6);
    m_selectionBar = new ArrisSurface(m_theme, AppShapes::Medium, true, m_selectionBarWrap);
    selOuterLayout->addWidget(m_selectionBar);

    auto* selLayout = new QHBoxLayout(m_selectionBar);
    selLayout->setContentsMargins(16, 10, 16, 10);
    selLayout->setSpacing(10);

    m_selectionLabel = new QLabel(QStringLiteral("已选 0 首"), m_selectionBar);
    m_selectionLabel->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; background: transparent;"));

    auto* selectAllBtn = new ArrisButton(QStringLiteral("全选可见"), m_theme, ArrisButton::Style::Secondary, m_selectionBar);
    connect(selectAllBtn, &QPushButton::clicked, this, &LocalPlaylistDetailPage::onSelectAllVisible);

    auto* cancelSelBtn = new ArrisButton(QStringLiteral("取消"), m_theme, ArrisButton::Style::Ghost, m_selectionBar);
    connect(cancelSelBtn, &QPushButton::clicked, this, [this] { toggleSelectionMode(false); });

    m_removeSelectedBtn = new ArrisButton(QStringLiteral("移出歌单"), m_theme, ArrisButton::Style::Primary, m_selectionBar);
    connect(m_removeSelectedBtn, &QPushButton::clicked, this, &LocalPlaylistDetailPage::onRemoveSelected);

    selLayout->addWidget(m_selectionLabel);
    selLayout->addStretch();
    selLayout->addWidget(selectAllBtn);
    selLayout->addWidget(cancelSelBtn);
    selLayout->addWidget(m_removeSelectedBtn);
    root->addWidget(m_selectionBarWrap);

    // Pinned filter field + virtualized track stack
    auto* body = new QWidget(this);
    body->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(28, 8, 28, 16);
    bodyLayout->setSpacing(10);

    m_filterField = new ArrisSearchField(m_theme, QStringLiteral("在歌单内筛选…"), body);
    m_filterField->setMaximumWidth(340);
    // Only connect textChanged (clear() emits textChanged(""))
    connect(m_filterField, &ArrisSearchField::textChanged, this, [this](const QString&) {
        m_filterTimer.start();
    });
    bodyLayout->addWidget(m_filterField);

    m_listStack = new QStackedWidget(body);
    m_listStack->setStyleSheet(QStringLiteral("background: transparent;"));

    // Page 0: Empty state
    auto* emptyHost = new QWidget(m_listStack);
    auto* emptyHostLayout = new QVBoxLayout(emptyHost);
    emptyHostLayout->setContentsMargins(0, 0, 0, 0);
    auto* emptyCard = new ArrisSurface(m_theme, AppShapes::Large, false, emptyHost);
    auto* emptyVl = new QVBoxLayout(emptyCard);
    emptyVl->setContentsMargins(28, 36, 28, 36);
    emptyVl->setSpacing(10);
    auto* emptyArt = new ArrisRecordSleeveWidget(m_theme, 108, emptyCard);
    m_emptyTitle = new QLabel(QStringLiteral("歌单还是空的"), emptyCard);
    m_emptyTitle->setAlignment(Qt::AlignCenter);
    m_emptyDesc = new QLabel(QStringLiteral("点击右上角「⋯ → 添加歌曲」或在歌曲菜单中加入此歌单。"), emptyCard);
    m_emptyDesc->setAlignment(Qt::AlignCenter);
    m_emptyDesc->setWordWrap(true);
    emptyVl->addWidget(emptyArt, 0, Qt::AlignHCenter);
    emptyVl->addWidget(m_emptyTitle);
    emptyVl->addWidget(m_emptyDesc);
    emptyHostLayout->addWidget(emptyCard);
    emptyHostLayout->addStretch(1);
    m_listStack->addWidget(emptyHost);

    // Page 1: Virtualized SongListView
    m_songListView = new SongListView(m_theme, SongRowDelegate::Style::List, m_listStack);
    m_songListView->setArtworkCache(m_artworkCache);
    m_songListView->viewport()->setAutoFillBackground(false);
    connect(m_songListView, &SongListView::songActivated, this, [this](const SongItem& s, int) {
        if (m_selectionMode || !m_songListView) return;
        emit playSongRequested(s, m_songListView->songModel()->visibleSongs());
    });
    connect(m_songListView, &SongListView::playNextClicked, this, &LocalPlaylistDetailPage::playNextRequested);
    connect(m_songListView, &SongListView::moreClicked, this, &LocalPlaylistDetailPage::songMoreRequested);
    connect(m_songListView, QOverload<>::of(&SongListView::selectionChanged),
            this, &LocalPlaylistDetailPage::updateSelectionBar);
    m_listStack->addWidget(m_songListView);

    bodyLayout->addWidget(m_listStack, 1);
    root->addWidget(body, 1);
}

void LocalPlaylistDetailPage::updateThemeStyles() {
    if (!m_theme) return;
    const auto& p = m_theme->palette();
    if (m_eyebrowLabel) {
        m_eyebrowLabel->setStyleSheet(
            QStringLiteral("font-size: 11px; font-weight: 700; letter-spacing: 1px; color: %1; background: transparent;")
                .arg(p.accentInk.name()));
    }
    if (m_titleLabel) {
        m_titleLabel->setStyleSheet(
            QStringLiteral("font-size: 26px; font-weight: 700; color: %1; background: transparent;")
                .arg(p.onSurface.name()));
    }
    if (m_metaLabel) {
        m_metaLabel->setStyleSheet(
            QStringLiteral("font-size: 13px; color: %1; background: transparent;")
                .arg(p.onSurfaceVariant.name()));
    }
    if (m_selectionLabel) {
        m_selectionLabel->setStyleSheet(
            QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;")
                .arg(p.onSurface.name()));
    }
    if (m_emptyTitle) {
        m_emptyTitle->setStyleSheet(
            QStringLiteral("font-size: 16px; font-weight: 600; color: %1; background: transparent;")
                .arg(p.onSurface.name()));
    }
    if (m_emptyDesc) {
        m_emptyDesc->setStyleSheet(
            QStringLiteral("font-size: 13px; color: %1; background: transparent;")
                .arg(p.onSurfaceVariant.name()));
    }
}

void LocalPlaylistDetailPage::openPlaylist(const PlaylistKey& key) {
    m_playlistKey = key;
    m_playlistTitle.clear();
    m_selectionMode = false;
    m_filterTimer.stop();
    if (m_selectionBarWrap) m_selectionBarWrap->setVisible(false);
    if (m_selectBtn) m_selectBtn->setText(QStringLiteral("多选"));
    if (m_songListView) {
        m_songListView->setSelectionMode(false);
        m_songListView->songModel()->clearSelection();
    }
    if (m_filterField) {
        QSignalBlocker block(m_filterField);
        m_filterField->setText(QString());
    }
    refresh();
    if (m_songListView) m_songListView->scrollToTop();
}

void LocalPlaylistDetailPage::openPlaylist(const Playlist& playlist) {
    m_playlistKey = playlist.key;
    m_playlistTitle = playlist.nameQ();
    m_selectionMode = false;
    m_filterTimer.stop();
    if (m_selectionBarWrap) m_selectionBarWrap->setVisible(false);
    if (m_selectBtn) m_selectBtn->setText(QStringLiteral("多选"));
    if (m_songListView) {
        m_songListView->setSelectionMode(false);
        m_songListView->songModel()->clearSelection();
    }
    if (m_filterField) {
        QSignalBlocker block(m_filterField);
        m_filterField->setText(QString());
    }
    refresh();
    if (m_songListView) m_songListView->scrollToTop();
}

void LocalPlaylistDetailPage::refresh() {
    if (m_store) {
        if (const auto lp = m_store->findPlaylist(m_playlistKey)) {
            m_playlistTitle = QString::fromStdString(lp->name);
        } else {
            m_playlistTitle.clear();
        }
    }
    const QString displayTitle = m_playlistTitle.isEmpty() ? QStringLiteral("本地歌单") : m_playlistTitle;
    if (m_titleLabel) m_titleLabel->setText(displayTitle);
    if (m_cover) m_cover->setFallbackTitle(displayTitle);

    rebuildTracks();
    updateSelectionBar();
}

void LocalPlaylistDetailPage::setActiveSong(const TrackKey& key) {
    m_activeKey = key;
    if (m_songListView) {
        m_songListView->setActiveSong(key.isValid() ? std::optional<TrackKey>(key) : std::nullopt);
    }
}

void LocalPlaylistDetailPage::rebuildTracks() {
    std::vector<SongItem> allVisible;
    if (m_store) {
        const auto tracks = m_store->visibleTracks(m_playlistKey);
        allVisible.reserve(tracks.size());
        for (const auto& t : tracks) {
            if (t.song) allVisible.push_back(*t.song);
        }
    }

    // Load cover from first visible track with monotonic generation guard
    if (m_cover) {
        const uint64_t gen = ++m_coverGen;
        QString firstCover;
        for (const auto& s : allVisible) {
            if (!s.coverUrl().isEmpty()) {
                firstCover = s.coverUrl();
                break;
            }
        }
        if (!firstCover.isEmpty() && m_artworkCache) {
            QPointer<LocalPlaylistDetailPage> self(this);
            m_artworkCache->loadImage(firstCover, 224, [self, gen](const QPixmap& pm) {
                if (!self || self->m_coverGen != gen) return;
                if (self->m_cover && !pm.isNull()) self->m_cover->setPixmap(pm);
            });
        } else {
            m_cover->clearImage();
        }
    }

    if (m_songListView) {
        m_songListView->setSongs(allVisible, true);
        m_songListView->setFilterText(m_filterField ? m_filterField->text() : QString{});
        m_songListView->setActiveSong(m_activeKey.isValid() ? std::optional<TrackKey>(m_activeKey) : std::nullopt);
        m_songListView->songModel()->pruneSelectionToAllSongs();
    }

    updateMetaAndEmptyState();
}

void LocalPlaylistDetailPage::applyFilter() {
    if (!m_songListView) return;
    m_songListView->setFilterText(m_filterField ? m_filterField->text() : QString{});
    updateMetaAndEmptyState();
    updateSelectionBar();
}

void LocalPlaylistDetailPage::updateMetaAndEmptyState() {
    const auto* model = m_songListView ? m_songListView->songModel() : nullptr;
    const int totalCount = model ? static_cast<int>(model->allSongs().size()) : 0;
    const int visibleCount = model ? model->visibleSongCount() : 0;
    const QString query = m_filterField ? m_filterField->text().trimmed() : QString{};

    if (m_metaLabel) {
        if (query.isEmpty()) {
            m_metaLabel->setText(QStringLiteral("%1 首歌曲 · 本地歌单").arg(totalCount));
        } else {
            m_metaLabel->setText(
                QStringLiteral("显示 %1 / %2 首歌曲 · 本地歌单")
                    .arg(visibleCount)
                    .arg(totalCount));
        }
    }
    if (m_playAllBtn) {
        m_playAllBtn->setVisible(visibleCount > 0);
        m_playAllBtn->setEnabled(visibleCount > 0);
    }

    if (visibleCount == 0) {
        if (m_emptyTitle) {
            m_emptyTitle->setText(totalCount == 0 ? QStringLiteral("歌单还是空的") : QStringLiteral("没有匹配的歌曲"));
        }
        if (m_emptyDesc) {
            m_emptyDesc->setText(
                totalCount == 0
                    ? QStringLiteral("点击右上角「⋯ → 添加歌曲」或在歌曲菜单中加入此歌单。")
                    : QStringLiteral("请尝试其他筛选关键词。"));
        }
        if (m_listStack) m_listStack->setCurrentIndex(0);
    } else {
        if (m_listStack) m_listStack->setCurrentIndex(1);
    }
}

void LocalPlaylistDetailPage::toggleSelectionMode(bool enabled) {
    m_selectionMode = enabled;
    if (m_selectionBarWrap) m_selectionBarWrap->setVisible(enabled);
    if (m_selectBtn) m_selectBtn->setText(enabled ? QStringLiteral("完成") : QStringLiteral("多选"));
    if (m_songListView) {
        if (!enabled) {
            m_songListView->songModel()->clearSelection();
        }
        m_songListView->setSelectionMode(enabled);
    }
    updateSelectionBar();
}

void LocalPlaylistDetailPage::updateSelectionBar() {
    const int count = (m_songListView && m_songListView->songModel())
        ? m_songListView->songModel()->selectedCount()
        : 0;
    if (m_selectionLabel) {
        m_selectionLabel->setText(QStringLiteral("已选 %1 首").arg(count));
    }
    if (m_removeSelectedBtn) {
        m_removeSelectedBtn->setEnabled(count > 0);
    }
}

void LocalPlaylistDetailPage::onSelectAllVisible() {
    if (!m_songListView || !m_songListView->songModel()) return;
    m_songListView->songModel()->selectAllVisible();
    updateSelectionBar();
}

void LocalPlaylistDetailPage::onRemoveSelected() {
    if (!m_songListView || !m_songListView->songModel()) return;
    const auto* model = m_songListView->songModel();
    const auto& selectedKeys = model->selectedKeys();
    if (selectedKeys.empty()) return;

    // Strictly operate on visible tracks
    std::vector<TrackKey> toRemove;
    for (const auto& s : model->visibleSongs()) {
        const TrackKey tk = s.trackKey();
        if (selectedKeys.find(tk) != selectedKeys.end()) {
            toRemove.push_back(tk);
        }
    }
    if (toRemove.empty()) return;

    QPointer<LocalPlaylistDetailPage> self(this);
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("移出歌单"),
        QStringLiteral("确定将选中的 %1 首歌曲移出此歌单吗？").arg(toRemove.size()),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (!self || ans != QMessageBox::Yes) return;

    if (m_store) {
        m_store->removeTracks(m_playlistKey, toRemove);
        m_store->save();
    }
    if (m_songListView) {
        m_songListView->songModel()->clearSelection();
    }
    emit playlistMutated(m_playlistKey);
    refresh();
}

void LocalPlaylistDetailPage::onRenamePlaylist() {
    QPointer<LocalPlaylistDetailPage> self(this);
    bool ok = false;
    const QString name = QInputDialog::getText(
        this,
        QStringLiteral("重命名歌单"),
        QStringLiteral("请输入新的歌单名称："),
        QLineEdit::Normal,
        m_playlistTitle,
        &ok).trimmed();
    if (!self || !ok || name.isEmpty()) return;

    if (m_store) {
        m_store->renamePlaylist(m_playlistKey, name.toStdString());
        m_store->save();
    }
    m_playlistTitle = name;
    emit playlistMutated(m_playlistKey);
    refresh();
}

void LocalPlaylistDetailPage::onClearPlaylist() {
    QPointer<LocalPlaylistDetailPage> self(this);
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("清空歌单"),
        QStringLiteral("确定要清空「%1」中的所有歌曲吗？清空后删除记录也会一并清除，此操作无法撤销。").arg(m_playlistTitle),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (!self || ans != QMessageBox::Yes) return;

    if (m_store) {
        m_store->clearPlaylist(m_playlistKey);
        m_store->save();
    }
    if (m_songListView) {
        m_songListView->songModel()->clearSelection();
    }
    emit playlistMutated(m_playlistKey);
    refresh();
}

void LocalPlaylistDetailPage::onDeletePlaylist() {
    QPointer<LocalPlaylistDetailPage> self(this);
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("删除歌单"),
        QStringLiteral("确定要删除本地歌单「%1」吗？此操作无法撤销。").arg(m_playlistTitle),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (!self || ans != QMessageBox::Yes) return;

    const PlaylistKey deletedKey = m_playlistKey;
    if (m_store) {
        m_store->deletePlaylist(deletedKey);
        m_store->save();
    }
    // Emit playlistDeleted ONLY — MainWindow handles popping the detail page once
    emit playlistDeleted(deletedKey);
}

} // namespace arris
