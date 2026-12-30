#include "authwindow.h"

#include "core/apiclient.h"
#include "core/tcpclient.h"
#include "widgets/inlinebanner.h"
#include "widgets/timerbtn.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QToolButton>
#include <QVBoxLayout>

AuthWindow::AuthWindow(ApiClient *api, TcpClient *tcp, QWidget *parent)
    : QWidget(parent)
    , m_api(api)
    , m_tcp(tcp)
{
    setObjectName(QStringLiteral("AuthWindow"));
    setWindowTitle(QStringLiteral("IM 桌面客户端 - 登录"));
    setMinimumSize(410, 560);
    resize(410, 560);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(20, 20, 20, 20);
    outer->setSpacing(0);

    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("AuthCard"));
    auto *cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(24, 24, 24, 20);
    cardLay->setSpacing(12);

    // 品牌标识与主标题
    auto *brandRow = new QHBoxLayout();
    brandRow->setSpacing(10);
    auto *logo = new QLabel(QStringLiteral("IM"), card);
    logo->setFixedSize(36, 36);
    logo->setAlignment(Qt::AlignCenter);
    logo->setStyleSheet(QStringLiteral(
        "background-color: #2563EB; color: #FFFFFF; border-radius: 10px; font-weight: 700; font-size: 15px;"));

    auto *titleBox = new QVBoxLayout();
    titleBox->setContentsMargins(0, 0, 0, 0);
    titleBox->setSpacing(2);
    m_titleLabel = new QLabel(QStringLiteral("欢迎登录 IM 客户端"), card);
    m_titleLabel->setProperty("role", QStringLiteral("title"));
    m_serverLabel = new QLabel(
        QStringLiteral("网关：%1").arg(m_api ? m_api->baseUrl() : QStringLiteral("未配置")), card);
    m_serverLabel->setProperty("role", QStringLiteral("subtitle"));
    titleBox->addWidget(m_titleLabel);
    titleBox->addWidget(m_serverLabel);

    brandRow->addWidget(logo);
    brandRow->addLayout(titleBox, 1);
    cardLay->addLayout(brandRow);

    // 非阻塞内联提示横幅
    m_banner = new InlineBanner(card);
    cardLay->addWidget(m_banner);

    // 三页堆栈：0=登录, 1=注册, 2=重置密码
    m_stack = new QStackedWidget(card);
    m_stack->addWidget(buildLoginPage());
    m_stack->addWidget(buildRegisterPage());
    m_stack->addWidget(buildResetPage());
    cardLay->addWidget(m_stack, 1);

    outer->addWidget(card);

    if (m_tcp) {
        connect(m_tcp, &TcpClient::sigLoginSucceeded, this, &AuthWindow::onTcpLoginSucceeded);
        connect(m_tcp, &TcpClient::sigLoginFailed, this, &AuthWindow::onTcpLoginFailed);
    }
}

void AuthWindow::resetToLoginPage(const QString &bannerNotice)
{
    m_authInProgress = false;
    setLoginBusy(false);
    switchPage(0);
    m_loginPassEdit->clear();
    if (!bannerNotice.isEmpty()) {
        m_banner->showMessage(bannerNotice, InlineBanner::Severity::Warning);
    } else {
        m_banner->clear();
    }
}

QWidget *AuthWindow::makePasswordField(QLineEdit *&editOut, const QString &placeholder)
{
    auto *container = new QWidget(this);
    auto *lay = new QHBoxLayout(container);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);

    editOut = new QLineEdit(container);
    editOut->setPlaceholderText(placeholder);
    editOut->setEchoMode(QLineEdit::Password);
    editOut->setFixedHeight(38);

    auto *eyeBtn = new QToolButton(container);
    eyeBtn->setProperty("role", QStringLiteral("iconBtn"));
    eyeBtn->setCheckable(true);
    eyeBtn->setFixedSize(36, 36);
    eyeBtn->setCursor(Qt::PointingHandCursor);
    eyeBtn->setIcon(QIcon(QStringLiteral(":/icons/eye_off.svg")));
    eyeBtn->setIconSize(QSize(18, 18));
    eyeBtn->setToolTip(QStringLiteral("显示/隐藏密码"));

    // 修复旧版图标反转 Bug：checked=true 为明文，显示睁眼 eye.svg；false 为密文，显示闭眼 eye_off.svg
    connect(eyeBtn, &QToolButton::toggled, this, [editOut, eyeBtn](bool visible) {
        editOut->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
        eyeBtn->setIcon(QIcon(visible ? QStringLiteral(":/icons/eye.svg")
                                      : QStringLiteral(":/icons/eye_off.svg")));
    });

    lay->addWidget(editOut, 1);
    lay->addWidget(eyeBtn);
    return container;
}

QWidget *AuthWindow::buildLoginPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 8, 0, 0);
    lay->setSpacing(10);

    auto *userLbl = new QLabel(QStringLiteral("邮箱或用户名"), page);
    userLbl->setProperty("role", QStringLiteral("fieldLabel"));
    m_loginUserEdit = new QLineEdit(page);
    m_loginUserEdit->setPlaceholderText(QStringLiteral("请输入邮箱或用户名"));
    m_loginUserEdit->setFixedHeight(38);

    auto *passHeader = new QHBoxLayout();
    passHeader->setContentsMargins(0, 0, 0, 0);
    auto *passLbl = new QLabel(QStringLiteral("密码"), page);
    passLbl->setProperty("role", QStringLiteral("fieldLabel"));
    auto *forgotBtn = new QPushButton(QStringLiteral("忘记密码？"), page);
    forgotBtn->setProperty("role", QStringLiteral("link"));
    forgotBtn->setCursor(Qt::PointingHandCursor);
    connect(forgotBtn, &QPushButton::clicked, this, [this]() { switchPage(2); });
    passHeader->addWidget(passLbl);
    passHeader->addStretch();
    passHeader->addWidget(forgotBtn);

    QWidget *passRow = makePasswordField(m_loginPassEdit, QStringLiteral("请输入密码（8-64 位）"));

    m_loginBtn = new QPushButton(QStringLiteral("登 录"), page);
    m_loginBtn->setProperty("role", QStringLiteral("primary"));
    m_loginBtn->setFixedHeight(40);
    m_loginBtn->setCursor(Qt::PointingHandCursor);
    connect(m_loginBtn, &QPushButton::clicked, this, &AuthWindow::onLoginSubmit);
    connect(m_loginUserEdit, &QLineEdit::returnPressed, this, &AuthWindow::onLoginSubmit);
    connect(m_loginPassEdit, &QLineEdit::returnPressed, this, &AuthWindow::onLoginSubmit);

    auto *footer = new QHBoxLayout();
    auto *hint = new QLabel(QStringLiteral("还没有账号？"), page);
    hint->setProperty("role", QStringLiteral("subtitle"));
    auto *toRegBtn = new QPushButton(QStringLiteral("立即注册"), page);
    toRegBtn->setProperty("role", QStringLiteral("link"));
    toRegBtn->setCursor(Qt::PointingHandCursor);
    connect(toRegBtn, &QPushButton::clicked, this, [this]() { switchPage(1); });
    footer->addStretch();
    footer->addWidget(hint);
    footer->addWidget(toRegBtn);
    footer->addStretch();

    lay->addWidget(userLbl);
    lay->addWidget(m_loginUserEdit);
    lay->addSpacing(4);
    lay->addLayout(passHeader);
    lay->addWidget(passRow);
    lay->addSpacing(12);
    lay->addWidget(m_loginBtn);
    lay->addStretch();
    lay->addLayout(footer);
    return page;
}

QWidget *AuthWindow::buildRegisterPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 4, 0, 0);
    lay->setSpacing(8);

    m_regUserEdit = new QLineEdit(page);
    m_regUserEdit->setPlaceholderText(QStringLiteral("用户名"));
    m_regUserEdit->setFixedHeight(36);

    m_regEmailEdit = new QLineEdit(page);
    m_regEmailEdit->setPlaceholderText(QStringLiteral("邮箱地址"));
    m_regEmailEdit->setFixedHeight(36);

    auto *codeRow = new QHBoxLayout();
    codeRow->setSpacing(6);
    m_regCodeEdit = new QLineEdit(page);
    m_regCodeEdit->setPlaceholderText(QStringLiteral("邮箱验证码"));
    m_regCodeEdit->setFixedHeight(36);
    m_regCodeBtn = new TimerBtn(QStringLiteral("获取验证码"), 60, page);
    m_regCodeBtn->setProperty("role", QStringLiteral("secondary"));
    m_regCodeBtn->setFixedHeight(36);
    m_regCodeBtn->setMinimumWidth(98);
    connect(m_regCodeBtn, &QPushButton::clicked, this, &AuthWindow::onRegisterGetCode);
    codeRow->addWidget(m_regCodeEdit, 1);
    codeRow->addWidget(m_regCodeBtn);

    QWidget *passRow = makePasswordField(m_regPassEdit, QStringLiteral("密码（8-64 位，含字母与数字）"));
    QWidget *confirmRow = makePasswordField(m_regConfirmEdit, QStringLiteral("再次输入密码"));

    m_regSubmitBtn = new QPushButton(QStringLiteral("创建账号"), page);
    m_regSubmitBtn->setProperty("role", QStringLiteral("primary"));
    m_regSubmitBtn->setFixedHeight(38);
    m_regSubmitBtn->setCursor(Qt::PointingHandCursor);
    connect(m_regSubmitBtn, &QPushButton::clicked, this, &AuthWindow::onRegisterSubmit);
    connect(m_regConfirmEdit, &QLineEdit::returnPressed, this, &AuthWindow::onRegisterSubmit);

    auto *backBtn = new QPushButton(QStringLiteral("返回登录"), page);
    backBtn->setProperty("role", QStringLiteral("link"));
    backBtn->setCursor(Qt::PointingHandCursor);
    connect(backBtn, &QPushButton::clicked, this, [this]() { switchPage(0); });

    lay->addWidget(m_regUserEdit);
    lay->addWidget(m_regEmailEdit);
    lay->addLayout(codeRow);
    lay->addWidget(passRow);
    lay->addWidget(confirmRow);
    lay->addSpacing(6);
    lay->addWidget(m_regSubmitBtn);
    lay->addWidget(backBtn, 0, Qt::AlignCenter);
    lay->addStretch();
    return page;
}

QWidget *AuthWindow::buildResetPage()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 4, 0, 0);
    lay->setSpacing(10);

    m_resetEmailEdit = new QLineEdit(page);
    m_resetEmailEdit->setPlaceholderText(QStringLiteral("注册邮箱地址"));
    m_resetEmailEdit->setFixedHeight(38);

    auto *codeRow = new QHBoxLayout();
    codeRow->setSpacing(6);
    m_resetCodeEdit = new QLineEdit(page);
    m_resetCodeEdit->setPlaceholderText(QStringLiteral("邮箱验证码"));
    m_resetCodeEdit->setFixedHeight(38);
    m_resetCodeBtn = new TimerBtn(QStringLiteral("获取验证码"), 60, page);
    m_resetCodeBtn->setProperty("role", QStringLiteral("secondary"));
    m_resetCodeBtn->setFixedHeight(38);
    m_resetCodeBtn->setMinimumWidth(98);
    connect(m_resetCodeBtn, &QPushButton::clicked, this, &AuthWindow::onResetGetCode);
    codeRow->addWidget(m_resetCodeEdit, 1);
    codeRow->addWidget(m_resetCodeBtn);

    QWidget *passRow = makePasswordField(m_resetPassEdit, QStringLiteral("新密码（8-64 位，含字母与数字）"));
    QWidget *confirmRow = makePasswordField(m_resetConfirmEdit, QStringLiteral("确认新密码"));

    m_resetSubmitBtn = new QPushButton(QStringLiteral("确认重置"), page);
    m_resetSubmitBtn->setProperty("role", QStringLiteral("primary"));
    m_resetSubmitBtn->setFixedHeight(38);
    m_resetSubmitBtn->setCursor(Qt::PointingHandCursor);
    connect(m_resetSubmitBtn, &QPushButton::clicked, this, &AuthWindow::onResetSubmit);
    connect(m_resetConfirmEdit, &QLineEdit::returnPressed, this, &AuthWindow::onResetSubmit);

    auto *backBtn = new QPushButton(QStringLiteral("返回登录"), page);
    backBtn->setProperty("role", QStringLiteral("link"));
    backBtn->setCursor(Qt::PointingHandCursor);
    connect(backBtn, &QPushButton::clicked, this, [this]() { switchPage(0); });

    lay->addWidget(m_resetEmailEdit);
    lay->addLayout(codeRow);
    lay->addWidget(passRow);
    lay->addWidget(confirmRow);
    lay->addSpacing(6);
    lay->addWidget(m_resetSubmitBtn);
    lay->addWidget(backBtn, 0, Qt::AlignCenter);
    lay->addStretch();
    return page;
}

void AuthWindow::switchPage(int index)
{
    m_banner->clear();
    m_stack->setCurrentIndex(index);
    if (index == 0) {
        m_titleLabel->setText(QStringLiteral("欢迎登录 IM 客户端"));
        setWindowTitle(QStringLiteral("IM 桌面客户端 - 登录"));
    } else if (index == 1) {
        m_titleLabel->setText(QStringLiteral("创建新账号"));
        setWindowTitle(QStringLiteral("IM 桌面客户端 - 注册"));
    } else {
        m_titleLabel->setText(QStringLiteral("重置登录密码"));
        setWindowTitle(QStringLiteral("IM 桌面客户端 - 重置密码"));
    }
}

void AuthWindow::setLoginBusy(bool busy)
{
    m_loginBtn->setEnabled(!busy);
    m_loginBtn->setText(busy ? QStringLiteral("正在登录...") : QStringLiteral("登 录"));
}

bool AuthWindow::isValidEmail(const QString &email)
{
    static const QRegularExpression re(
        QStringLiteral(R"(^[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}$)"));
    return re.match(email.trimmed()).hasMatch();
}

QString AuthWindow::validatePasswordStrength(const QString &pwd)
{
    if (pwd.size() < 8 || pwd.size() > 64) {
        return QStringLiteral("密码长度需在 8 到 64 位之间");
    }
    bool hasAlpha = false;
    bool hasDigit = false;
    for (QChar c : pwd) {
        if (c.isLetter()) hasAlpha = true;
        if (c.isDigit()) hasDigit = true;
    }
    if (!hasAlpha || !hasDigit) {
        return QStringLiteral("密码需同时包含字母与数字");
    }
    return QString();
}

void AuthWindow::onLoginSubmit()
{
    if (m_authInProgress || !m_api || !m_tcp) return;

    const QString user = m_loginUserEdit->text().trimmed();
    const QString pwd = m_loginPassEdit->text();
    if (user.isEmpty()) {
        m_banner->showMessage(QStringLiteral("请输入邮箱或用户名"), InlineBanner::Severity::Error);
        return;
    }
    if (pwd.size() < 8 || pwd.size() > 64) {
        m_banner->showMessage(QStringLiteral("密码长度需在 8 到 64 位之间"), InlineBanner::Severity::Error);
        return;
    }

    m_banner->clear();
    m_authInProgress = true;
    setLoginBusy(true);

    m_api->login(user, pwd, [this, user](int err, const QJsonObject &obj, const QString &msg) {
        if (err != ErrorCodes::SUCCESS) {
            m_authInProgress = false;
            setLoginBusy(false);
            m_banner->showMessage(msg.isEmpty() ? QStringLiteral("登录失败") : msg,
                                  InlineBanner::Severity::Error);
            return;
        }

        const int uid = obj.value(QStringLiteral("uid")).toInt();
        const QString host = obj.value(QStringLiteral("host")).toString();
        const QString port = obj.value(QStringLiteral("port")).toString();
        const QString accessToken =
            obj.value(QStringLiteral("access_token")).toString(obj.value(QStringLiteral("token")).toString());
        const QString refreshToken = obj.value(QStringLiteral("refresh_token")).toString();
        const int expiresIn = obj.value(QStringLiteral("expires_in")).toInt(900);
        // GateServer /user_login 返回字段名为 "user"
        const QString username = obj.value(QStringLiteral("user")).toString(user);

        if (uid <= 0 || host.isEmpty() || port.isEmpty() || accessToken.isEmpty()) {
            m_authInProgress = false;
            setLoginBusy(false);
            m_banner->showMessage(QStringLiteral("登录响应缺少必要的聊天服信息"),
                                  InlineBanner::Severity::Error);
            return;
        }

        m_pendingUid = uid;
        m_pendingUsername = username;
        m_api->setAuthSession(uid, accessToken, refreshToken, expiresIn);

        ServerInfo si;
        si.Uid = uid;
        si.Host = host;
        si.Port = port;
        si.Token = accessToken;

        m_banner->showMessage(QStringLiteral("网关验证通过，正在连接聊天服务器..."),
                              InlineBanner::Severity::Info);
        m_tcp->connectToServer(si);
    });
}

void AuthWindow::onTcpLoginSucceeded(const QJsonObject &userObj)
{
    if (!m_authInProgress) return;
    m_authInProgress = false;
    setLoginBusy(false);
    m_banner->clear();
    emit sigAuthenticated(m_pendingUid, m_pendingUsername, userObj);
}

void AuthWindow::onTcpLoginFailed(int errorCode, const QString &message)
{
    Q_UNUSED(errorCode);
    if (!m_authInProgress) return;
    m_authInProgress = false;
    setLoginBusy(false);
    m_banner->showMessage(message.isEmpty() ? QStringLiteral("聊天服务器登录失败") : message,
                          InlineBanner::Severity::Error);
}

void AuthWindow::onRegisterGetCode()
{
    const QString email = m_regEmailEdit->text().trimmed();
    if (!isValidEmail(email)) {
        m_banner->showMessage(QStringLiteral("请输入正确的邮箱格式"), InlineBanner::Severity::Error);
        return;
    }
    m_regCodeBtn->setEnabled(false);
    m_api->getVerifyCode(email, [this](int err, const QJsonObject &, const QString &msg) {
        if (err != ErrorCodes::SUCCESS) {
            m_regCodeBtn->reset();
            m_banner->showMessage(msg, InlineBanner::Severity::Error);
            return;
        }
        m_regCodeBtn->start();
        m_banner->showMessage(QStringLiteral("验证码已发送至邮箱，请注意查收"),
                              InlineBanner::Severity::Success, 4000);
    });
}

void AuthWindow::onRegisterSubmit()
{
    const QString user = m_regUserEdit->text().trimmed();
    const QString email = m_regEmailEdit->text().trimmed();
    const QString code = m_regCodeEdit->text().trimmed();
    const QString pass = m_regPassEdit->text();
    const QString confirm = m_regConfirmEdit->text();

    if (user.isEmpty()) {
        m_banner->showMessage(QStringLiteral("用户名不能为空"), InlineBanner::Severity::Error);
        return;
    }
    if (!isValidEmail(email)) {
        m_banner->showMessage(QStringLiteral("邮箱格式不正确"), InlineBanner::Severity::Error);
        return;
    }
    if (code.isEmpty()) {
        m_banner->showMessage(QStringLiteral("请输入邮箱验证码"), InlineBanner::Severity::Error);
        return;
    }
    const QString pwdErr = validatePasswordStrength(pass);
    if (!pwdErr.isEmpty()) {
        m_banner->showMessage(pwdErr, InlineBanner::Severity::Error);
        return;
    }
    if (pass != confirm) {
        m_banner->showMessage(QStringLiteral("两次输入的密码不一致"), InlineBanner::Severity::Error);
        return;
    }

    m_regSubmitBtn->setEnabled(false);
    m_api->registerUser(user, email, pass, confirm, code,
                        [this, email](int err, const QJsonObject &, const QString &msg) {
                            m_regSubmitBtn->setEnabled(true);
                            if (err != ErrorCodes::SUCCESS) {
                                m_banner->showMessage(msg, InlineBanner::Severity::Error);
                                return;
                            }
                            switchPage(0);
                            m_loginUserEdit->setText(email);
                            m_banner->showMessage(QStringLiteral("注册成功，请使用邮箱登录"),
                                                  InlineBanner::Severity::Success, 5000);
                        });
}

void AuthWindow::onResetGetCode()
{
    const QString email = m_resetEmailEdit->text().trimmed();
    if (!isValidEmail(email)) {
        m_banner->showMessage(QStringLiteral("请输入正确的注册邮箱"), InlineBanner::Severity::Error);
        return;
    }
    m_resetCodeBtn->setEnabled(false);
    m_api->getVerifyCode(email, [this](int err, const QJsonObject &, const QString &msg) {
        if (err != ErrorCodes::SUCCESS) {
            m_resetCodeBtn->reset();
            m_banner->showMessage(msg, InlineBanner::Severity::Error);
            return;
        }
        m_resetCodeBtn->start();
        m_banner->showMessage(QStringLiteral("验证码已发送至邮箱，请注意查收"),
                              InlineBanner::Severity::Success, 4000);
    });
}

void AuthWindow::onResetSubmit()
{
    const QString email = m_resetEmailEdit->text().trimmed();
    const QString code = m_resetCodeEdit->text().trimmed();
    const QString pass = m_resetPassEdit->text();
    const QString confirm = m_resetConfirmEdit->text();

    if (!isValidEmail(email)) {
        m_banner->showMessage(QStringLiteral("邮箱格式不正确"), InlineBanner::Severity::Error);
        return;
    }
    if (code.isEmpty()) {
        m_banner->showMessage(QStringLiteral("请输入验证码"), InlineBanner::Severity::Error);
        return;
    }
    const QString pwdErr = validatePasswordStrength(pass);
    if (!pwdErr.isEmpty()) {
        m_banner->showMessage(pwdErr, InlineBanner::Severity::Error);
        return;
    }
    if (pass != confirm) {
        m_banner->showMessage(QStringLiteral("两次输入的新密码不一致"), InlineBanner::Severity::Error);
        return;
    }

    m_resetSubmitBtn->setEnabled(false);
    m_api->resetPassword(email, pass, code,
                         [this, email](int err, const QJsonObject &, const QString &msg) {
                             m_resetSubmitBtn->setEnabled(true);
                             if (err != ErrorCodes::SUCCESS) {
                                 m_banner->showMessage(msg, InlineBanner::Severity::Error);
                                 return;
                             }
                             switchPage(0);
                             m_loginUserEdit->setText(email);
                             m_banner->showMessage(QStringLiteral("密码重置成功，请重新登录"),
                                                   InlineBanner::Severity::Success, 5000);
                         });
}
