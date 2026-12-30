#include "ui/pages/TogetherPage.hpp"

#include "ui/widgets/ArrisIcons.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>

#include <algorithm>
#include <functional>

namespace arris {

namespace {

constexpr int kTogetherMaxWidth = 720;

/// Returns a monospace font guaranteed to contain ASCII letters and digits.
/// On some Linux systems `fc-match monospace` resolves to symbol-only fonts
/// (e.g. PowerlineSymbols.otf), which renders room codes as missing-glyph boxes.
QFont makeSafeMonoFont(int pixelSize, bool bold = false) {
    auto hasAscii = [](const QFont& f) {
        const QFontMetrics fm(f);
        return fm.inFont(QLatin1Char('0')) && fm.inFont(QLatin1Char('a')) && fm.inFont(QLatin1Char('Z'));
    };

    static const QStringList kCandidates = {
        QStringLiteral("JetBrains Mono"),
        QStringLiteral("Cascadia Mono"),
        QStringLiteral("Noto Sans Mono"),
        QStringLiteral("DejaVu Sans Mono"),
        QStringLiteral("Liberation Mono"),
        QStringLiteral("Ubuntu Mono"),
        QStringLiteral("Hack"),
        QStringLiteral("Fira Code"),
        QStringLiteral("Source Code Pro"),
        QStringLiteral("Consolas"),
        QStringLiteral("SF Mono"),
        QStringLiteral("Menlo"),
    };

    QFont chosen;
    const QStringList families = QFontDatabase::families();
    bool found = false;
    for (const QString& name : kCandidates) {
        if (families.contains(name, Qt::CaseInsensitive)) {
            QFont f(name);
            f.setPixelSize(pixelSize);
            f.setBold(bold);
            if (hasAscii(f)) {
                chosen = f;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        QFont sys = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        sys.setPixelSize(pixelSize);
        sys.setBold(bold);
        if (hasAscii(sys)) {
            chosen = sys;
        } else {
            chosen = QApplication::font();
            chosen.setPixelSize(pixelSize);
            chosen.setBold(bold);
        }
    }
    return chosen;
}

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

class ElidedRoomLabel final : public QLabel {
public:
    explicit ElidedRoomLabel(const QString& text, QWidget* parent = nullptr)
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
        const QString elided = fm.elidedText(text(), Qt::ElideRight, std::max(0, width()));
        p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, elided);
    }
};

/// Borderless subtle tinted row for active rooms inside the outer ArrisSurface card.
class ActiveRoomRow final : public QWidget {
public:
    ActiveRoomRow(ThemeManager* theme,
                  std::function<void()> onClick,
                  QWidget* parent = nullptr)
        : QWidget(parent), m_theme(theme), m_onClick(std::move(onClick)) {
        setCursor(Qt::PointingHandCursor);
        if (m_theme) {
            connect(m_theme, &ThemeManager::themeChanged, this, QOverload<>::of(&QWidget::update));
        }
    }

protected:
    void enterEvent(QEnterEvent*) override { m_hovered = true; update(); }
    void leaveEvent(QEvent*) override { m_hovered = false; m_pressed = false; update(); }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            m_pressed = true;
            update();
        } else {
            QWidget::mousePressEvent(e);
        }
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            const bool fire = m_pressed && rect().contains(e->position().toPoint());
            m_pressed = false;
            update();
            if (fire && m_onClick) m_onClick();
        } else {
            QWidget::mouseReleaseEvent(e);
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = m_theme ? m_theme->palette() : ArrisPalette{};
        QColor bg = ThemeManager::withAlpha(pal.surfaceContainerHighest, pal.isDark ? 0.45 : 0.65);
        if (m_pressed) {
            bg = ThemeManager::withAlpha(pal.accentInk, pal.isDark ? 0.16 : 0.12);
        } else if (m_hovered) {
            bg = ThemeManager::withAlpha(pal.surfaceContainerHighest, pal.isDark ? 0.78 : 0.95);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(QRectF(rect()), AppShapes::Medium, AppShapes::Medium);
    }

private:
    ThemeManager* m_theme = nullptr;
    std::function<void()> m_onClick;
    bool m_hovered = false;
    bool m_pressed = false;
};

} // namespace

TogetherPage::TogetherPage(ThemeManager* theme,
                           TogetherClient* client,
                           SettingsStore* settingsStore,
                           QWidget* parent)
    : QWidget(parent),
      m_theme(theme),
      m_client(client),
      m_settingsStore(settingsStore) {
    buildUi();
    updateThemeStyles();
    updateModeUi();
    updateActionEmphasis();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, [this] {
            updateThemeStyles();
            if (m_hasScannedRooms) {
                rebuildActiveRooms(m_cachedRooms);
            }
        });
    }
    if (m_client) {
        connect(m_client, &TogetherClient::roomStateChanged, this, &TogetherPage::updateStatusCard);
        connect(m_client, &TogetherClient::sessionChanged, this, [this](bool inRoom, bool, const QString&) {
            if (inRoom) {
                m_transportMode = m_client->transportMode();
                if (m_modeTabs) {
                    m_modeTabs->setCurrentIndex(m_transportMode == TogetherTransportMode::Lan ? 1 : 0, false);
                }
                updateModeUi();
            } else {
                m_nextUpTitle.clear();
            }
            updateStatusCard();
        });
        connect(m_client, &TogetherClient::statusTextChanged, this, [this](const QString& text) {
            m_sessionFeedback = text;
            updateStatusCard();
        });
        connect(m_client, &TogetherClient::roomClosed, this, [this](const QString& reason) {
            m_joining = false;
            if (m_createBtn) m_createBtn->setEnabled(true);
            if (m_joinBtn) m_joinBtn->setEnabled(true);
            if (m_statusMessage && !reason.isEmpty()) {
                m_statusMessage->setText(QStringLiteral("房间已断开：%1").arg(reason));
            }
            m_nextUpTitle.clear();
            updateStatusCard();
        });
        connect(m_client, &TogetherClient::logAppended, this, [this](const QString& line) {
            if (m_logView) m_logView->appendPlainText(line);
            if (m_logCountLabel && m_client) {
                m_logCountLabel->setText(QStringLiteral("%1 条记录").arg(m_client->diagnosticsLog().size()));
            }
            if (m_joining) {
                const int errPos = line.indexOf(QStringLiteral("ws error:"));
                if (errPos >= 0) {
                    const QString detail = line.mid(errPos + 9).trimmed();
                    m_lastWsError = detail;
                    if (!m_client || !m_client->isInRoom()) {
                        onJoinFailed(detail);
                    }
                }
            }
        });
    }

    refresh();
}

void TogetherPage::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setStyleSheet(transparentScrollStyle(m_theme));

    auto* host = new QWidget(m_scroll);
    host->setAttribute(Qt::WA_TranslucentBackground, true);
    host->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* centerRow = new QHBoxLayout(host);
    centerRow->setContentsMargins(24, 16, 24, 32);
    centerRow->setSpacing(0);

    m_content = new QWidget(host);
    m_content->setMaximumWidth(kTogetherMaxWidth);
    m_content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_content->setStyleSheet(QStringLiteral("background: transparent;"));

    auto* contentLayout = new QVBoxLayout(m_content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(16);

    centerRow->addStretch(1);
    centerRow->addWidget(m_content, 100);
    centerRow->addStretch(1);

    // Optional circular back button + Masthead
    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(12);
    m_backBtn = new ArrisBackButton(m_theme, QStringLiteral("返回"), 42, m_content);
    m_backBtn->setVisible(false);
    connect(m_backBtn, &QAbstractButton::clicked, this, &TogetherPage::backRequested);
    m_masthead = new ArrisMasthead(QStringLiteral("一起听"), m_theme, true, m_content);
    headerRow->addWidget(m_backBtn, 0, Qt::AlignVCenter);
    headerRow->addWidget(m_masthead, 1);
    contentLayout->addLayout(headerRow);

    // ---- Status Stack: Not-in-room vs In-room ----
    m_statusStack = new QStackedWidget(m_content);

    // Page 0: Calm invitation banner matching TogetherScreen.kt
    auto* inviteCard = new ArrisSurface(m_theme, AppShapes::ExtraLarge, true, m_statusStack);
    auto* inviteLayout = new QHBoxLayout(inviteCard);
    inviteLayout->setContentsMargins(24, 22, 24, 22);
    inviteLayout->setSpacing(20);

    auto* inviteTextCol = new QVBoxLayout();
    inviteTextCol->setSpacing(8);
    m_inviteBars = new ArrisSoundBarsWidget(m_theme, 62, 18, inviteCard);
    m_inviteTitle = new QLabel(QStringLiteral("创建房间邀请朋友，或输入房间码加入。"), inviteCard);
    m_inviteTitle->setWordWrap(true);
    m_inviteTitle->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; background: transparent;"));
    m_inviteSub = new QLabel(
        QStringLiteral("进度、切歌与队列自动保持同步，支持跨网络中继与局域网直连。"),
        inviteCard);
    m_inviteSub->setWordWrap(true);
    m_inviteSub->setStyleSheet(QStringLiteral("font-size: 13px; background: transparent;"));
    inviteTextCol->addWidget(m_inviteBars, 0, Qt::AlignLeft);
    inviteTextCol->addWidget(m_inviteTitle);
    inviteTextCol->addWidget(m_inviteSub);

    auto* recordSleeve = new ArrisRecordSleeveWidget(m_theme, 108, inviteCard);
    inviteLayout->addLayout(inviteTextCol, 1);
    inviteLayout->addWidget(recordSleeve, 0, Qt::AlignVCenter);
    m_statusStack->addWidget(inviteCard);

    // Page 1: In-room status card matching TogetherScreen.kt:RoomStatusCard
    auto* inRoomCard = new ArrisSurface(m_theme, AppShapes::ExtraLarge, true, m_statusStack);
    auto* inRoomLayout = new QVBoxLayout(inRoomCard);
    inRoomLayout->setContentsMargins(24, 22, 24, 22);
    inRoomLayout->setSpacing(10);

    auto* badgesRow = new QHBoxLayout();
    badgesRow->setSpacing(10);
    m_statusBars = new ArrisSoundBarsWidget(m_theme, 52, 16, inRoomCard);
    m_syncStatusLabel = new QLabel(QStringLiteral("● 实时同步中"), inRoomCard);
    m_roleBadge = new QLabel(QStringLiteral("房主"), inRoomCard);
    m_memberBadge = new QLabel(QStringLiteral("1 人在线"), inRoomCard);
    badgesRow->addWidget(m_statusBars);
    badgesRow->addWidget(m_syncStatusLabel);
    badgesRow->addWidget(m_roleBadge);
    badgesRow->addWidget(m_memberBadge);
    badgesRow->addStretch();

    m_roomCodeLabel = new QLabel(QStringLiteral("------"), inRoomCard);
    m_roomCodeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont mono = makeSafeMonoFont(26, true);
    mono.setLetterSpacing(QFont::AbsoluteSpacing, 2.5);
    m_roomCodeLabel->setFont(mono);

    m_sessionStatusLabel = new QLabel(inRoomCard);
    m_sessionStatusLabel->setWordWrap(true);
    m_sessionStatusLabel->setVisible(false);

    m_nextUpLabel = new QLabel(inRoomCard);
    m_nextUpLabel->setWordWrap(true);
    m_nextUpLabel->setVisible(false);

    auto* roomActions = new QHBoxLayout();
    roomActions->setSpacing(10);
    m_copyInviteBtn = new ArrisButton(QStringLiteral("复制邀请码"), m_theme, ArrisButton::Style::Secondary, inRoomCard);
    connect(m_copyInviteBtn, &QPushButton::clicked, this, &TogetherPage::onCopyInvite);
    m_leaveBtn = new ArrisButton(QStringLiteral("离开房间"), m_theme, ArrisButton::Style::Ghost, inRoomCard);
    connect(m_leaveBtn, &QPushButton::clicked, this, &TogetherPage::onLeaveRoom);
    roomActions->addWidget(m_copyInviteBtn);
    roomActions->addWidget(m_leaveBtn);
    roomActions->addStretch();

    inRoomLayout->addLayout(badgesRow);
    inRoomLayout->addWidget(m_roomCodeLabel);
    inRoomLayout->addWidget(m_sessionStatusLabel);
    inRoomLayout->addWidget(m_nextUpLabel);
    inRoomLayout->addLayout(roomActions);
    m_statusStack->addWidget(inRoomCard);

    contentLayout->addWidget(m_statusStack);

    // ---- Transport Mode Segmented Tabs + Controls Card ----
    auto* ctrlCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_content);
    auto* ctrlLayout = new QVBoxLayout(ctrlCard);
    ctrlLayout->setContentsMargins(20, 18, 20, 18);
    ctrlLayout->setSpacing(12);

    m_modeTabs = new ArrisSegmentedTabs(
        {QStringLiteral("中继"), QStringLiteral("局域网")},
        m_theme, 0, ctrlCard);
    connect(m_modeTabs, &ArrisSegmentedTabs::currentChanged, this, [this](int idx) {
        m_transportMode = (idx == 1) ? TogetherTransportMode::Lan : TogetherTransportMode::Relay;
        updateModeUi();
    });
    ctrlLayout->addWidget(m_modeTabs);

    // Prominent monospace room input on top + compact nickname below (matches mobile flow)
    auto* roomCol = new QVBoxLayout();
    roomCol->setSpacing(4);
    m_roomLabel = new QLabel(QStringLiteral("房间码"), ctrlCard);
    m_roomIdEdit = new QLineEdit(ctrlCard);
    m_roomIdEdit->setPlaceholderText(QStringLiteral("输入房间码"));
    m_roomIdEdit->setMinimumHeight(44);
    QFont inputMono = makeSafeMonoFont(16, false);
    m_roomIdEdit->setFont(inputMono);
    connect(m_roomIdEdit, &QLineEdit::textChanged, this, [this](const QString&) {
        updateActionEmphasis();
    });
    roomCol->addWidget(m_roomLabel);
    roomCol->addWidget(m_roomIdEdit);
    ctrlLayout->addLayout(roomCol);

    auto* nickCol = new QVBoxLayout();
    nickCol->setSpacing(4);
    m_nickLabel = new QLabel(QStringLiteral("昵称"), ctrlCard);
    m_nicknameEdit = new QLineEdit(QStringLiteral("Arris 听众"), ctrlCard);
    m_nicknameEdit->setPlaceholderText(QStringLiteral("输入你的昵称"));
    m_nicknameEdit->setMinimumHeight(36);
    nickCol->addWidget(m_nickLabel);
    nickCol->addWidget(m_nicknameEdit);
    ctrlLayout->addLayout(nickCol);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    m_createBtn = new ArrisButton(QStringLiteral("创建房间"), m_theme, ArrisButton::Style::Primary, ctrlCard);
    connect(m_createBtn, &QPushButton::clicked, this, &TogetherPage::onCreateRoom);
    m_joinBtn = new ArrisButton(QStringLiteral("加入房间"), m_theme, ArrisButton::Style::Secondary, ctrlCard);
    connect(m_joinBtn, &QPushButton::clicked, this, &TogetherPage::onJoinRoom);
    btnRow->addWidget(m_createBtn, 1);
    btnRow->addWidget(m_joinBtn, 1);
    ctrlLayout->addLayout(btnRow);

    m_modeHintLabel = new QLabel(ctrlCard);
    m_modeHintLabel->setWordWrap(true);
    ctrlLayout->addWidget(m_modeHintLabel);

    m_statusMessage = new QLabel(ctrlCard);
    m_statusMessage->setWordWrap(true);
    m_statusMessage->setVisible(false);
    ctrlLayout->addWidget(m_statusMessage);

    contentLayout->addWidget(ctrlCard);

    // ---- Active Rooms Scanner (Relay mode only) ----
    m_roomsCard = new ArrisSurface(m_theme, AppShapes::Large, false, m_content);
    auto* roomsLayout = new QVBoxLayout(m_roomsCard);
    roomsLayout->setContentsMargins(20, 18, 20, 18);
    roomsLayout->setSpacing(12);

    auto* roomsHeader = new QHBoxLayout();
    m_roomsTitle = new QLabel(QStringLiteral("活跃房间"), m_roomsCard);
    m_roomsStatusLabel = new QLabel(QStringLiteral("点击扫描以查看当前中继上的房间"), m_roomsCard);
    m_scanBtn = new ArrisButton(QStringLiteral("扫描活跃房间"), m_theme, ArrisButton::Style::Secondary, m_roomsCard);
    connect(m_scanBtn, &QPushButton::clicked, this, &TogetherPage::onScanRooms);
    roomsHeader->addWidget(m_roomsTitle);
    roomsHeader->addSpacing(10);
    roomsHeader->addWidget(m_roomsStatusLabel, 1);
    roomsHeader->addWidget(m_scanBtn);
    roomsLayout->addLayout(roomsHeader);

    m_roomsListLayout = new QVBoxLayout();
    m_roomsListLayout->setSpacing(8);
    roomsLayout->addLayout(m_roomsListLayout);
    contentLayout->addWidget(m_roomsCard);

    // ---- Quiet Privacy Note ----
    m_privacyNoteLabel = new QLabel(QStringLiteral("各自播放，账号留在自己的设备上。"), m_content);
    m_privacyNoteLabel->setAlignment(Qt::AlignCenter);
    contentLayout->addWidget(m_privacyNoteLabel);

    // ---- Quiet Footer Links (default hidden advanced & diagnostics panels) ----
    auto* footerLinks = new QHBoxLayout();
    footerLinks->setContentsMargins(4, 0, 4, 0);
    footerLinks->setSpacing(16);
    footerLinks->addStretch();

    m_relayToggleBtn = new QPushButton(QStringLiteral("自定义中继服务器"), m_content);
    m_relayToggleBtn->setFlat(true);
    m_relayToggleBtn->setFocusPolicy(Qt::NoFocus);
    m_relayToggleBtn->setCursor(Qt::PointingHandCursor);

    m_diagToggleBtn = new QPushButton(QStringLiteral("连接诊断"), m_content);
    m_diagToggleBtn->setFlat(true);
    m_diagToggleBtn->setFocusPolicy(Qt::NoFocus);
    m_diagToggleBtn->setCursor(Qt::PointingHandCursor);

    footerLinks->addWidget(m_relayToggleBtn);
    footerLinks->addWidget(m_diagToggleBtn);
    footerLinks->addStretch();
    contentLayout->addLayout(footerLinks);

    // ---- Hidden-by-default Relay Settings Panel (Relay mode only) ----
    m_relayPanel = new ArrisSurface(m_theme, AppShapes::Large, false, m_content);
    m_relayPanel->setVisible(false);
    auto* relayLayout = new QVBoxLayout(m_relayPanel);
    relayLayout->setContentsMargins(20, 16, 20, 16);
    relayLayout->setSpacing(10);

    m_relayTitle = new QLabel(QStringLiteral("自定义中继服务器"), m_relayPanel);
    relayLayout->addWidget(m_relayTitle);

    auto* relayBodyLayout = new QHBoxLayout();
    relayBodyLayout->setContentsMargins(0, 0, 0, 0);
    relayBodyLayout->setSpacing(10);

    QString initialUrl = QString::fromLatin1(TogetherClient::kDefaultRelayBaseUrl);
    if (m_settingsStore && !m_settingsStore->settings().relayBaseUrl.trimmed().isEmpty()) {
        initialUrl = m_settingsStore->settings().relayBaseUrl;
    } else if (m_client && !m_client->relayBaseUrl().trimmed().isEmpty()) {
        initialUrl = m_client->relayBaseUrl();
    }

    m_relayUrlEdit = new QLineEdit(initialUrl, m_relayPanel);
    m_relayUrlEdit->setPlaceholderText(QString::fromLatin1(TogetherClient::kDefaultRelayBaseUrl));
    m_relayUrlEdit->setMinimumHeight(36);

    auto* saveRelayBtn = new ArrisButton(QStringLiteral("保存"), m_theme, ArrisButton::Style::Primary, m_relayPanel);
    connect(saveRelayBtn, &QPushButton::clicked, this, &TogetherPage::onSaveRelayUrl);

    auto* resetRelayBtn = new ArrisButton(QStringLiteral("恢复默认"), m_theme, ArrisButton::Style::Ghost, m_relayPanel);
    connect(resetRelayBtn, &QPushButton::clicked, this, &TogetherPage::onResetRelayUrl);

    relayBodyLayout->addWidget(m_relayUrlEdit, 1);
    relayBodyLayout->addWidget(saveRelayBtn);
    relayBodyLayout->addWidget(resetRelayBtn);
    relayLayout->addLayout(relayBodyLayout);
    contentLayout->addWidget(m_relayPanel);

    // ---- Hidden-by-default Diagnostics Panel ----
    m_diagPanel = new ArrisSurface(m_theme, AppShapes::Large, false, m_content);
    m_diagPanel->setVisible(false);
    auto* logLayout = new QVBoxLayout(m_diagPanel);
    logLayout->setContentsMargins(20, 16, 20, 16);
    logLayout->setSpacing(8);

    auto* logHeader = new QHBoxLayout();
    m_logTitle = new QLabel(QStringLiteral("连接诊断"), m_diagPanel);
    m_offsetDetailLabel = new QLabel(QStringLiteral("时钟偏移 0 ms"), m_diagPanel);
    m_logCountLabel = new QLabel(QStringLiteral("0 条记录"), m_diagPanel);
    auto* clearLogBtn = new ArrisButton(QStringLiteral("清空视图"), m_theme, ArrisButton::Style::Ghost, m_diagPanel);
    connect(clearLogBtn, &QPushButton::clicked, this, [this] {
        if (m_logView) m_logView->clear();
        if (m_logCountLabel) m_logCountLabel->setText(QStringLiteral("0 条记录"));
    });
    logHeader->addWidget(m_logTitle);
    logHeader->addSpacing(8);
    logHeader->addWidget(m_offsetDetailLabel);
    logHeader->addSpacing(8);
    logHeader->addWidget(m_logCountLabel, 1);
    logHeader->addWidget(clearLogBtn);
    logLayout->addLayout(logHeader);

    m_logView = new QPlainTextEdit(m_diagPanel);
    m_logView->setReadOnly(true);
    m_logView->setMinimumHeight(140);
    m_logView->setMaximumHeight(220);
    QFont logFont = makeSafeMonoFont(11, false);
    m_logView->setFont(logFont);
    logLayout->addWidget(m_logView);
    contentLayout->addWidget(m_diagPanel);

    connect(m_relayToggleBtn, &QPushButton::clicked, this, [this] {
        m_relayExpanded = !m_relayExpanded;
        if (m_relayPanel) {
            m_relayPanel->setVisible(m_relayExpanded && m_transportMode == TogetherTransportMode::Relay);
        }
    });
    connect(m_diagToggleBtn, &QPushButton::clicked, this, [this] {
        m_diagExpanded = !m_diagExpanded;
        if (m_diagPanel) m_diagPanel->setVisible(m_diagExpanded);
    });

    contentLayout->addStretch(1);
    m_scroll->setWidget(host);
    root->addWidget(m_scroll);
}

void TogetherPage::setBackVisible(bool visible) {
    if (m_backBtn) m_backBtn->setVisible(visible);
}

void TogetherPage::setNextUp(const QString& title) {
    m_nextUpTitle = title.trimmed();
    updateStatusCard();
}

void TogetherPage::setSessionFeedback(const QString& text) {
    m_sessionFeedback = text.trimmed();
    updateStatusCard();
}

void TogetherPage::updateModeUi() {
    const bool isLan = (m_transportMode == TogetherTransportMode::Lan);
    if (m_roomLabel) {
        m_roomLabel->setText(isLan ? QStringLiteral("主机地址") : QStringLiteral("房间码"));
    }
    if (m_roomIdEdit) {
        m_roomIdEdit->setPlaceholderText(isLan ? QStringLiteral("主机 IP:端口") : QStringLiteral("输入房间码"));
    }
    if (m_modeHintLabel) {
        m_modeHintLabel->setText(isLan
            ? QStringLiteral("连接同一个 Wi-Fi 或热点，直接同步播放。")
            : QStringLiteral("不同网络也能听，双方需使用同一个中继。"));
    }
    if (m_roomsCard) m_roomsCard->setVisible(!isLan);
    if (m_relayToggleBtn) m_relayToggleBtn->setVisible(!isLan);
    if (m_relayPanel) m_relayPanel->setVisible(!isLan && m_relayExpanded);
}

void TogetherPage::updateActionEmphasis() {
    const bool hasInput = m_roomIdEdit && !m_roomIdEdit->text().trimmed().isEmpty();
    if (m_createBtn) {
        m_createBtn->setButtonStyle(hasInput ? ArrisButton::Style::Secondary : ArrisButton::Style::Primary);
    }
    if (m_joinBtn) {
        m_joinBtn->setButtonStyle(hasInput ? ArrisButton::Style::Primary : ArrisButton::Style::Secondary);
    }
}

void TogetherPage::updateThemeStyles() {
    if (!m_theme) return;
    const auto& p = m_theme->palette();

    if (m_scroll) m_scroll->setStyleSheet(transparentScrollStyle(m_theme));
    if (m_inviteBars) m_inviteBars->setColor(p.accentInk);
    if (m_statusBars) m_statusBars->setColor(p.accentInk);

    if (m_inviteTitle) {
        m_inviteTitle->setStyleSheet(
            QStringLiteral("font-size: 16px; font-weight: 700; color: %1; background: transparent;")
                .arg(p.onSurface.name()));
    }
    if (m_inviteSub) {
        m_inviteSub->setStyleSheet(
            QStringLiteral("font-size: 13px; color: %1; background: transparent;")
                .arg(p.onSurfaceVariant.name()));
    }
    if (m_roomCodeLabel) {
        m_roomCodeLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(p.accentInk.name()));
    }
    if (m_syncStatusLabel) {
        const QString dotColor = p.isDark ? QStringLiteral("#4ADE80") : QStringLiteral("#15803D");
        m_syncStatusLabel->setStyleSheet(
            QStringLiteral("font-size: 12px; font-weight: 600; color: %1; background: transparent;")
                .arg(dotColor));
    }
    if (m_roleBadge) {
        m_roleBadge->setStyleSheet(
            QStringLiteral("background: %1; color: %2; font-size: 12px; font-weight: 700; "
                           "padding: 3px 10px; border-radius: 10px;")
                .arg(p.primary.name(), p.onPrimary.name()));
    }
    const QString softBadge = QStringLiteral(
        "background: %1; color: %2; font-size: 12px; font-weight: 600; "
        "padding: 3px 10px; border-radius: 10px;")
        .arg(p.surfaceContainerHighest.name(), p.onSurface.name());
    if (m_memberBadge) m_memberBadge->setStyleSheet(softBadge);
    if (m_sessionStatusLabel) {
        m_sessionStatusLabel->setStyleSheet(
            QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                .arg(p.onSurfaceVariant.name()));
    }
    if (m_nextUpLabel) {
        m_nextUpLabel->setStyleSheet(
            QStringLiteral("font-size: 12px; font-weight: 600; color: %1; background: transparent;")
                .arg(p.accentInk.name()));
    }

    if (m_nickLabel) m_nickLabel->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: %1; background: transparent;").arg(p.onSurface.name()));
    if (m_roomLabel) m_roomLabel->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: %1; background: transparent;").arg(p.onSurface.name()));
    if (m_roomsTitle) m_roomsTitle->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 700; color: %1; background: transparent;").arg(p.onSurface.name()));
    if (m_relayTitle) m_relayTitle->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;").arg(p.onSurface.name()));
    if (m_logTitle) m_logTitle->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;").arg(p.onSurface.name()));

    const QString editStyle = QStringLiteral(
        "QLineEdit { background: %1; color: %2; border: 1px solid %3; "
        "border-radius: 10px; padding: 6px 12px; }"
        "QLineEdit:focus { border: 1px solid %4; }")
        .arg(p.surfaceContainerLow.name(), p.onSurface.name(), p.outlineVariant.name(), p.accentInk.name());
    if (m_nicknameEdit) m_nicknameEdit->setStyleSheet(editStyle);
    if (m_roomIdEdit) m_roomIdEdit->setStyleSheet(editStyle);
    if (m_relayUrlEdit) m_relayUrlEdit->setStyleSheet(editStyle);

    const QString mutedStyle = QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                                   .arg(p.onSurfaceVariant.name());
    if (m_modeHintLabel) m_modeHintLabel->setStyleSheet(mutedStyle);
    if (m_statusMessage) m_statusMessage->setStyleSheet(mutedStyle);
    if (m_roomsStatusLabel) m_roomsStatusLabel->setStyleSheet(mutedStyle);
    if (m_offsetDetailLabel) m_offsetDetailLabel->setStyleSheet(mutedStyle);
    if (m_logCountLabel) m_logCountLabel->setStyleSheet(mutedStyle);
    if (m_privacyNoteLabel) {
        m_privacyNoteLabel->setStyleSheet(
            QStringLiteral("font-size: 11px; color: %1; background: transparent;")
                .arg(ThemeManager::withAlpha(p.onSurfaceVariant, 0.72).name(QColor::HexArgb)));
    }

    const QString quietLinkStyle = QStringLiteral(
        "QPushButton { border: none; background: transparent; font-size: 12px; "
        "color: %1; padding: 4px 6px; }"
        "QPushButton:hover { color: %2; text-decoration: underline; }")
        .arg(ThemeManager::withAlpha(p.onSurfaceVariant, 0.78).name(QColor::HexArgb), p.onSurface.name());
    if (m_relayToggleBtn) m_relayToggleBtn->setStyleSheet(quietLinkStyle);
    if (m_diagToggleBtn) m_diagToggleBtn->setStyleSheet(quietLinkStyle);
    if (m_logView) {
        m_logView->setStyleSheet(
            QStringLiteral("QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; "
                           "border-radius: 10px; padding: 8px; }")
                .arg(p.surfaceContainerLowest.name(), p.onSurfaceVariant.name(), p.outlineVariant.name()));
    }
}

void TogetherPage::refresh() {
    if (m_client && m_client->isInRoom()) {
        m_transportMode = m_client->transportMode();
        if (m_modeTabs) {
            m_modeTabs->setCurrentIndex(m_transportMode == TogetherTransportMode::Lan ? 1 : 0, false);
        }
    }
    updateModeUi();
    updateActionEmphasis();
    updateStatusCard();
    if (m_client && m_logView) {
        const auto lines = m_client->diagnosticsLog();
        m_logView->setPlainText(lines.join(QLatin1Char('\n')));
        if (m_logCountLabel) {
            m_logCountLabel->setText(QStringLiteral("%1 条记录").arg(lines.size()));
        }
    }
}

void TogetherPage::onJoinFailed(const QString& reason) {
    m_joining = false;
    if (m_createBtn) m_createBtn->setEnabled(true);
    if (m_joinBtn) m_joinBtn->setEnabled(true);
    if (m_statusMessage) {
        const QString msg = reason.trimmed().isEmpty()
            ? QStringLiteral("连接失败或已超时")
            : reason.trimmed();
        m_statusMessage->setText(QStringLiteral("加入失败：%1").arg(msg));
        m_statusMessage->setVisible(true);
    }
}

void TogetherPage::updateStatusCard() {
    const bool inRoom = m_client && m_client->isInRoom();
    if (m_statusStack) m_statusStack->setCurrentIndex(inRoom ? 1 : 0);

    if (inRoom && m_client) {
        const QString inv = m_client->invitation();
        if (m_joining) {
            m_joining = false;
            if (m_createBtn) m_createBtn->setEnabled(true);
            if (m_joinBtn) m_joinBtn->setEnabled(true);
            if (m_statusMessage) {
                m_statusMessage->setText(QStringLiteral("已加入房间：%1").arg(inv.isEmpty() ? m_client->roomId() : inv));
                m_statusMessage->setVisible(true);
            }
        }
        const bool isLan = (m_client->transportMode() == TogetherTransportMode::Lan);
        if (m_roleBadge) {
            m_roleBadge->setText(m_client->isHost()
                ? (isLan ? QStringLiteral("局域网房主") : QStringLiteral("房主"))
                : (isLan ? QStringLiteral("局域网成员") : QStringLiteral("成员")));
        }
        if (m_memberBadge) m_memberBadge->setText(QStringLiteral("%1 人在线").arg(m_client->memberCount()));
        if (m_syncStatusLabel) m_syncStatusLabel->setText(QStringLiteral("● 实时同步中"));
        if (m_offsetDetailLabel) {
            const int64_t off = m_client->clockOffsetMs();
            m_offsetDetailLabel->setText(m_client->hasClockOffset()
                ? QStringLiteral("时钟偏移 %1%2 ms").arg(off >= 0 ? QStringLiteral("+") : QString()).arg(off)
                : QStringLiteral("时钟校准中…"));
        }
        if (m_roomCodeLabel) {
            m_roomCodeLabel->setText(inv.isEmpty() ? m_client->roomId() : inv);
        }
        if (m_copyInviteBtn) {
            m_copyInviteBtn->setVisible(!inv.isEmpty());
        }
        const QString statusTxt = !m_sessionFeedback.isEmpty() ? m_sessionFeedback : m_client->statusText();
        if (m_sessionStatusLabel) {
            m_sessionStatusLabel->setText(statusTxt);
            m_sessionStatusLabel->setVisible(!statusTxt.isEmpty());
        }
        if (m_nextUpLabel) {
            if (!m_nextUpTitle.isEmpty()) {
                m_nextUpLabel->setText(QStringLiteral("下一首 · %1").arg(m_nextUpTitle));
                m_nextUpLabel->setVisible(true);
            } else {
                m_nextUpLabel->setVisible(false);
            }
        }
    } else if (m_joining) {
        onJoinFailed(m_lastWsError);
    }
}

void TogetherPage::onCreateRoom() {
    if (!m_client) {
        if (m_statusMessage) {
            m_statusMessage->setText(QStringLiteral("中继客户端未初始化"));
            m_statusMessage->setVisible(true);
        }
        return;
    }
    const QString nick = m_nicknameEdit ? m_nicknameEdit->text().trimmed() : QStringLiteral("Arris 听众");
    const QString effectiveNick = nick.isEmpty() ? QStringLiteral("Arris 听众") : nick;
    m_joining = false;

    if (m_transportMode == TogetherTransportMode::Lan) {
        const QString addr = m_client->createLanRoom(effectiveNick);
        if (addr.isEmpty()) {
            if (m_statusMessage) {
                m_statusMessage->setText(QStringLiteral("创建局域网房间失败，请检查网络或端口"));
                m_statusMessage->setVisible(true);
            }
        } else {
            if (m_roomIdEdit) m_roomIdEdit->setText(addr);
            if (m_statusMessage) {
                m_statusMessage->setText(QStringLiteral("局域网房间已创建：%1").arg(addr));
                m_statusMessage->setVisible(true);
            }
        }
        updateStatusCard();
        return;
    }

    if (m_statusMessage) {
        m_statusMessage->setText(QStringLiteral("正在创建房间…"));
        m_statusMessage->setVisible(true);
    }
    if (m_createBtn) m_createBtn->setEnabled(false);
    if (m_joinBtn) m_joinBtn->setEnabled(false);

    QPointer<TogetherPage> self(this);
    m_client->createRoom(effectiveNick, [self](bool ok, const QString& roomId, const QString& error) {
        if (!self) return;
        if (self->m_createBtn) self->m_createBtn->setEnabled(true);
        if (self->m_joinBtn) self->m_joinBtn->setEnabled(true);
        if (ok) {
            if (self->m_roomIdEdit) self->m_roomIdEdit->setText(roomId);
            if (self->m_statusMessage) {
                self->m_statusMessage->setText(QStringLiteral("房间已创建：%1").arg(roomId));
                self->m_statusMessage->setVisible(true);
            }
        } else {
            if (self->m_statusMessage) {
                self->m_statusMessage->setText(QStringLiteral("创建失败：%1").arg(error));
                self->m_statusMessage->setVisible(true);
            }
        }
        self->updateStatusCard();
    });
}

void TogetherPage::onJoinRoom() {
    if (!m_client) {
        if (m_statusMessage) {
            m_statusMessage->setText(QStringLiteral("中继客户端未初始化"));
            m_statusMessage->setVisible(true);
        }
        return;
    }
    const QString roomId = m_roomIdEdit ? m_roomIdEdit->text().trimmed() : QString{};
    if (roomId.isEmpty()) {
        if (m_statusMessage) {
            m_statusMessage->setText(m_transportMode == TogetherTransportMode::Lan
                ? QStringLiteral("请先输入主机 IP:端口")
                : QStringLiteral("请先输入房间码"));
            m_statusMessage->setVisible(true);
        }
        return;
    }
    const QString nick = m_nicknameEdit ? m_nicknameEdit->text().trimmed() : QStringLiteral("Arris 听众");
    const QString effectiveNick = nick.isEmpty() ? QStringLiteral("Arris 听众") : nick;

    if (m_transportMode == TogetherTransportMode::Lan) {
        m_joining = true;
        m_lastWsError.clear();
        if (m_statusMessage) {
            m_statusMessage->setText(QStringLiteral("正在连接局域网主机 %1…").arg(roomId));
            m_statusMessage->setVisible(true);
        }
        if (!m_client->joinLanRoom(roomId, effectiveNick)) {
            onJoinFailed(QStringLiteral("地址格式应为 IP:端口"));
        }
        return;
    }

    m_joining = true;
    m_lastWsError.clear();
    if (m_createBtn) m_createBtn->setEnabled(false);
    if (m_joinBtn) m_joinBtn->setEnabled(false);
    if (m_statusMessage) {
        m_statusMessage->setText(QStringLiteral("正在加入房间 %1…").arg(roomId));
        m_statusMessage->setVisible(true);
    }
    m_client->joinRoom(roomId, effectiveNick);
}

void TogetherPage::onCopyInvite() {
    if (!m_client || !m_client->isInRoom()) return;
    const QString inv = m_client->invitation();
    if (inv.isEmpty()) return;
    if (auto* cb = QApplication::clipboard()) {
        cb->setText(inv);
    }
    if (m_statusMessage) {
        m_statusMessage->setText(QStringLiteral("已复制邀请信息：%1").arg(inv));
        m_statusMessage->setVisible(true);
    }
}

void TogetherPage::onLeaveRoom() {
    m_joining = false;
    m_nextUpTitle.clear();
    m_sessionFeedback.clear();
    if (m_createBtn) m_createBtn->setEnabled(true);
    if (m_joinBtn) m_joinBtn->setEnabled(true);
    if (!m_client) return;
    m_client->leaveRoom();
    if (m_statusMessage) {
        m_statusMessage->setText(QStringLiteral("已离开房间"));
        m_statusMessage->setVisible(true);
    }
    updateStatusCard();
}

void TogetherPage::onScanRooms() {
    if (!m_client) {
        if (m_roomsStatusLabel) m_roomsStatusLabel->setText(QStringLiteral("中继客户端未初始化"));
        return;
    }
    if (m_scanBtn) m_scanBtn->setEnabled(false);
    if (m_roomsStatusLabel) m_roomsStatusLabel->setText(QStringLiteral("正在扫描…"));

    QPointer<TogetherPage> self(this);
    m_client->scanRooms([self](const std::vector<TogetherRoomInfo>& rooms, const QString& error) {
        if (!self) return;
        if (self->m_scanBtn) self->m_scanBtn->setEnabled(true);
        if (!error.isEmpty()) {
            if (self->m_roomsStatusLabel) self->m_roomsStatusLabel->setText(QStringLiteral("扫描失败：%1").arg(error));
            self->m_hasScannedRooms = true;
            self->m_cachedRooms.clear();
            self->rebuildActiveRooms({});
            return;
        }
        if (self->m_roomsStatusLabel) {
            self->m_roomsStatusLabel->setText(QStringLiteral("发现 %1 个活跃房间").arg(rooms.size()));
        }
        self->m_hasScannedRooms = true;
        self->m_cachedRooms = rooms;
        self->rebuildActiveRooms(rooms);
    });
}

void TogetherPage::clearLayout(QLayout* layout) {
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

void TogetherPage::rebuildActiveRooms(const std::vector<TogetherRoomInfo>& rooms) {
    clearLayout(m_roomsListLayout);
    const auto palette = m_theme ? m_theme->palette() : ArrisPalette{};

    if (rooms.empty()) {
        auto* empty = new QLabel(QStringLiteral("当前没有发现活跃房间，可以直接创建一个。"), m_content);
        empty->setStyleSheet(QStringLiteral("font-size: 13px; color: %1; padding: 8px 2px; background: transparent;").arg(palette.onSurfaceVariant.name()));
        m_roomsListLayout->addWidget(empty);
        return;
    }

    for (const auto& rm : rooms) {
        auto* row = new ActiveRoomRow(
            m_theme,
            [this, roomId = rm.roomId] {
                m_transportMode = TogetherTransportMode::Relay;
                if (m_modeTabs) m_modeTabs->setCurrentIndex(0, false);
                updateModeUi();
                if (m_roomIdEdit) m_roomIdEdit->setText(roomId);
                onJoinRoom();
            },
            m_content);
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(14, 12, 14, 12);
        hl->setSpacing(14);

        auto* code = new QLabel(rm.roomId, row);
        QFont mono = makeSafeMonoFont(14, true);
        code->setFont(mono);
        code->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(palette.accentInk.name()));

        auto* info = new QVBoxLayout();
        info->setSpacing(2);
        const QString titleText = rm.title.isEmpty() ? QStringLiteral("等待房主点歌") : rm.title;
        auto* title = new ElidedRoomLabel(titleText, row);
        title->setToolTip(titleText);
        title->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;").arg(palette.onSurface.name()));
        const QString subText = QStringLiteral("房主：%1  ·  %2 人在线").arg(rm.host, QString::number(rm.members));
        auto* sub = new ElidedRoomLabel(subText, row);
        sub->setToolTip(subText);
        sub->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; background: transparent;").arg(palette.onSurfaceVariant.name()));
        info->addWidget(title);
        info->addWidget(sub);

        auto* joinHint = new QLabel(QStringLiteral("点击加入 ›"), row);
        joinHint->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; color: %1; background: transparent;").arg(palette.accentInk.name()));

        hl->addWidget(code);
        hl->addLayout(info, 1);
        hl->addWidget(joinHint);

        m_roomsListLayout->addWidget(row);
    }
}

void TogetherPage::onSaveRelayUrl() {
    if (!m_relayUrlEdit) return;
    const QString normalized = TogetherClient::normalizeBaseUrl(m_relayUrlEdit->text());
    m_relayUrlEdit->setText(normalized);
    if (m_client) m_client->setRelayBaseUrl(normalized);
    if (m_settingsStore) {
        m_settingsStore->update([normalized](AppSettings& s) { s.relayBaseUrl = normalized; });
    }
    emit relayUrlChanged(normalized);
    if (m_statusMessage) {
        m_statusMessage->setText(QStringLiteral("已保存中继地址：%1").arg(normalized));
        m_statusMessage->setVisible(true);
    }
}

void TogetherPage::onResetRelayUrl() {
    const QString defUrl = QString::fromLatin1(TogetherClient::kDefaultRelayBaseUrl);
    if (m_relayUrlEdit) m_relayUrlEdit->setText(defUrl);
    if (m_client) m_client->setRelayBaseUrl(defUrl);
    if (m_settingsStore) {
        m_settingsStore->update([defUrl](AppSettings& s) { s.relayBaseUrl = defUrl; });
    }
    emit relayUrlChanged(defUrl);
    if (m_statusMessage) {
        m_statusMessage->setText(QStringLiteral("已恢复默认中继地址"));
        m_statusMessage->setVisible(true);
    }
}

} // namespace arris
