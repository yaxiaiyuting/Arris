#pragma once

#include "core/SettingsStore.hpp"
#include "providers/TogetherClient.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisWidgets.hpp"

#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <vector>

namespace arris {

class TogetherPage : public QWidget {
    Q_OBJECT
public:
    explicit TogetherPage(ThemeManager* theme,
                          TogetherClient* client = nullptr,
                          SettingsStore* settingsStore = nullptr,
                          QWidget* parent = nullptr);

    void setBackVisible(bool visible);
    void setNextUp(const QString& title);
    void setSessionFeedback(const QString& text);
    void refresh();
    void onJoinFailed(const QString& reason);

signals:
    void backRequested();
    void relayUrlChanged(const QString& url);

private:
    void buildUi();
    void updateThemeStyles();
    void updateStatusCard();
    void updateModeUi();
    void updateActionEmphasis();
    void onCreateRoom();
    void onJoinRoom();
    void onCopyInvite();
    void onLeaveRoom();
    void onScanRooms();
    void onSaveRelayUrl();
    void onResetRelayUrl();
    void rebuildActiveRooms(const std::vector<TogetherRoomInfo>& rooms);
    static void clearLayout(QLayout* layout);

    ThemeManager* m_theme = nullptr;
    TogetherClient* m_client = nullptr;
    SettingsStore* m_settingsStore = nullptr;
    TogetherTransportMode m_transportMode = TogetherTransportMode::Relay;
    bool m_relayExpanded = false;
    bool m_diagExpanded = false;
    bool m_joining = false;
    bool m_hasScannedRooms = false;
    QString m_lastWsError;
    QString m_nextUpTitle;
    QString m_sessionFeedback;
    std::vector<TogetherRoomInfo> m_cachedRooms;

    QScrollArea* m_scroll = nullptr;
    QWidget* m_content = nullptr;
    ArrisBackButton* m_backBtn = nullptr;
    ArrisMasthead* m_masthead = nullptr;

    QStackedWidget* m_statusStack = nullptr;
    ArrisSoundBarsWidget* m_inviteBars = nullptr;
    QLabel* m_inviteTitle = nullptr;
    QLabel* m_inviteSub = nullptr;
    ArrisSoundBarsWidget* m_statusBars = nullptr;
    QLabel* m_roleBadge = nullptr;
    QLabel* m_memberBadge = nullptr;
    QLabel* m_syncStatusLabel = nullptr;
    QLabel* m_offsetDetailLabel = nullptr;
    QLabel* m_roomCodeLabel = nullptr;
    QLabel* m_sessionStatusLabel = nullptr;
    QLabel* m_nextUpLabel = nullptr;
    ArrisButton* m_copyInviteBtn = nullptr;
    ArrisButton* m_leaveBtn = nullptr;

    ArrisSegmentedTabs* m_modeTabs = nullptr;
    QLabel* m_roomLabel = nullptr;
    QLineEdit* m_roomIdEdit = nullptr;
    QLabel* m_nickLabel = nullptr;
    QLineEdit* m_nicknameEdit = nullptr;
    ArrisButton* m_createBtn = nullptr;
    ArrisButton* m_joinBtn = nullptr;
    QLabel* m_modeHintLabel = nullptr;
    QLabel* m_statusMessage = nullptr;

    QWidget* m_roomsCard = nullptr;
    QLabel* m_roomsTitle = nullptr;
    ArrisButton* m_scanBtn = nullptr;
    QLabel* m_roomsStatusLabel = nullptr;
    QVBoxLayout* m_roomsListLayout = nullptr;

    QLabel* m_privacyNoteLabel = nullptr;

    QPushButton* m_relayToggleBtn = nullptr;
    QWidget* m_relayPanel = nullptr;
    QLabel* m_relayTitle = nullptr;
    QLineEdit* m_relayUrlEdit = nullptr;

    QPushButton* m_diagToggleBtn = nullptr;
    QWidget* m_diagPanel = nullptr;
    QLabel* m_logTitle = nullptr;
    QLabel* m_logCountLabel = nullptr;
    QPlainTextEdit* m_logView = nullptr;
};

} // namespace arris
