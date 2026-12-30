#ifndef APPCONTROLLER_H
#define APPCONTROLLER_H

#include <QJsonObject>
#include <QObject>
#include <memory>

#include "core/apiclient.h"
#include "core/chatcontroller.h"
#include "core/contactrepository.h"
#include "core/localdb.h"
#include "core/tcpclient.h"
#include "core/thememanager.h"
#include "models/messagelistmodel.h"
#include "models/sessionlistmodel.h"

class AuthWindow;
class MainWindow;

// 栈上生命周期根：完全取代有静态析构顺序风险的 QObjectSingleton
class AppController : public QObject
{
    Q_OBJECT
public:
    explicit AppController(QObject *parent = nullptr);
    ~AppController() override;

    void start();

private slots:
    void onAuthenticated(int uid, const QString &username, const QJsonObject &chatUserObj);
    void onLogoutRequested(const QString &notice);

private:
    void loadConfig();

    ThemeManager m_theme;
    LocalDb m_db;
    ApiClient m_api;
    TcpClient m_tcp;
    ContactRepository m_contacts;
    SessionListModel m_sessionModel;
    MessageListModel m_messageModel;
    ChatController m_chatController;

    std::unique_ptr<AuthWindow> m_authWindow;
    std::unique_ptr<MainWindow> m_mainWindow;
    bool m_loggedIn = false;
};

#endif // APPCONTROLLER_H
