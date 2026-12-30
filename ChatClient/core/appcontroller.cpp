#include "appcontroller.h"

#include "ui/authwindow.h"
#include "ui/mainwindow.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

AppController::AppController(QObject *parent)
    : QObject(parent)
    , m_theme(this)
    , m_db(this)
    , m_api(this)
    , m_tcp(&m_api, this)
    , m_contacts(this)
    , m_sessionModel(&m_contacts, this)
    , m_messageModel(this)
    , m_chatController(&m_db, &m_api, &m_tcp, &m_contacts,
                       &m_sessionModel, &m_messageModel, this)
{
    loadConfig();
    m_theme.loadSavedTheme();

    // JWT 刷新失败（refresh_token 失效）时自动安全退回登录窗
    connect(&m_api, &ApiClient::sigAuthExpired, this, [this](const QString &reason) {
        if (m_loggedIn) {
            onLogoutRequested(reason);
        }
    });

    // 重连成功（第二次及以后收到 1006）自动补拉离线消息
    connect(&m_tcp, &TcpClient::sigLoginSucceeded, this, [this](const QJsonObject &userObj) {
        if (!m_loggedIn) return;
        FriendUser self = m_contacts.selfUser();
        if (userObj.contains(QStringLiteral("name"))) self.name = userObj.value(QStringLiteral("name")).toString();
        if (userObj.contains(QStringLiteral("nick"))) self.nick = userObj.value(QStringLiteral("nick")).toString();
        if (userObj.contains(QStringLiteral("email"))) self.email = userObj.value(QStringLiteral("email")).toString();
        if (userObj.contains(QStringLiteral("desc"))) self.desc = userObj.value(QStringLiteral("desc")).toString();
        m_contacts.setSelfUser(self);
        m_chatController.startOfflineSync();
    });
}

AppController::~AppController()
{
    m_tcp.disconnectManual();
    m_chatController.reset();
    m_mainWindow.reset();
    m_authWindow.reset();
}

void AppController::loadConfig()
{
    const QString appPath = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appPath).filePath(QStringLiteral("config.ini")),
        QDir::current().filePath(QStringLiteral("config.ini")),
        QDir(appPath).filePath(QStringLiteral("../config.ini")),
        QDir(appPath).filePath(QStringLiteral("../../config.ini"))
    };

    QString configPath = candidates.first();
    for (const QString &cand : candidates) {
        if (QFileInfo::exists(cand)) {
            configPath = QFileInfo(cand).canonicalFilePath();
            break;
        }
    }

    QSettings settings(configPath, QSettings::IniFormat);
    const QString host = settings.value(QStringLiteral("GateServer/host"), QStringLiteral("127.0.0.1")).toString();
    const QString port = settings.value(QStringLiteral("GateServer/port"), QStringLiteral("8080")).toString();
    const QString baseUrl = QStringLiteral("http://%1:%2").arg(host, port);
    m_api.setBaseUrl(baseUrl);

    qDebug() << "[AppController] config=" << configPath << "gate=" << baseUrl;
}

void AppController::start()
{
    if (!m_authWindow) {
        m_authWindow = std::make_unique<AuthWindow>(&m_api, &m_tcp);
        connect(m_authWindow.get(), &AuthWindow::sigAuthenticated,
                this, &AppController::onAuthenticated);
    }
    m_authWindow->resetToLoginPage();
    m_authWindow->show();
}

void AppController::onAuthenticated(int uid, const QString &username, const QJsonObject &chatUserObj)
{
    m_loggedIn = true;

    FriendUser self;
    self.uid = uid;
    self.name = chatUserObj.value(QStringLiteral("name")).toString(username);
    self.nick = chatUserObj.value(QStringLiteral("nick")).toString();
    self.email = chatUserObj.value(QStringLiteral("email")).toString();
    self.desc = chatUserObj.value(QStringLiteral("desc")).toString();
    self.icon = chatUserObj.value(QStringLiteral("icon")).toString();
    self.sex = chatUserObj.value(QStringLiteral("sex")).toInt();

    m_chatController.initForUser(uid);
    m_contacts.setSelfUser(self);

    if (m_authWindow) {
        m_authWindow->hide();
    }

    if (!m_mainWindow) {
        m_mainWindow = std::make_unique<MainWindow>(
            &m_api, &m_tcp, &m_contacts, &m_chatController,
            &m_sessionModel, &m_messageModel, &m_theme);
        connect(m_mainWindow.get(), &MainWindow::sigLogoutRequested,
                this, &AppController::onLogoutRequested);
    }

    m_mainWindow->onSessionActivated();
    m_mainWindow->show();
    m_mainWindow->raise();
    m_mainWindow->activateWindow();

    // 登录后立刻并行拉取好友列表、好友申请与离线消息分页
    m_chatController.refreshContactsAndRequests();
    m_chatController.startOfflineSync();
}

void AppController::onLogoutRequested(const QString &notice)
{
    m_loggedIn = false;
    m_tcp.disconnectManual();
    m_api.logout();
    m_chatController.reset();

    if (m_mainWindow) {
        m_mainWindow->hide();
    }
    if (!m_authWindow) {
        m_authWindow = std::make_unique<AuthWindow>(&m_api, &m_tcp);
        connect(m_authWindow.get(), &AuthWindow::sigAuthenticated,
                this, &AppController::onAuthenticated);
    }
    m_authWindow->resetToLoginPage(notice);
    m_authWindow->show();
    m_authWindow->raise();
    m_authWindow->activateWindow();
}
