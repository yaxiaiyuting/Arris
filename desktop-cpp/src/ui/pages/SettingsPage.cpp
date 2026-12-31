#include "ui/pages/SettingsPage.hpp"

#include "core/QualityLadder.hpp"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QPointer>
#include <QScrollBar>
#include <QSvgRenderer>

#include <algorithm>
#include <cmath>
#include <functional>

namespace arris {

namespace {

constexpr int kSettingsMaxWidth = 720;

QString transparentScrollStyle(ThemeManager* theme) {
    const auto pal = theme ? theme->palette() : ArrisPalette{};
    const QString handle = ThemeManager::withAlpha(pal.onSurfaceVariant, 0.30).name(QColor::HexArgb);
    return QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollArea > QWidget > QWidget { background: transparent; }"
        "QScrollBar:vertical { width: 8px; background: transparent; margin: 2px; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 4px; min-height: 28px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
        .arg(handle);
}

class ElidedPathLabel final : public QLabel {
public:
    explicit ElidedPathLabel(const QString& text, QWidget* parent = nullptr)
        : QLabel(text, parent) {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setFont(font());
        p.setPen(palette().color(foregroundRole()));
        const QFontMetrics fm(font());
        const QString elided = fm.elidedText(text(), Qt::ElideMiddle, std::max(0, width()));
        p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, elided);
    }
};

class LocalDirRow final : public QWidget {
public:
    explicit LocalDirRow(ThemeManager* theme, QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme) {
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
        const QColor bg = ThemeManager::withAlpha(pal.surfaceContainerHighest, pal.isDark ? 0.45 : 0.65);
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(QRectF(rect()), AppShapes::Small, AppShapes::Small);
    }

private:
    ThemeManager* m_theme = nullptr;
};

class TuxCircleBadge final : public QWidget {
public:
    explicit TuxCircleBadge(int sizePx, QWidget* parent = nullptr)
        : QWidget(parent),
          m_sizePx(sizePx),
          m_renderer(QStringLiteral(":/icons/tux-launcher.svg"), this) {
        setFixedSize(sizePx, sizePx);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xE4, 0xEF, 0xD1));
        p.drawEllipse(QRectF(rect()));
        const double inset = 4.0;
        const QRectF inner = QRectF(rect()).adjusted(inset, inset, -inset, -inset);
        if (m_renderer.isValid()) {
            QPainterPath clip;
            clip.addEllipse(inner);
            p.setClipPath(clip);
            m_renderer.render(&p, inner);
        }
    }

private:
    int m_sizePx = 64;
    QSvgRenderer m_renderer;
};

class AboutInfoRow final : public QWidget {
public:
    AboutInfoRow(const QString& label,
                 const QString& value,
                 ThemeManager* theme,
                 bool richLink = false,
                 bool showDivider = true,
                 QWidget* parent = nullptr)
        : QWidget(parent),
          m_theme(theme),
          m_rawValue(value),
          m_richLink(richLink),
          m_showDivider(showDivider) {
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(16, 12, 16, 12);
        row->setSpacing(14);
        m_label = new QLabel(label, this);
        m_value = new QLabel(value, this);
        m_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_value->setWordWrap(true);
        if (m_richLink) {
            m_value->setOpenExternalLinks(true);
            m_value->setTextInteractionFlags(Qt::TextBrowserInteraction);
        }
        row->addWidget(m_label);
        row->addWidget(m_value, 1);
        applyTheme();
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, &AboutInfoRow::applyTheme);
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_showDivider) return;
        QPainter p(this);
        const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
        p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.07), 0.75));
        p.drawLine(QPointF(16.0, height() - 0.5), QPointF(width() - 16.0, height() - 0.5));
    }

private:
    void applyTheme() {
        const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
        m_label->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 500; color: %1; background: transparent;")
                                   .arg(pal.onBackground.name()));
        m_value->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;")
                                   .arg(pal.onSurfaceVariant.name()));
        if (m_richLink) {
            QString html = m_rawValue;
            html.replace(QStringLiteral("color:inherit"),
                         QStringLiteral("color:%1").arg(pal.accentInk.name()));
            m_value->setText(html);
        }
    }

    ThemeManager* m_theme = nullptr;
    QString m_rawValue;
    bool m_richLink = false;
    bool m_showDivider = true;
    QLabel* m_label = nullptr;
    QLabel* m_value = nullptr;
};

} // namespace

// ---------------------------------------------------------------------------
// QrLoginDialog
// ---------------------------------------------------------------------------
QrLoginDialog::QrLoginDialog(MusicSource source, ThemeManager* theme, QWidget* parent)
    : QDialog(parent), m_source(source), m_theme(theme) {
    setWindowTitle(QStringLiteral("扫码登录 — %1").arg(sourceTitle(source)));
    setModal(true);
    setMinimumSize(340, 410);

    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};
    setStyleSheet(
        QStringLiteral("QDialog { background: %1; color: %2; }")
            .arg(palette.surface.name(), palette.onSurface.name()));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("扫码登录 %1").arg(sourceTitle(source)), this);
    title->setAlignment(Qt::AlignCenter);
    title->setWordWrap(true);
    title->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 700; color: %1; background: transparent;").arg(palette.onSurface.name()));

    m_qrWidget = new QrCodeWidget(216, this);

    m_statusLabel = new QLabel(QStringLiteral("正在获取二维码…"), this);
    m_statusLabel->setAlignment(Qt::AlignCenter);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;").arg(palette.accentInk.name()));

    m_hintLabel = new QLabel(QStringLiteral("请使用对应手机客户端扫描上方二维码并确认登录。"), this);
    m_hintLabel->setAlignment(Qt::AlignCenter);
    m_hintLabel->setWordWrap(true);
    m_hintLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    m_refreshBtn = new ArrisButton(QStringLiteral("刷新二维码"), m_theme, ArrisButton::Style::Secondary, this);
    connect(m_refreshBtn, &QPushButton::clicked, this, [this] { emit refreshRequested(m_source); });
    auto* closeBtn = new ArrisButton(QStringLiteral("关闭"), m_theme, ArrisButton::Style::Ghost, this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    btnRow->addStretch();
    btnRow->addWidget(m_refreshBtn);
    btnRow->addWidget(closeBtn);
    btnRow->addStretch();

    auto* cookieLink = new QPushButton(QStringLiteral("使用 Cookie 登录"), this);
    cookieLink->setFlat(true);
    cookieLink->setFocusPolicy(Qt::NoFocus);
    cookieLink->setCursor(Qt::PointingHandCursor);
    cookieLink->setStyleSheet(
        QStringLiteral("QPushButton { border: none; background: transparent; font-size: 12px; "
                       "color: %1; padding: 4px 8px; }"
                       "QPushButton:hover { color: %2; text-decoration: underline; }")
            .arg(palette.onSurfaceVariant.name(), palette.accentInk.name()));
    connect(cookieLink, &QPushButton::clicked, this, [this] {
        const MusicSource src = m_source;
        reject();
        emit cookieLoginRequested(src);
    });

    layout->addWidget(title);
    layout->addWidget(m_qrWidget, 0, Qt::AlignHCenter);
    layout->addWidget(m_statusLabel);
    layout->addWidget(m_hintLabel);
    layout->addLayout(btnRow);
    layout->addWidget(cookieLink, 0, Qt::AlignHCenter);
}

QString QrLoginDialog::sourceTitle(MusicSource s) {
    switch (s) {
        case MusicSource::Netease:  return QStringLiteral("网易云音乐");
        case MusicSource::QqMusic:  return QStringLiteral("QQ 音乐");
        case MusicSource::Bilibili: return QStringLiteral("B 站音乐");
        case MusicSource::Local:    return QStringLiteral("本地");
    }
    return QStringLiteral("网易云音乐");
}

void QrLoginDialog::updateSession(const QrSession& session) {
    if (session.source != m_source) return;

    if (!session.pngBase64.isEmpty()) {
        const QByteArray raw = QByteArray::fromBase64(session.pngBase64.toLatin1());
        QPixmap pm;
        if (pm.loadFromData(raw)) {
            m_qrWidget->setQrPixmap(pm);
        }
    } else if (session.qrUrl.startsWith(QStringLiteral("data:image/"))) {
        const int comma = session.qrUrl.indexOf(QLatin1Char(','));
        if (comma > 0) {
            const QByteArray raw = QByteArray::fromBase64(session.qrUrl.mid(comma + 1).toLatin1());
            QPixmap pm;
            if (pm.loadFromData(raw)) {
                m_qrWidget->setQrPixmap(pm);
            }
        }
    } else if (!session.qrUrl.isEmpty()) {
        m_qrWidget->setQrText(session.qrUrl);
    }

    QString statusText = session.message;
    switch (session.state) {
        case QrLoginState::Idle:
            if (statusText.isEmpty()) statusText = QStringLiteral("准备就绪");
            break;
        case QrLoginState::Waiting:
            if (statusText.isEmpty()) statusText = QStringLiteral("等待扫码…");
            break;
        case QrLoginState::Scanned:
            if (statusText.isEmpty()) statusText = QStringLiteral("已扫码，请在手机上确认登录");
            break;
        case QrLoginState::Success:
            if (statusText.isEmpty()) statusText = QStringLiteral("登录成功！");
            accept();
            return;
        case QrLoginState::Expired:
            if (statusText.isEmpty()) statusText = QStringLiteral("二维码已过期，请点击刷新");
            break;
        case QrLoginState::Failed:
            if (statusText.isEmpty()) statusText = QStringLiteral("登录失败，请重试");
            break;
    }
    if (m_statusLabel) m_statusLabel->setText(statusText);
}

// ---------------------------------------------------------------------------
// AccentSwatchButton
// ---------------------------------------------------------------------------
AccentSwatchButton::AccentSwatchButton(const QString& label,
                                       const QColor& color,
                                       ThemeManager* theme,
                                       QWidget* parent)
    : QAbstractButton(parent),
      m_label(label),
      m_color(color),
      m_theme(theme) {
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setToolTip(label);
    setFixedSize(58, 66);
}

void AccentSwatchButton::setSelected(bool selected) {
    if (m_selected == selected) return;
    m_selected = selected;
    update();
}

void AccentSwatchButton::setSwatchColor(const QColor& color) {
    m_color = color;
    update();
}

void AccentSwatchButton::enterEvent(QEnterEvent*) { m_hovered = true; update(); }
void AccentSwatchButton::leaveEvent(QEvent*) { m_hovered = false; update(); }

void AccentSwatchButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};
    const QPointF center(width() / 2.0, 23.0);
    const double r = 16.0;

    if (m_selected || m_hovered) {
        const QColor ring = palette.isDark ? palette.primary : palette.accentInk;
        p.setPen(QPen(m_selected ? ring : ThemeManager::withAlpha(palette.outline, 0.7),
                      m_selected ? 2.2 : 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(center, r + 4.5, r + 4.5);
    }

    p.setPen(QPen(ThemeManager::withAlpha(palette.outlineVariant, 0.6), 1.0));
    p.setBrush(m_color);
    p.drawEllipse(center, r, r);

    if (m_selected) {
        const QColor checkCol = ThemeManager::onAccentColor(m_color);
        p.setPen(QPen(checkCol, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(center.x() - 5.0, center.y() + 0.5),
                   QPointF(center.x() - 1.5, center.y() + 4.0));
        p.drawLine(QPointF(center.x() - 1.5, center.y() + 4.0),
                   QPointF(center.x() + 5.5, center.y() - 4.0));
    }

    QFont f = font();
    f.setPixelSize(11);
    f.setBold(m_selected);
    p.setFont(f);
    p.setPen(m_selected ? palette.onSurface : palette.onSurfaceVariant);
    p.drawText(QRect(0, 44, width(), 20), Qt::AlignHCenter | Qt::AlignVCenter, m_label);
}

// ---------------------------------------------------------------------------
// SettingsPage
// ---------------------------------------------------------------------------
SettingsPage::SettingsPage(ThemeManager* theme,
                           SettingsStore* settingsStore,
                           OfflineAudioCache* offlineCache,
                           ArtworkCache* artworkCache,
                           QWidget* parent)
    : QWidget(parent),
      m_theme(theme),
      m_settingsStore(settingsStore),
      m_offlineCache(offlineCache),
      m_artworkCache(artworkCache) {
    buildUi();
    updateThemeStyles();
    syncFromSettings();
    updateAccountSummary();
    updateStorageStats();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this] {
            updateThemeStyles();
            updateSwatchColors();
            rebuildLocalDirsList();
        });
    }
    if (m_settingsStore) {
        connect(m_settingsStore, &SettingsStore::settingsChanged, this, &SettingsPage::syncFromSettings);
    }
    if (m_offlineCache) {
        connect(m_offlineCache, &OfflineAudioCache::cacheChanged, this, &SettingsPage::updateStorageStats);
    }
}

QString SettingsPage::sourceLabel(MusicSource s) {
    switch (s) {
        case MusicSource::Netease:  return QStringLiteral("网易云音乐");
        case MusicSource::QqMusic:  return QStringLiteral("QQ 音乐");
        case MusicSource::Bilibili: return QStringLiteral("B 站音乐");
        case MusicSource::Local:    return QStringLiteral("本地");
    }
    return QStringLiteral("网易云音乐");
}

QString SettingsPage::formatBytes(int64_t bytes) {
    if (bytes < 0) bytes = 0;
    const double kb = 1024.0;
    const double mb = kb * 1024.0;
    const double gb = mb * 1024.0;
    if (bytes >= static_cast<int64_t>(gb)) {
        return QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / gb, 0, 'f', 2);
    }
    if (bytes >= static_cast<int64_t>(mb)) {
        return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / mb, 0, 'f', 1);
    }
    if (bytes >= static_cast<int64_t>(kb)) {
        return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / kb, 0, 'f', 0);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

void SettingsPage::clearLayout(QLayout* layout) {
    if (!layout) return;
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        } else if (QLayout* sub = item->layout()) {
            clearLayout(sub);
        }
        delete item;
    }
}

QWidget* SettingsPage::makeRowDivider(QWidget* parent, int leftInset) const {
    class HairlineDivider final : public QWidget {
    public:
        HairlineDivider(ThemeManager* theme, int inset, QWidget* p)
            : QWidget(p), m_theme(theme), m_inset(inset) {
            setFixedHeight(1);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            if (m_theme) {
                connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
            }
        }
    protected:
        void paintEvent(QPaintEvent*) override {
            QPainter p(this);
            const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
            p.setPen(QPen(ThemeManager::withAlpha(pal.onBackground, 0.07), 0.75));
            p.drawLine(QPointF(m_inset, 0.5), QPointF(width() - m_inset, 0.5));
        }
    private:
        ThemeManager* m_theme = nullptr;
        int m_inset = 16;
    };
    return new HairlineDivider(m_theme, leftInset, parent);
}

QWidget* SettingsPage::makeScrollPage(QVBoxLayout** outContentLayout) {
    auto* scroll = new QScrollArea(m_stack);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setStyleSheet(transparentScrollStyle(m_theme));
    m_scrollAreas.push_back(scroll);

    auto* host = new QWidget(scroll);
    host->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* hostLay = new QHBoxLayout(host);
    hostLay->setContentsMargins(24, 16, 24, 36);

    auto* centerWrap = new QWidget(host);
    centerWrap->setMaximumWidth(kSettingsMaxWidth);
    centerWrap->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* page = new QVBoxLayout(centerWrap);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(14);

    hostLay->addStretch(0);
    hostLay->addWidget(centerWrap, 1);
    hostLay->addStretch(0);
    scroll->setWidget(host);

    if (outContentLayout) *outContentLayout = page;
    return scroll;
}

QVBoxLayout* SettingsPage::makeSubPageShell(QWidget* pageHost,
                                            QVBoxLayout* outerLayout,
                                            const QString& title,
                                            const QString& subtitle) {
    auto* topRow = new QHBoxLayout();
    topRow->setContentsMargins(0, 2, 0, 6);
    auto* backBtn = new ArrisBackButton(m_theme, QStringLiteral("返回我的"), 42, pageHost);
    connect(backBtn, &QAbstractButton::clicked, this, &SettingsPage::goBack);
    topRow->addWidget(backBtn);
    topRow->addStretch();
    outerLayout->addLayout(topRow);

    auto* titleLbl = new QLabel(title, pageHost);
    titleLbl->setWordWrap(true);
    titleLbl->setStyleSheet(QStringLiteral("font-size: 28px; font-weight: 700; background: transparent;"));
    m_subPageTitles.push_back(titleLbl);
    outerLayout->addWidget(titleLbl);

    if (!subtitle.trimmed().isEmpty()) {
        auto* subLbl = new QLabel(subtitle, pageHost);
        subLbl->setWordWrap(true);
        subLbl->setStyleSheet(QStringLiteral("font-size: 13px; background: transparent;"));
        m_subPageSubtitles.push_back(subLbl);
        outerLayout->addWidget(subLbl);
    }

    auto* body = new QVBoxLayout();
    body->setContentsMargins(0, 6, 0, 0);
    body->setSpacing(14);
    outerLayout->addLayout(body);
    outerLayout->addStretch(1);
    return body;
}

void SettingsPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_stack = new QStackedWidget(this);
    m_stack->setStyleSheet(QStringLiteral("background: transparent;"));

    m_stack->addWidget(buildHubPage());           // 0: Hub
    m_stack->addWidget(buildAccountPage());       // 1: Account
    m_stack->addWidget(buildAppearancePage());    // 2: Appearance
    m_stack->addWidget(buildPlaybackPage());      // 3: Playback
    m_stack->addWidget(buildLyricsPage());        // 4: Lyrics
    m_stack->addWidget(buildDesktopLyricsPage()); // 5: DesktopLyrics
    m_stack->addWidget(buildStoragePage());       // 6: Storage
    m_stack->addWidget(buildAboutPage());         // 7: About

    m_stack->setCurrentIndex(static_cast<int>(SettingsGroup::Hub));
    root->addWidget(m_stack);
}

QWidget* SettingsPage::buildHubPage() {
    QVBoxLayout* page = nullptr;
    QWidget* scroll = makeScrollPage(&page);
    QWidget* host = scroll->findChild<QWidget*>();

    m_masthead = new ArrisMasthead(QStringLiteral("我的"), m_theme, true, host);
    page->addWidget(m_masthead);

    // Clickable Account Hero Card (matches mobile UserScreen.kt)
    auto* heroCard = new CoverLightCard(m_theme, AppShapes::Large, host);
    heroCard->setClickable(true);
    connect(heroCard, &CoverLightCard::clicked, this, [this] {
        openGroup(SettingsGroup::Account);
    });
    auto* heroLayout = new QHBoxLayout(heroCard);
    heroLayout->setContentsMargins(20, 20, 20, 20);
    heroLayout->setSpacing(16);

    auto* tuxBadge = new TuxCircleBadge(64, heroCard);
    auto* heroText = new QVBoxLayout();
    heroText->setSpacing(4);
    m_heroTitle = new QLabel(QStringLiteral("账号与登录"), heroCard);
    m_heroTitle->setStyleSheet(QStringLiteral("font-size: 19px; font-weight: 700; color: #FFFFFF; background: transparent;"));
    m_heroSummary = new QLabel(QStringLiteral("网易云、QQ 音乐与 B 站账号"), heroCard);
    m_heroSummary->setWordWrap(true);
    m_heroSummary->setStyleSheet(QStringLiteral("font-size: 13px; color: rgba(255,255,255,0.82); background: transparent;"));
    heroText->addWidget(m_heroTitle);
    heroText->addWidget(m_heroSummary);

    m_heroArrow = new ArrisVectorIcon(ArrisIcon::ArrowRight, m_theme, 20, false, heroCard);
    m_heroArrow->setColor(Qt::white);
    m_heroArrow->setStrokeWidth(2.0);
    m_heroArrow->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    heroLayout->addWidget(tuxBadge);
    heroLayout->addLayout(heroText, 1);
    heroLayout->addWidget(m_heroArrow);
    page->addWidget(heroCard);

    // Unified ArrisSurface containing 6 grouped nav rows with 66px-inset dividers
    auto* navCard = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* navLay = new QVBoxLayout(navCard);
    navLay->setContentsMargins(0, 4, 0, 4);
    navLay->setSpacing(0);

    m_navAppearance = new ArrisSettingsNavRow(
        ArrisIcon::Palette, QStringLiteral("外观与动效"),
        QStringLiteral("主题、强调色与封面取色"), m_theme, true, navCard);
    m_navPlayback = new ArrisSettingsNavRow(
        ArrisIcon::PlayCircle, QStringLiteral("播放与音质"),
        QStringLiteral("音质档位、无缝播放、音源与均衡器"), m_theme, true, navCard);
    m_navLyrics = new ArrisSettingsNavRow(
        ArrisIcon::Lyrics, QStringLiteral("歌词"),
        QStringLiteral("翻译、罗马音、TTML 逐字与字号"), m_theme, true, navCard);
    m_navDesktopLyrics = new ArrisSettingsNavRow(
        ArrisIcon::DesktopLyrics, QStringLiteral("桌面歌词"),
        QStringLiteral("悬浮歌词窗口、穿透锁定与字号"), m_theme, true, navCard);
    m_navStorage = new ArrisSettingsNavRow(
        ArrisIcon::Storage, QStringLiteral("存储与本地音乐"),
        QStringLiteral("本地文件夹、离线缓存与清理"), m_theme, true, navCard);
    m_navAbout = new ArrisSettingsNavRow(
        ArrisIcon::Info, QStringLiteral("关于"),
        QStringLiteral("版本、开源许可、技术栈与致谢"), m_theme, false, navCard);

    connect(m_navAppearance, &ArrisSettingsNavRow::clicked, this, [this] { openGroup(SettingsGroup::Appearance); });
    connect(m_navPlayback, &ArrisSettingsNavRow::clicked, this, [this] { openGroup(SettingsGroup::Playback); });
    connect(m_navLyrics, &ArrisSettingsNavRow::clicked, this, [this] { openGroup(SettingsGroup::Lyrics); });
    connect(m_navDesktopLyrics, &ArrisSettingsNavRow::clicked, this, [this] { openGroup(SettingsGroup::DesktopLyrics); });
    connect(m_navStorage, &ArrisSettingsNavRow::clicked, this, [this] { openGroup(SettingsGroup::Storage); });
    connect(m_navAbout, &ArrisSettingsNavRow::clicked, this, [this] { openGroup(SettingsGroup::About); });

    navLay->addWidget(m_navAppearance);
    navLay->addWidget(m_navPlayback);
    navLay->addWidget(m_navLyrics);
    navLay->addWidget(m_navDesktopLyrics);
    navLay->addWidget(m_navStorage);
    navLay->addWidget(m_navAbout);

    page->addWidget(navCard);
    page->addStretch(1);
    return scroll;
}

QWidget* SettingsPage::buildAccountPage() {
    QVBoxLayout* outer = nullptr;
    QWidget* scroll = makeScrollPage(&outer);
    QWidget* host = scroll->findChild<QWidget*>();
    auto* body = makeSubPageShell(
        host, outer,
        QStringLiteral("账号与登录"),
        QStringLiteral("各平台账号分别登录，凭证仅保存在本机。"));

    auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(0, 6, 0, 6);
    cardLay->setSpacing(0);

    const std::array<MusicSource, 3> sources = {
        MusicSource::Netease, MusicSource::QqMusic, MusicSource::Bilibili
    };
    for (size_t i = 0; i < sources.size(); ++i) {
        if (i > 0) {
            cardLay->addWidget(makeRowDivider(card, 16));
        }
        const MusicSource src = sources[i];
        auto* rowWidget = new QWidget(card);
        auto* row = new QHBoxLayout(rowWidget);
        row->setContentsMargins(16, 14, 16, 14);
        row->setSpacing(10);

        auto* info = new QVBoxLayout();
        info->setSpacing(3);
        auto* nameLabel = new QLabel(sourceLabel(src), rowWidget);
        nameLabel->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 600; background: transparent;"));
        auto* statusLabel = new QLabel(QStringLiteral("未登录"), rowWidget);
        statusLabel->setWordWrap(true);
        statusLabel->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));
        m_rowTitles.push_back(nameLabel);
        m_rowSubtitles.push_back(statusLabel);
        info->addWidget(nameLabel);
        info->addWidget(statusLabel);

        auto* cookieBtn = new ArrisButton(QStringLiteral("Cookie"), m_theme, ArrisButton::Style::Secondary, rowWidget);
        connect(cookieBtn, &QPushButton::clicked, this, [this, src] { openCookieImportDialog(src); });

        auto* qrBtn = new ArrisButton(QStringLiteral("扫码登录"), m_theme, ArrisButton::Style::Primary, rowWidget);
        connect(qrBtn, &QPushButton::clicked, this, [this, src] { openQrDialogFor(src); });

        auto* logoutBtn = new ArrisButton(QStringLiteral("退出登录"), m_theme, ArrisButton::Style::Ghost, rowWidget);
        logoutBtn->setVisible(false);
        connect(logoutBtn, &QPushButton::clicked, this, [this, src] { onLogoutClicked(src); });

        row->addLayout(info, 1);
        row->addWidget(cookieBtn);
        row->addWidget(qrBtn);
        row->addWidget(logoutBtn);
        cardLay->addWidget(rowWidget);

        m_accountRows[i] = AccountRowUi{src, nameLabel, statusLabel, qrBtn, cookieBtn, logoutBtn};
    }

    body->addWidget(card);
    return scroll;
}

QWidget* SettingsPage::buildAppearancePage() {
    QVBoxLayout* outer = nullptr;
    QWidget* scroll = makeScrollPage(&outer);
    QWidget* host = scroll->findChild<QWidget*>();
    auto* body = makeSubPageShell(
        host, outer,
        QStringLiteral("外观与动效"),
        QStringLiteral("深色使用墨色与薄荷绿，浅色沿用暖白与松绿。"));

    auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* vl = new QVBoxLayout(card);
    vl->setContentsMargins(16, 16, 16, 16);
    vl->setSpacing(14);

    auto* modeLabel = new ArrisSectionLabel(QStringLiteral("主题模式"), m_theme, card);
    m_themeModeTabs = new ArrisSegmentedTabs(
        {QStringLiteral("跟随系统"), QStringLiteral("炭灰暗色"), QStringLiteral("暖白浅色")},
        m_theme, 0, card);
    connect(m_themeModeTabs, &ArrisSegmentedTabs::currentChanged, this, [this](int idx) {
        if (m_syncing) return;
        if (m_theme) m_theme->setThemeMode(static_cast<ThemeMode>(idx));
        if (m_settingsStore) {
            m_settingsStore->update([idx](AppSettings& s) { s.themeMode = idx; });
        }
    });
    vl->addWidget(modeLabel);
    vl->addWidget(m_themeModeTabs);
    vl->addWidget(makeRowDivider(card, 0));

    auto* swatchLabel = new ArrisSectionLabel(QStringLiteral("主题强调色"), m_theme, card);
    vl->addWidget(swatchLabel);

    auto* swatchRow = new QHBoxLayout();
    swatchRow->setSpacing(10);
    const auto& presets = ThemeManager::accentPresets();
    const bool isDark = m_theme ? m_theme->isDark() : true;
    for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
        const auto& pr = presets[static_cast<size_t>(i)];
        auto* btn = new AccentSwatchButton(pr.name, isDark ? pr.darkHex : pr.lightHex, m_theme, card);
        connect(btn, &QAbstractButton::clicked, this, [this, i] {
            if (m_theme) {
                m_theme->setAccentSource(AccentSource::Preset);
                m_theme->setAccentIndex(i);
            }
            if (m_settingsStore) {
                m_settingsStore->update([i](AppSettings& s) {
                    s.accentSource = static_cast<int>(AccentSource::Preset);
                    s.accentIndex = i;
                });
            }
            syncFromSettings();
        });
        m_accentSwatches[static_cast<size_t>(i)] = btn;
        swatchRow->addWidget(btn);
    }
    swatchRow->addStretch();
    vl->addLayout(swatchRow);
    vl->addWidget(makeRowDivider(card, 0));

    auto* srcLabel = new ArrisSectionLabel(QStringLiteral("强调色来源"), m_theme, card);
    m_accentSourceTabs = new ArrisSegmentedTabs(
        {QStringLiteral("预设"), QStringLiteral("封面取色"), QStringLiteral("跟随系统")},
        m_theme, 0, card);
    connect(m_accentSourceTabs, &ArrisSegmentedTabs::currentChanged, this, [this](int idx) {
        if (m_syncing) return;
        if (m_theme) m_theme->setAccentSource(static_cast<AccentSource>(idx));
        if (m_settingsStore) {
            m_settingsStore->update([idx](AppSettings& s) { s.accentSource = idx; });
        }
    });
    vl->addWidget(srcLabel);
    vl->addWidget(m_accentSourceTabs);

    body->addWidget(card);
    return scroll;
}

QWidget* SettingsPage::buildPlaybackPage() {
    QVBoxLayout* outer = nullptr;
    QWidget* scroll = makeScrollPage(&outer);
    QWidget* host = scroll->findChild<QWidget*>();
    auto* body = makeSubPageShell(
        host, outer,
        QStringLiteral("播放与音质"),
        QStringLiteral("播放行为、音源策略、网络直连与均衡器。"));

    auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* vl = new QVBoxLayout(card);
    vl->setContentsMargins(0, 6, 0, 6);
    vl->setSpacing(0);

    // Quality dropdown row
    auto* qWrap = new QWidget(card);
    auto* qRow = new QHBoxLayout(qWrap);
    qRow->setContentsMargins(16, 12, 16, 12);
    auto* qLabel = new QLabel(QStringLiteral("首选播放音质"), qWrap);
    m_rowTitles.push_back(qLabel);
    m_qualityCombo = new QComboBox(qWrap);
    m_qualityCombo->setMinimumWidth(180);
    for (const auto level : QualityLadder::LEVELS) {
        const QString key = QString::fromUtf8(level.data(), static_cast<qsizetype>(level.size()));
        m_qualityCombo->addItem(QualityLadder::displayLabel(level), key);
    }
    connect(m_qualityCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_syncing || idx < 0) return;
        const QString key = m_qualityCombo->itemData(idx).toString();
        if (m_settingsStore) {
            m_settingsStore->update([key](AppSettings& s) { s.quality = key; });
        }
        emit qualityChanged(key);
        updateHubSubtitles();
    });
    qRow->addWidget(qLabel);
    qRow->addStretch();
    qRow->addWidget(m_qualityCombo);
    vl->addWidget(qWrap);
    vl->addWidget(makeRowDivider(card, 16));

    m_gaplessRow = new ArrisSwitchRow(
#ifdef Q_OS_MACOS
        QStringLiteral("预载下一首"),
#else
        QStringLiteral("无缝播放"),
#endif
        QStringLiteral("在曲目切换前预加载下一首，减少停顿"),
        m_theme, false, card);
    connect(m_gaplessRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.gaplessEnabled = v; });
        }
    });
    vl->addWidget(m_gaplessRow);

    m_vipTrialRow = new ArrisSwitchRow(
        QStringLiteral("VIP 曲目试听"),
        QStringLiteral("无会员权限时允许播放官方试听片段"),
        m_theme, true, card);
    connect(m_vipTrialRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.vipTrialPlayback = v; });
        }
    });
    vl->addWidget(m_vipTrialRow);

    m_biliRow = new ArrisSwitchRow(
        QStringLiteral("开启 B 站音源"),
        QStringLiteral("在搜索与解析中包含 B 站音频 / 视频分 P"),
        m_theme, false, card);
    connect(m_biliRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.bilibiliEnabled = v; });
        }
    });
    vl->addWidget(m_biliRow);

    m_bypassProxyRow = new ArrisSwitchRow(
        QStringLiteral("国内音乐直连（绕过系统代理）"),
        QStringLiteral("避免海外代理节点触发网易云地区限制"),
        m_theme, true, card);
    connect(m_bypassProxyRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.bypassProxyForCnMusic = v; });
        }
    });
    vl->addWidget(m_bypassProxyRow);

    m_crossSourceRow = new ArrisSwitchRow(
        QStringLiteral("跨源自动解锁"),
        QStringLiteral("无版权、地区限制或试听曲目自动尝试 QQ 音乐源"),
        m_theme, true, card);
    connect(m_crossSourceRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.crossSourceUnblock = v; });
        }
    });
    vl->addWidget(m_crossSourceRow);

    m_eqRow = new ArrisActionRow(
        QStringLiteral("10 段参量均衡器"),
        QStringLiteral("自定义频响曲线与预设导入导出"),
        QStringLiteral("已关闭"),
        false, m_theme, false, card);
    connect(m_eqRow, &ArrisActionRow::clicked, this, &SettingsPage::openEqualizerRequested);
    vl->addWidget(m_eqRow);
#ifdef Q_OS_MACOS
    m_eqRow->hide();
#endif

    body->addWidget(card);
    return scroll;
}

QWidget* SettingsPage::buildLyricsPage() {
    QVBoxLayout* outer = nullptr;
    QWidget* scroll = makeScrollPage(&outer);
    QWidget* host = scroll->findChild<QWidget*>();
    auto* body = makeSubPageShell(
        host, outer,
        QStringLiteral("歌词"),
        QStringLiteral("翻译、罗马音、逐字动画与字号缩放。"));

    auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* vl = new QVBoxLayout(card);
    vl->setContentsMargins(0, 6, 0, 6);
    vl->setSpacing(0);

    m_transRow = new ArrisSwitchRow(
        QStringLiteral("显示翻译"),
        QStringLiteral("在原文字幕下方展示译文"),
        m_theme, true, card);
    connect(m_transRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.showTranslation = v; });
        }
    });
    vl->addWidget(m_transRow);

    m_romanRow = new ArrisSwitchRow(
        QStringLiteral("显示罗马音"),
        QStringLiteral("针对日韩语等歌词显示注音辅助"),
        m_theme, false, card);
    connect(m_romanRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.showRomanization = v; });
        }
    });
    vl->addWidget(m_romanRow);

    m_ttmlRow = new ArrisSwitchRow(
        QStringLiteral("TTML 逐字歌词"),
        QStringLiteral("启用 AMLL 镜像的逐字时间轴歌词"),
        m_theme, true, card);
    connect(m_ttmlRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.ttmlEnabled = v; });
        }
        if (m_ttmlFirstRow) m_ttmlFirstRow->setRowEnabled(v);
    });
    vl->addWidget(m_ttmlRow);

    m_ttmlFirstRow = new ArrisSwitchRow(
        QStringLiteral("优先使用 TTML"),
        QStringLiteral("开启 TTML 逐字歌词时优先采用"),
        m_theme, false, card);
    connect(m_ttmlFirstRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([v](AppSettings& s) { s.ttmlFirst = v; });
        }
    });
    vl->addWidget(m_ttmlFirstRow);

    auto* animWrap = new QWidget(card);
    auto* animRow = new QHBoxLayout(animWrap);
    animRow->setContentsMargins(16, 12, 16, 12);
    auto* animLabel = new QLabel(QStringLiteral("逐字动画"), animWrap);
    m_rowTitles.push_back(animLabel);
    m_wordAnimCombo = new QComboBox(animWrap);
    m_wordAnimCombo->setMinimumWidth(140);
    m_wordAnimCombo->addItems({QStringLiteral("渐扫"), QStringLiteral("硬切"), QStringLiteral("关闭")});
    connect(m_wordAnimCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (!m_syncing && idx >= 0 && m_settingsStore) {
            m_settingsStore->update([idx](AppSettings& s) { s.lyricWordAnimMode = idx; });
        }
    });
    animRow->addWidget(animLabel);
    animRow->addStretch();
    animRow->addWidget(m_wordAnimCombo);
    vl->addWidget(animWrap);
    vl->addWidget(makeRowDivider(card, 16));

    auto* scaleWrap = new QWidget(card);
    auto* scaleRow = new QHBoxLayout(scaleWrap);
    scaleRow->setContentsMargins(16, 12, 16, 12);
    auto* scaleLabel = new QLabel(QStringLiteral("字号缩放"), scaleWrap);
    m_rowTitles.push_back(scaleLabel);
    m_fontScaleSlider = new QSlider(Qt::Horizontal, scaleWrap);
    m_fontScaleSlider->setFocusPolicy(Qt::NoFocus);
    m_fontScaleSlider->setRange(70, 150);
    m_fontScaleSlider->setFixedWidth(200);
    m_fontScaleValueLabel = new QLabel(QStringLiteral("1.0x"), scaleWrap);
    m_fontScaleValueLabel->setFixedWidth(44);
    m_fontScaleValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_rowSubtitles.push_back(m_fontScaleValueLabel);
    connect(m_fontScaleSlider, &QSlider::valueChanged, this, [this](int val) {
        const double scale = static_cast<double>(val) / 100.0;
        if (m_fontScaleValueLabel) {
            m_fontScaleValueLabel->setText(QStringLiteral("%1x").arg(scale, 0, 'f', 1));
        }
        if (!m_syncing && m_settingsStore) {
            m_settingsStore->update([scale](AppSettings& s) { s.lyricFontScale = scale; }, false);
        }
    });
    scaleRow->addWidget(scaleLabel);
    scaleRow->addStretch();
    scaleRow->addWidget(m_fontScaleSlider);
    scaleRow->addWidget(m_fontScaleValueLabel);
    vl->addWidget(scaleWrap);

    body->addWidget(card);
    return scroll;
}

QWidget* SettingsPage::buildDesktopLyricsPage() {
    QVBoxLayout* outer = nullptr;
    QWidget* scroll = makeScrollPage(&outer);
    QWidget* host = scroll->findChild<QWidget*>();
    auto* body = makeSubPageShell(
        host, outer,
        QStringLiteral("桌面歌词"),
        QStringLiteral("悬浮置顶歌词窗口、鼠标穿透锁定与显示样式。"));

    auto* card = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* vl = new QVBoxLayout(card);
    vl->setContentsMargins(0, 6, 0, 6);
    vl->setSpacing(0);

    m_desktopLyricsEnabledRow = new ArrisSwitchRow(
        QStringLiteral("启用桌面歌词"),
        QStringLiteral("在桌面顶层悬浮显示当前播放歌词"),
        m_theme, false, card);
    connect(m_desktopLyricsEnabledRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (m_syncing) return;
        if (m_settingsStore) m_settingsStore->update([v](AppSettings& s) { s.desktopLyricsEnabled = v; });
        emit desktopLyricsSettingsChanged();
    });
    vl->addWidget(m_desktopLyricsEnabledRow);

    m_desktopLyricsLockedRow = new ArrisSwitchRow(
        QStringLiteral("锁定桌面歌词（鼠标穿透）"),
        QStringLiteral("锁定后不拦截鼠标点击，可在系统托盘或此处随时解锁"),
        m_theme, false, card);
    connect(m_desktopLyricsLockedRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (m_syncing) return;
        if (m_settingsStore) m_settingsStore->update([v](AppSettings& s) { s.desktopLyricsLocked = v; });
        emit desktopLyricsSettingsChanged();
    });
    vl->addWidget(m_desktopLyricsLockedRow);

    m_desktopLyricsTransRow = new ArrisSwitchRow(
        QStringLiteral("桌面歌词显示翻译"),
        QStringLiteral("在桌面歌词主行下方同步显示翻译"),
        m_theme, true, card);
    connect(m_desktopLyricsTransRow, &ArrisSwitchRow::toggled, this, [this](bool v) {
        if (m_syncing) return;
        if (m_settingsStore) m_settingsStore->update([v](AppSettings& s) { s.desktopLyricsShowTranslation = v; });
        emit desktopLyricsSettingsChanged();
    });
    vl->addWidget(m_desktopLyricsTransRow);

    auto* fontWrap = new QWidget(card);
    auto* fontRow = new QHBoxLayout(fontWrap);
    fontRow->setContentsMargins(16, 12, 16, 12);
    auto* fontLabel = new QLabel(QStringLiteral("桌面歌词字号"), fontWrap);
    m_rowTitles.push_back(fontLabel);
    m_desktopLyricsFontSlider = new QSlider(Qt::Horizontal, fontWrap);
    m_desktopLyricsFontSlider->setFocusPolicy(Qt::NoFocus);
    m_desktopLyricsFontSlider->setRange(16, 54);
    m_desktopLyricsFontSlider->setFixedWidth(200);
    m_desktopLyricsFontValueLabel = new QLabel(QStringLiteral("26 px"), fontWrap);
    m_desktopLyricsFontValueLabel->setFixedWidth(48);
    m_desktopLyricsFontValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_rowSubtitles.push_back(m_desktopLyricsFontValueLabel);
    connect(m_desktopLyricsFontSlider, &QSlider::valueChanged, this, [this](int px) {
        if (m_desktopLyricsFontValueLabel) {
            m_desktopLyricsFontValueLabel->setText(QStringLiteral("%1 px").arg(px));
        }
        if (m_syncing) return;
        if (m_settingsStore) {
            m_settingsStore->update([px](AppSettings& s) { s.desktopLyricsFontSize = px; }, false);
        }
        emit desktopLyricsSettingsChanged();
    });
    fontRow->addWidget(fontLabel);
    fontRow->addStretch();
    fontRow->addWidget(m_desktopLyricsFontSlider);
    fontRow->addWidget(m_desktopLyricsFontValueLabel);
    vl->addWidget(fontWrap);
    vl->addWidget(makeRowDivider(card, 16));

    auto* resetRow = new ArrisActionRow(
        QStringLiteral("重置桌面歌词位置"),
        QStringLiteral("将桌面歌词窗口移回屏幕底部居中位置"),
        QString(), false, m_theme, false, card);
    connect(resetRow, &ArrisActionRow::clicked, this, [this] {
        emit resetDesktopLyricsPositionRequested();
    });
    vl->addWidget(resetRow);

    body->addWidget(card);
    return scroll;
}

QWidget* SettingsPage::buildStoragePage() {
    QVBoxLayout* outer = nullptr;
    QWidget* scroll = makeScrollPage(&outer);
    QWidget* host = scroll->findChild<QWidget*>();
    auto* body = makeSubPageShell(
        host, outer,
        QStringLiteral("存储与本地音乐"),
        QStringLiteral("管理本地音频目录、离线缓存上限与磁盘占用。"));

    // Card 1: Local Music Folders
    body->addWidget(new ArrisSectionLabel(QStringLiteral("本地音乐文件夹"), m_theme, host));
    auto* dirCard = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* dirVl = new QVBoxLayout(dirCard);
    dirVl->setContentsMargins(0, 6, 0, 8);
    dirVl->setSpacing(0);

    auto* addDirRow = new ArrisActionRow(
        QStringLiteral("添加本地音乐文件夹"),
        QStringLiteral("支持 FLAC / MP3 / M4A / WAV / OGG / OPUS"),
        QString(), false, m_theme, true, dirCard);
    connect(addDirRow, &ArrisActionRow::clicked, this, &SettingsPage::onAddLocalDir);
    dirVl->addWidget(addDirRow);

    auto* scanRow = new ArrisActionRow(
        QStringLiteral("立即扫描本地音乐"),
        QStringLiteral("重新读取已添加文件夹中的曲目与封面"),
        QString(), false, m_theme, true, dirCard);
    connect(scanRow, &ArrisActionRow::clicked, this, &SettingsPage::scanLocalRequested);
    dirVl->addWidget(scanRow);

    m_localDirsHost = new QWidget(dirCard);
    m_localDirsLayout = new QVBoxLayout(m_localDirsHost);
    m_localDirsLayout->setContentsMargins(16, 10, 16, 8);
    m_localDirsLayout->setSpacing(6);
    dirVl->addWidget(m_localDirsHost);
    body->addWidget(dirCard);

    // Card 2: Storage & Cache
    body->addWidget(new ArrisSectionLabel(QStringLiteral("存储与缓存"), m_theme, host));
    auto* cacheCard = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* cacheVl = new QVBoxLayout(cacheCard);
    cacheVl->setContentsMargins(0, 14, 0, 6);
    cacheVl->setSpacing(0);

    auto* usageHeader = new QWidget(cacheCard);
    auto* uhLay = new QVBoxLayout(usageHeader);
    uhLay->setContentsMargins(16, 0, 16, 8);
    uhLay->setSpacing(8);
    m_storageTotalLabel = new QLabel(QStringLiteral("缓存占用：0 B"), usageHeader);
    m_storageTotalLabel->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 600; background: transparent;"));
    m_rowTitles.push_back(m_storageTotalLabel);
    m_storageProgress = new QProgressBar(usageHeader);
    m_storageProgress->setTextVisible(false);
    m_storageProgress->setFixedHeight(6);
    m_storageProgress->setRange(0, 1000);
    uhLay->addWidget(m_storageTotalLabel);
    uhLay->addWidget(m_storageProgress);
    cacheVl->addWidget(usageHeader);

    m_offlineUsageLine = new ArrisCacheUsageLine(QStringLiteral("离线音频缓存"), QStringLiteral("0 B"), m_theme, cacheCard);
    m_artworkUsageLine = new ArrisCacheUsageLine(QStringLiteral("封面图片缓存"), QStringLiteral("0 B"), m_theme, cacheCard);
    cacheVl->addWidget(m_offlineUsageLine);
    cacheVl->addWidget(m_artworkUsageLine);

    auto* spacer = new QWidget(cacheCard);
    spacer->setFixedHeight(8);
    cacheVl->addWidget(spacer);
    cacheVl->addWidget(makeRowDivider(cacheCard, 16));

    auto* manageOfflineRow = new ArrisActionRow(
        QStringLiteral("离线缓存管理"),
        QStringLiteral("查看、播放或删除已缓存的曲目"),
        QString(), false, m_theme, true, cacheCard);
    connect(manageOfflineRow, &ArrisActionRow::clicked, this, &SettingsPage::openOfflineManagerRequested);
    cacheVl->addWidget(manageOfflineRow);

    auto* limitWrap = new QWidget(cacheCard);
    auto* limitRow = new QHBoxLayout(limitWrap);
    limitRow->setContentsMargins(16, 12, 16, 12);
    auto* limitLabel = new QLabel(QStringLiteral("离线缓存上限"), limitWrap);
    m_rowTitles.push_back(limitLabel);
    m_cacheLimitCombo = new QComboBox(limitWrap);
    m_cacheLimitCombo->setMinimumWidth(140);
    const std::vector<std::pair<QString, int>> limits = {
        {QStringLiteral("64 MB"),  64},
        {QStringLiteral("128 MB"), 128},
        {QStringLiteral("256 MB"), 256},
        {QStringLiteral("512 MB"), 512},
        {QStringLiteral("1 GB"),   1024},
        {QStringLiteral("2 GB"),   2048},
        {QStringLiteral("4 GB"),   4096},
        {QStringLiteral("8 GB"),   8192},
        {QStringLiteral("16 GB"),  16384},
    };
    for (const auto& [label, mb] : limits) {
        m_cacheLimitCombo->addItem(label, mb);
    }
    connect(m_cacheLimitCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (m_syncing || idx < 0) return;
        const int mb = m_cacheLimitCombo->itemData(idx).toInt();
        if (m_settingsStore) {
            m_settingsStore->update([mb](AppSettings& s) { s.offlineCacheLimitMb = mb; });
        }
        emit offlineCacheLimitChanged(mb);
        updateStorageStats();
    });
    limitRow->addWidget(limitLabel);
    limitRow->addStretch();
    limitRow->addWidget(m_cacheLimitCombo);
    cacheVl->addWidget(limitWrap);
    cacheVl->addWidget(makeRowDivider(cacheCard, 16));

    auto* clearOfflineRow = new ArrisActionRow(
        QStringLiteral("清空离线缓存"),
        QStringLiteral("删除所有已缓存的离线音频文件"),
        QString(), true, m_theme, true, cacheCard);
    connect(clearOfflineRow, &ArrisActionRow::clicked, this, &SettingsPage::onClearOfflineCache);
    cacheVl->addWidget(clearOfflineRow);

    auto* clearArtworkRow = new ArrisActionRow(
        QStringLiteral("清空封面缓存"),
        QStringLiteral("释放磁盘上的专辑封面缩略图"),
        QString(), false, m_theme, false, cacheCard);
    connect(clearArtworkRow, &ArrisActionRow::clicked, this, &SettingsPage::onClearArtworkCache);
    cacheVl->addWidget(clearArtworkRow);

    body->addWidget(cacheCard);
    return scroll;
}

QWidget* SettingsPage::buildAboutPage() {
    QVBoxLayout* outer = nullptr;
    QWidget* scroll = makeScrollPage(&outer);
    QWidget* host = scroll->findChild<QWidget*>();
    auto* body = makeSubPageShell(host, outer, QStringLiteral("关于"), QString());

    // Centered brand hero (matches AboutScreen.kt)
    auto* heroCol = new QVBoxLayout();
    heroCol->setContentsMargins(0, 6, 0, 12);
    heroCol->setSpacing(6);
    auto* tux = new TuxCircleBadge(88, host);
    auto* nameLbl = new QLabel(QStringLiteral("Arris"), host);
    nameLbl->setAlignment(Qt::AlignCenter);
    nameLbl->setStyleSheet(QStringLiteral("font-size: 30px; font-weight: 700; background: transparent;"));
    m_aboutTitleLabel = nameLbl;
    QString version = QStringLiteral("v") + QCoreApplication::applicationVersion();
#ifdef Q_OS_MACOS
    version += QStringLiteral(" · macOS 预览版");
#elif defined(ARRIS_LEGACY_WIN7)
    version += QStringLiteral(" · Legacy · Windows 7 SP1 x64");
#endif
    auto* verLbl = new QLabel(version, host);
    verLbl->setObjectName(QStringLiteral("aboutVersion"));
    verLbl->setAlignment(Qt::AlignCenter);
    verLbl->setStyleSheet(QStringLiteral("font-size: 12px; letter-spacing: 0.8px; background: transparent;"));
    auto* subLbl = new QLabel(QStringLiteral("开源桌面音乐客户端"), host);
    subLbl->setAlignment(Qt::AlignCenter);
    subLbl->setStyleSheet(QStringLiteral("font-size: 13px; background: transparent;"));
    m_rowSubtitles.push_back(verLbl);
    m_rowSubtitles.push_back(subLbl);
    heroCol->addWidget(tux, 0, Qt::AlignHCenter);
    heroCol->addWidget(nameLbl);
    heroCol->addWidget(verLbl);
    heroCol->addWidget(subLbl);
    body->addLayout(heroCol);

#ifndef Q_OS_MACOS
    // Card 0: 版本与更新
    body->addWidget(new ArrisSectionLabel(QStringLiteral("版本与更新"), m_theme, host));
    auto* updateCard = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* updVl = new QVBoxLayout(updateCard);
    updVl->setContentsMargins(0, 4, 0, 4);
    updVl->setSpacing(0);
    m_checkUpdateRow = new ArrisActionRow(
        QStringLiteral("检查更新"),
        QStringLiteral("点击检查桌面端最新版本"),
        QStringLiteral("检查"),
        false, m_theme, true, updateCard);
    m_checkUpdateRow->setObjectName(QStringLiteral("aboutCheckUpdateRow"));
    connect(m_checkUpdateRow, &ArrisActionRow::clicked, this, [this] {
        emit checkUpdateRequested();
    });
    m_autoCheckUpdateRow = new ArrisSwitchRow(
        QStringLiteral("自动检查更新"),
        QStringLiteral("启动时每 24 小时检查一次新版本"),
        m_theme, true, updateCard);
    m_autoCheckUpdateRow->setShowDivider(false);
    connect(m_autoCheckUpdateRow, &ArrisSwitchRow::toggled, this, [this](bool checked) {
        if (m_syncing || !m_settingsStore) return;
        m_settingsStore->update([checked](AppSettings& s) {
            s.autoCheckUpdates = checked;
        }, /*immediateSave=*/true);
    });
    updVl->addWidget(m_checkUpdateRow);
    updVl->addWidget(m_autoCheckUpdateRow);
    body->addWidget(updateCard);
#endif

    // Card 1: 项目信息
    body->addWidget(new ArrisSectionLabel(QStringLiteral("项目信息"), m_theme, host));
    auto* projCard = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* projVl = new QVBoxLayout(projCard);
    projVl->setContentsMargins(0, 4, 0, 4);
    projVl->setSpacing(0);
    projVl->addWidget(new AboutInfoRow(QStringLiteral("版本"), version, m_theme, false, true, projCard));
    projVl->addWidget(new AboutInfoRow(QStringLiteral("原作者"), QStringLiteral("Takahashi_Rinta"), m_theme, false, true, projCard));
    projVl->addWidget(new AboutInfoRow(QStringLiteral("Fork 维护"), QStringLiteral("yaxiaiyuting"), m_theme, false, true, projCard));
    projVl->addWidget(new AboutInfoRow(QStringLiteral("开源许可"), QStringLiteral("GPLv3（上游 Ncrust 为 MIT）"), m_theme, false, true, projCard));
    projVl->addWidget(new AboutInfoRow(
        QStringLiteral("官网"),
        QStringLiteral("<a href=\"https://arris.de5.net\" style=\"color:inherit;text-decoration:underline;\">arris.de5.net</a>"),
        m_theme, true, true, projCard));
    projVl->addWidget(new AboutInfoRow(
        QStringLiteral("源码仓库"),
        QStringLiteral("github.com/yaxiaiyuting/Arris"),
        m_theme, false, false, projCard));
    body->addWidget(projCard);

    // Card 2: 技术栈
    body->addWidget(new ArrisSectionLabel(QStringLiteral("技术栈"), m_theme, host));
    auto* stackCard = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* stackVl = new QVBoxLayout(stackCard);
    stackVl->setContentsMargins(0, 4, 0, 4);
    stackVl->setSpacing(0);
    stackVl->addWidget(new AboutInfoRow(QStringLiteral("编程语言"), QStringLiteral("C++20"), m_theme, false, true, stackCard));
    stackVl->addWidget(new AboutInfoRow(QStringLiteral("界面框架"), QStringLiteral("Qt 6 Widgets"), m_theme, false, true, stackCard));
    stackVl->addWidget(new AboutInfoRow(QStringLiteral("设计系统"), QStringLiteral("Arris / Kanesumi"), m_theme, false, true, stackCard));
#ifdef Q_OS_MACOS
    const auto engineName = QStringLiteral("AVFoundation");
#else
    const auto engineName = QStringLiteral("libmpv");
#endif
    stackVl->addWidget(new AboutInfoRow(QStringLiteral("音频引擎"), engineName, m_theme, false, true, stackCard));
    stackVl->addWidget(new AboutInfoRow(QStringLiteral("元数据"), QStringLiteral("TagLib"), m_theme, false, true, stackCard));
    stackVl->addWidget(new AboutInfoRow(QStringLiteral("加密与压缩"), QStringLiteral("OpenSSL + zlib"), m_theme, false, false, stackCard));
    body->addWidget(stackCard);

    // Card 3: 致谢
    body->addWidget(new ArrisSectionLabel(QStringLiteral("致谢"), m_theme, host));
    auto* creditsCard = new ArrisSurface(m_theme, AppShapes::Large, false, host);
    auto* credVl = new QVBoxLayout(creditsCard);
    credVl->setContentsMargins(0, 4, 0, 4);
    credVl->setSpacing(0);
    credVl->addWidget(new AboutInfoRow(QStringLiteral("上游项目"), QStringLiteral("GuitaristRin/Ncrust (MIT)"), m_theme, false, true, creditsCard));
    credVl->addWidget(new AboutInfoRow(QStringLiteral("歌词与播放器参考"), QStringLiteral("NeriPlayer 音理 (GPL-3.0)"), m_theme, false, true, creditsCard));
    credVl->addWidget(new AboutInfoRow(QStringLiteral("接口逻辑参考"), QStringLiteral("Suxiaoqinx/Netease_url (MIT)"), m_theme, false, true, creditsCard));
    credVl->addWidget(new AboutInfoRow(QStringLiteral("Tux 角色"), QStringLiteral("Larry Ewing / The GIMP · Arris"), m_theme, false, false, creditsCard));
    body->addWidget(creditsCard);

    return scroll;
}

void SettingsPage::openGroup(SettingsGroup group) {
    m_currentGroup = group;
    if (m_stack) {
        m_stack->setCurrentIndex(static_cast<int>(group));
    }
    const int idx = static_cast<int>(group);
    if (idx >= 0 && idx < static_cast<int>(m_scrollAreas.size())) {
        if (auto* sb = m_scrollAreas[static_cast<size_t>(idx)]->verticalScrollBar()) {
            sb->setValue(0);
        }
    }
    if (group == SettingsGroup::Storage) {
        rebuildLocalDirsList();
        updateStorageStats();
    } else if (group == SettingsGroup::Account) {
        updateAccountSummary();
    }
}

void SettingsPage::goBack() {
    openGroup(SettingsGroup::Hub);
}

void SettingsPage::updateThemeStyles() {
    if (!m_theme) return;
    const auto& p = m_theme->palette();
    const QColor sliderAccent = p.isDark ? p.primary : p.accentInk;

    const QString scrollStyle = transparentScrollStyle(m_theme);
    for (auto* s : m_scrollAreas) {
        if (s) s->setStyleSheet(scrollStyle);
    }

    if (m_themeModeTabs) {
        const bool prevSync = m_syncing;
        m_syncing = true;
        m_themeModeTabs->setCurrentIndex(static_cast<int>(m_theme->themeMode()), false);
        m_syncing = prevSync;
    }

    if (m_heroTitle) m_heroTitle->setStyleSheet(QStringLiteral("font-size: 19px; font-weight: 700; color: #FFFFFF; background: transparent;"));
    if (m_heroSummary) m_heroSummary->setStyleSheet(QStringLiteral("font-size: 13px; color: rgba(255,255,255,0.82); background: transparent;"));

    for (auto* l : m_subPageTitles) {
        if (l) l->setStyleSheet(QStringLiteral("font-size: 28px; font-weight: 700; color: %1; background: transparent;").arg(p.onBackground.name()));
    }
    for (auto* l : m_subPageSubtitles) {
        if (l) l->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;").arg(p.onSurfaceVariant.name()));
    }
    if (m_aboutTitleLabel) {
        m_aboutTitleLabel->setStyleSheet(
            QStringLiteral("font-size: 30px; font-weight: 700; color: %1; background: transparent;")
                .arg(p.onSurface.name()));
    }
    for (auto* l : m_rowTitles) {
        if (l) {
            l->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 500; color: %1; background: transparent;")
                                 .arg(p.onSurface.name()));
        }
    }
    for (auto* l : m_rowSubtitles) {
        if (l) l->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;").arg(p.onSurfaceVariant.name()));
    }

    const QString comboStyle = QStringLiteral(
        "QComboBox { background: %1; color: %2; border: 1px solid %3; border-radius: 10px; "
        "padding: 6px 12px; font-size: 13px; min-height: 24px; }"
        "QComboBox::drop-down { border: none; width: 24px; }"
        "QComboBox QAbstractItemView { background: %4; color: %2; border: 1px solid %3; "
        "selection-background-color: %5; selection-color: %6; }")
        .arg(p.surfaceContainerLow.name(), p.onSurface.name(), p.outlineVariant.name(),
             p.surfaceContainerHigh.name(), p.primary.name(), p.onPrimary.name());
    if (m_qualityCombo) m_qualityCombo->setStyleSheet(comboStyle);
    if (m_wordAnimCombo) m_wordAnimCombo->setStyleSheet(comboStyle);
    if (m_cacheLimitCombo) m_cacheLimitCombo->setStyleSheet(comboStyle);

    const QString sliderStyle = QStringLiteral(
        "QSlider::groove:horizontal { height: 4px; background: %1; border-radius: 2px; }"
        "QSlider::sub-page:horizontal { background: %2; border-radius: 2px; }"
        "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -5px 0; "
        "border-radius: 7px; background: %2; }")
        .arg(p.surfaceContainerHighest.name(), sliderAccent.name());
    if (m_fontScaleSlider) m_fontScaleSlider->setStyleSheet(sliderStyle);
    if (m_desktopLyricsFontSlider) m_desktopLyricsFontSlider->setStyleSheet(sliderStyle);

    if (m_storageProgress) {
        m_storageProgress->setStyleSheet(
            QStringLiteral("QProgressBar { background: %1; border-radius: 3px; border: none; }"
                           "QProgressBar::chunk { background: %2; border-radius: 3px; }")
                .arg(p.surfaceContainerHighest.name(), sliderAccent.name()));
    }
}

void SettingsPage::updateSwatchColors() {
    const auto& presets = ThemeManager::accentPresets();
    const bool isDark = m_theme ? m_theme->isDark() : true;
    for (size_t i = 0; i < presets.size(); ++i) {
        if (m_accentSwatches[i]) {
            m_accentSwatches[i]->setSwatchColor(isDark ? presets[i].darkHex : presets[i].lightHex);
        }
    }
}

void SettingsPage::refresh() {
    syncFromSettings();
    updateAccountSummary();
    rebuildLocalDirsList();
    updateStorageStats();
    updateHubSubtitles();
}

void SettingsPage::updateHubSubtitles() {
    const AppSettings s = m_settingsStore ? m_settingsStore->settings() : AppSettings{};
    if (m_eqRow) {
        m_eqRow->setTrailingText(s.eqEnabled
            ? QStringLiteral("已开启 · %1").arg(s.eqPresetName)
            : QStringLiteral("已关闭"));
    }
    if (m_navPlayback) {
        const QString qLabel = QualityLadder::displayLabel(s.quality.toStdString());
        m_navPlayback->setSubtitle(QStringLiteral("%1 · 无缝播放、音源与均衡器").arg(qLabel));
    }
    if (m_navDesktopLyrics) {
        m_navDesktopLyrics->setSubtitle(s.desktopLyricsEnabled
            ? (s.desktopLyricsLocked ? QStringLiteral("已启用（锁定穿透）") : QStringLiteral("已启用"))
            : QStringLiteral("悬浮歌词窗口、穿透锁定与字号"));
    }
    if (m_navAbout) {
        m_navAbout->setSubtitle(m_hasUpdateAvailable && !m_availableUpdateVersion.isEmpty()
            ? QStringLiteral("发现新版本 v%1 · 点击查看").arg(m_availableUpdateVersion)
            : QStringLiteral("版本、开源许可、技术栈与致谢"));
    }
}

void SettingsPage::setUpdateStatus(const QString& subtitle,
                                   const QString& trailingText,
                                   bool hasUpdate,
                                   const QString& latestVersion) {
    m_hasUpdateAvailable = hasUpdate;
    m_availableUpdateVersion = latestVersion;
    if (m_checkUpdateRow) {
        m_checkUpdateRow->setSubtitle(subtitle);
        m_checkUpdateRow->setTrailingText(trailingText);
        m_checkUpdateRow->setAccentLabel(hasUpdate);
    }
    updateHubSubtitles();
}

void SettingsPage::syncFromSettings() {
    m_syncing = true;
    const AppSettings s = m_settingsStore ? m_settingsStore->settings() : AppSettings{};

    if (m_themeModeTabs) {
        const int activeMode = m_theme ? static_cast<int>(m_theme->themeMode()) : std::clamp(s.themeMode, 0, 2);
        m_themeModeTabs->setCurrentIndex(activeMode, false);
    }
    if (m_accentSourceTabs) {
        m_accentSourceTabs->setCurrentIndex(std::clamp(s.accentSource, 0, 2), false);
    }
    for (int i = 0; i < static_cast<int>(m_accentSwatches.size()); ++i) {
        if (m_accentSwatches[static_cast<size_t>(i)]) {
            m_accentSwatches[static_cast<size_t>(i)]->setSelected(
                s.accentSource == static_cast<int>(AccentSource::Preset) && s.accentIndex == i);
        }
    }

    if (m_qualityCombo) {
        const int idx = m_qualityCombo->findData(s.quality);
        if (idx >= 0) m_qualityCombo->setCurrentIndex(idx);
    }
    if (m_gaplessRow) m_gaplessRow->setChecked(s.gaplessEnabled);
    if (m_vipTrialRow) m_vipTrialRow->setChecked(s.vipTrialPlayback);
    if (m_biliRow) m_biliRow->setChecked(s.bilibiliEnabled);
    if (m_bypassProxyRow) m_bypassProxyRow->setChecked(s.bypassProxyForCnMusic);
    if (m_crossSourceRow) m_crossSourceRow->setChecked(s.crossSourceUnblock);

    if (m_transRow) m_transRow->setChecked(s.showTranslation);
    if (m_romanRow) m_romanRow->setChecked(s.showRomanization);
    if (m_ttmlRow) m_ttmlRow->setChecked(s.ttmlEnabled);
    if (m_ttmlFirstRow) {
        m_ttmlFirstRow->setChecked(s.ttmlFirst);
        m_ttmlFirstRow->setRowEnabled(s.ttmlEnabled);
    }
    if (m_wordAnimCombo) m_wordAnimCombo->setCurrentIndex(std::clamp(s.lyricWordAnimMode, 0, 2));
    if (m_fontScaleSlider) {
        const int val = std::clamp(static_cast<int>(std::lround(s.lyricFontScale * 100.0)), 70, 150);
        m_fontScaleSlider->setValue(val);
        if (m_fontScaleValueLabel) {
            m_fontScaleValueLabel->setText(QStringLiteral("%1x").arg(static_cast<double>(val) / 100.0, 0, 'f', 1));
        }
    }

    if (m_desktopLyricsEnabledRow) m_desktopLyricsEnabledRow->setChecked(s.desktopLyricsEnabled);
    if (m_desktopLyricsLockedRow) m_desktopLyricsLockedRow->setChecked(s.desktopLyricsLocked);
    if (m_desktopLyricsTransRow) m_desktopLyricsTransRow->setChecked(s.desktopLyricsShowTranslation);
    if (m_desktopLyricsFontSlider) {
        const int px = std::clamp(s.desktopLyricsFontSize, 16, 54);
        m_desktopLyricsFontSlider->setValue(px);
        if (m_desktopLyricsFontValueLabel) {
            m_desktopLyricsFontValueLabel->setText(QStringLiteral("%1 px").arg(px));
        }
    }

    if (m_cacheLimitCombo) {
        const int idx = m_cacheLimitCombo->findData(s.offlineCacheLimitMb);
        if (idx >= 0) m_cacheLimitCombo->setCurrentIndex(idx);
    }
    if (m_autoCheckUpdateRow) {
        m_autoCheckUpdateRow->setChecked(s.autoCheckUpdates);
    }

    updateHubSubtitles();
    rebuildLocalDirsList();
    m_syncing = false;
}

void SettingsPage::setAccountProfile(const AccountProfile& profile) {
    m_profiles[static_cast<int>(profile.source)] = profile;
    updateAccountSummary();
}

void SettingsPage::updateAccountSummary() {
    QString primaryNick;
    QStringList connectedSources;
    for (auto& row : m_accountRows) {
        const auto it = m_profiles.find(static_cast<int>(row.source));
        QString statusText = QStringLiteral("未登录");
        bool loggedIn = false;
        if (it != m_profiles.end()) {
            const auto& prof = it->second;
            loggedIn = prof.loggedIn;
            if (prof.sessionExpired) {
                statusText = QStringLiteral("登录已过期，请重新扫码");
            } else if (prof.loggedIn) {
                if (primaryNick.isEmpty() && !prof.nickname.isEmpty()) {
                    primaryNick = prof.nickname;
                }
                statusText = prof.nickname.isEmpty()
                    ? QStringLiteral("已登录")
                    : QStringLiteral("已登录 · %1").arg(prof.nickname);
                if (!prof.vipLabel.isEmpty()) {
                    statusText += QStringLiteral(" (%1)").arg(prof.vipLabel);
                } else if (prof.isVip) {
                    statusText += QStringLiteral(" (VIP)");
                }
                connectedSources.push_back(sourceLabel(row.source));
            }
        }
        if (row.statusLabel) row.statusLabel->setText(statusText);
        if (row.qrBtn) row.qrBtn->setVisible(!loggedIn);
        if (row.cookieBtn) row.cookieBtn->setVisible(!loggedIn);
        if (row.logoutBtn) row.logoutBtn->setVisible(loggedIn);
    }

    if (m_heroTitle) {
        m_heroTitle->setText(primaryNick.isEmpty() ? QStringLiteral("账号与登录") : primaryNick);
    }
    if (m_heroSummary) {
        if (connectedSources.isEmpty()) {
            m_heroSummary->setText(QStringLiteral("网易云、QQ 音乐与 B 站账号"));
        } else {
            m_heroSummary->setText(QStringLiteral("已连接：%1").arg(connectedSources.join(QStringLiteral("  ·  "))));
        }
    }
}

void SettingsPage::openQrDialogFor(MusicSource source) {
    closeQrDialog();
    m_qrDialog = new QrLoginDialog(source, m_theme, this);
    m_qrDialog->setAttribute(Qt::WA_DeleteOnClose, true);
    connect(m_qrDialog, &QrLoginDialog::refreshRequested, this, &SettingsPage::qrLoginRequested);
    connect(m_qrDialog, &QrLoginDialog::cookieLoginRequested, this, [this](MusicSource src) {
        openCookieImportDialog(src);
    }, Qt::QueuedConnection);
    connect(m_qrDialog, &QDialog::rejected, this, [this, source] {
        emit qrCancelRequested(source);
    });
    connect(m_qrDialog, &QObject::destroyed, this, [this] {
        m_qrDialog = nullptr;
    });
    m_qrDialog->show();
    emit qrLoginRequested(source);
}

void SettingsPage::updateQrSession(const QrSession& session) {
    if (!m_qrDialog || m_qrDialog->source() != session.source) {
        closeQrDialog();
        m_qrDialog = new QrLoginDialog(session.source, m_theme, this);
        m_qrDialog->setAttribute(Qt::WA_DeleteOnClose, true);
        connect(m_qrDialog, &QrLoginDialog::refreshRequested, this, &SettingsPage::qrLoginRequested);
        connect(m_qrDialog, &QrLoginDialog::cookieLoginRequested, this, [this](MusicSource src) {
            openCookieImportDialog(src);
        }, Qt::QueuedConnection);
        connect(m_qrDialog, &QDialog::rejected, this, [this, src = session.source] {
            emit qrCancelRequested(src);
        });
        connect(m_qrDialog, &QObject::destroyed, this, [this] {
            m_qrDialog = nullptr;
        });
        m_qrDialog->show();
    }
    m_qrDialog->updateSession(session);
}

void SettingsPage::closeQrDialog() {
    if (m_qrDialog) {
        auto* dlg = m_qrDialog;
        m_qrDialog = nullptr;
        dlg->close();
    }
}

void SettingsPage::openCookieImportDialog(MusicSource source) {
    QPointer<SettingsPage> self(this);
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("导入 %1 Cookie").arg(sourceLabel(source)));
    dlg.setMinimumSize(460, 260);
    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};
    dlg.setStyleSheet(QStringLiteral("QDialog { background: %1; color: %2; }").arg(palette.surface.name(), palette.onSurface.name()));

    auto* vl = new QVBoxLayout(&dlg);
    vl->setContentsMargins(20, 18, 20, 18);
    vl->setSpacing(12);

    auto* hint = new QLabel(QStringLiteral("请粘贴完整的 Cookie 字符串（例如 MUSIC_U=... 或 uin=...）："), &dlg);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));

    auto* edit = new QPlainTextEdit(&dlg);
    edit->setPlaceholderText(QStringLiteral("粘贴 Cookie 内容…"));
    edit->setStyleSheet(
        QStringLiteral("QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 8px; }")
            .arg(palette.surfaceContainerLowest.name(), palette.onSurface.name(), palette.outlineVariant.name()));

    auto* btnRow = new QHBoxLayout();
    auto* cancelBtn = new ArrisButton(QStringLiteral("取消"), m_theme, ArrisButton::Style::Ghost, &dlg);
    auto* importBtn = new ArrisButton(QStringLiteral("导入"), m_theme, ArrisButton::Style::Primary, &dlg);
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(importBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnRow->addStretch();
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(importBtn);

    vl->addWidget(hint);
    vl->addWidget(edit, 1);
    vl->addLayout(btnRow);

    if (dlg.exec() == QDialog::Accepted && self) {
        const QString cookie = edit->toPlainText().trimmed();
        if (!cookie.isEmpty()) {
            emit cookieImportRequested(source, cookie);
        }
    }
}

void SettingsPage::onLogoutClicked(MusicSource source) {
    QPointer<SettingsPage> self(this);
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("退出登录"),
        QStringLiteral("确定要退出 %1 账号吗？").arg(sourceLabel(source)),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (!self || ans != QMessageBox::Yes) return;
    emit logoutRequested(source);
}

void SettingsPage::rebuildLocalDirsList() {
    clearLayout(m_localDirsLayout);
    if (!m_localDirsHost) return;
    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};
    const QStringList dirs = m_settingsStore ? m_settingsStore->settings().localMusicDirs : QStringList{};

    if (dirs.isEmpty()) {
        auto* empty = new QLabel(QStringLiteral("尚未添加本地音乐文件夹"), m_localDirsHost);
        empty->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent; padding: 4px 0;").arg(palette.onSurfaceVariant.name()));
        m_localDirsLayout->addWidget(empty);
        return;
    }

    for (const auto& dir : dirs) {
        auto* rowWidget = new LocalDirRow(m_theme, m_localDirsHost);
        auto* hl = new QHBoxLayout(rowWidget);
        hl->setContentsMargins(12, 8, 8, 8);
        hl->setSpacing(10);
        auto* pathLabel = new ElidedPathLabel(dir, rowWidget);
        pathLabel->setToolTip(dir);
        pathLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;").arg(palette.onSurface.name()));
        auto* removeBtn = new ArrisButton(QStringLiteral("移除"), m_theme, ArrisButton::Style::Ghost, rowWidget);
        connect(removeBtn, &QPushButton::clicked, this, [this, dir] {
            if (!m_settingsStore) return;
            QStringList next;
            m_settingsStore->update([dir, &next](AppSettings& s) {
                s.localMusicDirs.removeAll(dir);
                next = s.localMusicDirs;
            });
            emit localDirsChanged(next);
        });
        hl->addWidget(pathLabel, 1);
        hl->addWidget(removeBtn);
        m_localDirsLayout->addWidget(rowWidget);
    }
}

void SettingsPage::onAddLocalDir() {
    QPointer<SettingsPage> self(this);
    const QString dir = QFileDialog::getExistingDirectory(
        this,
        QStringLiteral("选择本地音乐文件夹"),
        QDir::homePath(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!self || dir.isEmpty()) return;

    QStringList next;
    if (m_settingsStore) {
        m_settingsStore->update([dir, &next](AppSettings& s) {
            if (!s.localMusicDirs.contains(dir)) {
                s.localMusicDirs.push_back(dir);
            }
            next = s.localMusicDirs;
        });
    } else {
        next.push_back(dir);
        rebuildLocalDirsList();
    }
    emit localDirsChanged(next);
}

void SettingsPage::updateStorageStats() {
    const int64_t offlineBytes = m_offlineCache ? m_offlineCache->totalBytes() : 0;
    const int64_t artBytes = m_artworkCache ? m_artworkCache->diskUsageBytes() : 0;
    const int64_t totalBytes = offlineBytes + artBytes;
    const int64_t limitBytes = std::max<int64_t>(
        1, m_offlineCache ? m_offlineCache->limitBytes()
                          : (int64_t{AppSettings::kMinOfflineCacheMb} * 1024 * 1024));

    if (m_storageTotalLabel) {
        m_storageTotalLabel->setText(QStringLiteral("缓存占用：%1").arg(formatBytes(totalBytes)));
    }
    if (m_storageProgress) {
        const int permille = static_cast<int>(std::clamp<int64_t>((offlineBytes * 1000) / limitBytes, 0, 1000));
        m_storageProgress->setValue(permille);
    }
    if (m_offlineUsageLine) {
        m_offlineUsageLine->setValue(formatBytes(offlineBytes));
    }
    if (m_artworkUsageLine) {
        m_artworkUsageLine->setValue(formatBytes(artBytes));
    }
}

void SettingsPage::onClearOfflineCache() {
    QPointer<SettingsPage> self(this);
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("清空离线缓存"),
        QStringLiteral("确定要删除所有离线缓存的音频文件吗？"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (!self || ans != QMessageBox::Yes) return;
    if (m_offlineCache) m_offlineCache->clearAll();
    emit offlineCacheCleared();
    updateStorageStats();
}

void SettingsPage::onClearArtworkCache() {
    QPointer<SettingsPage> self(this);
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("清空封面缓存"),
        QStringLiteral("确定要删除本地缓存的专辑封面图片吗？"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (!self || ans != QMessageBox::Yes) return;
    if (m_artworkCache) {
        m_artworkCache->clearMemoryCache();
        m_artworkCache->clearDiskCache();
    }
    emit artworkCacheCleared();
    updateStorageStats();
}

} // namespace arris
