#ifndef AUTHWINDOW_H
#define AUTHWINDOW_H

#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>

#include "global.h"

class ApiClient;
class InlineBanner;
class TcpClient;
class TimerBtn;

class AuthWindow : public QWidget
{
    Q_OBJECT
public:
    explicit AuthWindow(ApiClient *api, TcpClient *tcp, QWidget *parent = nullptr);

    void resetToLoginPage(const QString &bannerNotice = QString());

signals:
    void sigAuthenticated(int uid, const QString &username, const QJsonObject &chatUserObj);

private slots:
    void onLoginSubmit();
    void onRegisterSubmit();
    void onRegisterGetCode();
    void onResetSubmit();
    void onResetGetCode();

    void onTcpLoginSucceeded(const QJsonObject &userObj);
    void onTcpLoginFailed(int errorCode, const QString &message);

private:
    QWidget *buildLoginPage();
    QWidget *buildRegisterPage();
    QWidget *buildResetPage();
    QWidget *makePasswordField(QLineEdit *&editOut, const QString &placeholder);
    void switchPage(int index);
    void setLoginBusy(bool busy);

    static bool isValidEmail(const QString &email);
    static QString validatePasswordStrength(const QString &pwd);

    ApiClient *m_api = nullptr;
    TcpClient *m_tcp = nullptr;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_serverLabel = nullptr;
    InlineBanner *m_banner = nullptr;
    QStackedWidget *m_stack = nullptr;

    // Login page
    QLineEdit *m_loginUserEdit = nullptr;
    QLineEdit *m_loginPassEdit = nullptr;
    QPushButton *m_loginBtn = nullptr;

    // Register page
    QLineEdit *m_regUserEdit = nullptr;
    QLineEdit *m_regEmailEdit = nullptr;
    QLineEdit *m_regCodeEdit = nullptr;
    QLineEdit *m_regPassEdit = nullptr;
    QLineEdit *m_regConfirmEdit = nullptr;
    TimerBtn *m_regCodeBtn = nullptr;
    QPushButton *m_regSubmitBtn = nullptr;

    // Reset password page
    QLineEdit *m_resetEmailEdit = nullptr;
    QLineEdit *m_resetCodeEdit = nullptr;
    QLineEdit *m_resetPassEdit = nullptr;
    QLineEdit *m_resetConfirmEdit = nullptr;
    TimerBtn *m_resetCodeBtn = nullptr;
    QPushButton *m_resetSubmitBtn = nullptr;

    bool m_authInProgress = false;
    int m_pendingUid = 0;
    QString m_pendingUsername;
};

#endif // AUTHWINDOW_H
