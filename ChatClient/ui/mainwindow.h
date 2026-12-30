#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QButtonGroup>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>

#include "global.h"

class ApiClient;
class ChatController;
class ChatPane;
class ContactProfilePage;
class ContactRepository;
class FriendRequestsPage;
class InlineBanner;
class MessageListModel;
class SessionFilterProxyModel;
class SessionItemDelegate;
class SessionListModel;
class SidebarButton;
class TcpClient;
class ThemeManager;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    MainWindow(ApiClient *api, TcpClient *tcp, ContactRepository *contacts,
               ChatController *chatController, SessionListModel *sessionModel,
               MessageListModel *messageModel, ThemeManager *theme,
               QWidget *parent = nullptr);

    void onSessionActivated();

signals:
    void sigLogoutRequested(const QString &notice = QString());

private slots:
    void onNavModeChanged(int mode);
    void onSessionClicked(const QModelIndex &proxyIndex);
    void onSessionContextMenu(const QPoint &pos);
    void onContactListItemClicked(QListWidgetItem *item);
    void onAddFriendClicked();
    void onTcpStateChanged(TcpState state, int attempt);
    void showAccountMenu();

private:
    QWidget *buildNavRail();
    QWidget *buildMiddlePane();
    QWidget *buildRightWorkspace();
    QWidget *buildEmptyStatePage();
    void rebuildContactsList();
    void refreshSelfAvatar();
    void openChatWithPeer(int peerUid);

    ApiClient *m_api = nullptr;
    TcpClient *m_tcp = nullptr;
    ContactRepository *m_contacts = nullptr;
    ChatController *m_chatController = nullptr;
    SessionListModel *m_sessionModel = nullptr;
    SessionFilterProxyModel *m_sessionProxy = nullptr;
    SessionItemDelegate *m_sessionDelegate = nullptr;
    MessageListModel *m_messageModel = nullptr;
    ThemeManager *m_theme = nullptr;

    // 左栏 NavRail
    QPushButton *m_selfAvatarBtn = nullptr;
    SidebarButton *m_navChatBtn = nullptr;
    SidebarButton *m_navContactsBtn = nullptr;
    QPushButton *m_navAddFriendBtn = nullptr;
    QPushButton *m_navThemeBtn = nullptr;
    QPushButton *m_navSettingsBtn = nullptr;
    QButtonGroup *m_navGroup = nullptr;

    // 中栏 MiddlePane
    QLineEdit *m_searchEdit = nullptr;
    InlineBanner *m_connBanner = nullptr;
    QStackedWidget *m_middleStack = nullptr;
    QListView *m_sessionListView = nullptr;
    QListWidget *m_contactsListWidget = nullptr;

    // 右栏 RightWorkspace
    QStackedWidget *m_rightStack = nullptr;
    QWidget *m_emptyPage = nullptr;
    ChatPane *m_chatPane = nullptr;
    FriendRequestsPage *m_requestsPage = nullptr;
    ContactProfilePage *m_profilePage = nullptr;
};

#endif // MAINWINDOW_H
