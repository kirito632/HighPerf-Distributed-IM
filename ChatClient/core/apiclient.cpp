#include "apiclient.h"

#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QUuid>

ApiClient::ApiClient(QObject *parent)
    : QObject(parent)
{
}

void ApiClient::setBaseUrl(const QString &baseUrl)
{
    m_baseUrl = baseUrl.trimmed();
    while (m_baseUrl.endsWith(QLatin1Char('/'))) {
        m_baseUrl.chop(1);
    }
}

void ApiClient::setAuthSession(int uid, const QString &accessToken,
                               const QString &refreshToken, int expiresInSeconds)
{
    if (m_uid != 0 && m_uid != uid) {
        ++m_sessionEpoch;
    }
    m_uid = uid;
    m_accessToken = accessToken;
    if (!refreshToken.isEmpty()) {
        m_refreshToken = refreshToken;
    }
    const int ttl = (expiresInSeconds > 0) ? expiresInSeconds : 900;
    m_accessExpireAtMs = QDateTime::currentMSecsSinceEpoch() + static_cast<qint64>(ttl) * 1000LL;
}

void ApiClient::clearAuthSession()
{
    ++m_sessionEpoch;
    m_uid = 0;
    m_accessToken.clear();
    m_refreshToken.clear();
    m_traceparent.clear();
    m_accessExpireAtMs = 0;
    m_refreshing = false;
    m_retryQueue.clear();
    m_tokenWaiters.clear();

    const auto replies = m_activeReplies.values();
    m_activeReplies.clear();
    for (QNetworkReply *reply : replies) {
        if (reply) {
            reply->setProperty("im_cancelled", true);
            reply->abort();
        }
    }
}

void ApiClient::ensureFreshToken(TokenCallback cb, bool forceRefresh)
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const bool nearExpiry = (m_accessToken.isEmpty() || (m_accessExpireAtMs - nowMs < 60000LL));
    if (!forceRefresh && !nearExpiry) {
        if (cb) cb(true, false, QString());
        return;
    }

    if (m_refreshToken.isEmpty()) {
        if (cb) cb(false, true, QStringLiteral("登录凭证已过期，请重新登录"));
        return;
    }

    if (cb) {
        m_tokenWaiters.push_back(std::move(cb));
    }
    triggerTokenRefresh();
}

void ApiClient::login(const QString &user, const QString &passwd, JsonCallback cb)
{
    QJsonObject body;
    body[QStringLiteral("user")] = user;
    body[QStringLiteral("passwd")] = passwd;
    postJson(QStringLiteral("/user_login"), body, std::move(cb), false, false, false);
}

void ApiClient::getVerifyCode(const QString &email, JsonCallback cb)
{
    QJsonObject body;
    body[QStringLiteral("email")] = email;
    postJson(QStringLiteral("/get_verifycode"), body, std::move(cb), false, false, false);
}

void ApiClient::registerUser(const QString &user, const QString &email,
                             const QString &passwd, const QString &confirm,
                             const QString &verifyCode, JsonCallback cb)
{
    QJsonObject body;
    body[QStringLiteral("user")] = user;
    body[QStringLiteral("email")] = email;
    body[QStringLiteral("passwd")] = passwd;
    body[QStringLiteral("confirm")] = confirm;
    body[QStringLiteral("verifycode")] = verifyCode;
    postJson(QStringLiteral("/user_register"), body, std::move(cb), false, false, false);
}

void ApiClient::resetPassword(const QString &email, const QString &passwd,
                              const QString &verifyCode, JsonCallback cb)
{
    QJsonObject body;
    body[QStringLiteral("email")] = email;
    body[QStringLiteral("passwd")] = passwd;
    body[QStringLiteral("verifycode")] = verifyCode;
    postJson(QStringLiteral("/reset_password"), body, std::move(cb), false, false, false);
}

void ApiClient::logout(std::function<void()> onDone)
{
    const QString rt = m_refreshToken;
    const QString at = m_accessToken;
    clearAuthSession();

    // 后端 /oauth/revoke 单次仅吊销一枚 Token，并发吊销 refresh_token 与 access_token（不绑定当前会话，避免被取消）
    if (!rt.isEmpty()) {
        QJsonObject body;
        body[QStringLiteral("token")] = rt;
        postJson(QStringLiteral("/oauth/revoke"), body, nullptr, false, false, true, false);
    }
    if (!at.isEmpty()) {
        QJsonObject body;
        body[QStringLiteral("token")] = at;
        postJson(QStringLiteral("/oauth/revoke"), body, nullptr, false, false, true, false);
    }

    if (onDone) {
        onDone();
    }
}

void ApiClient::searchFriends(
    const QString &keyword,
    std::function<void(bool, const QList<FriendUser> &, const QString &)> cb)
{
    QJsonObject body;
    body[QStringLiteral("uid")] = m_uid;
    body[QStringLiteral("keyword")] = keyword;
    postJson(QStringLiteral("/search_friends"), body,
             [cb = std::move(cb)](int err, const QJsonObject &obj, const QString &msg) {
                 if (!cb) return;
                 if (err != ErrorCodes::SUCCESS) {
                     cb(false, {}, msg);
                     return;
                 }
                 QList<FriendUser> users;
                 const QJsonArray arr = obj.value(QStringLiteral("users")).toArray();
                 users.reserve(arr.size());
                 for (const QJsonValue &v : arr) {
                     if (v.isObject()) users.append(parseFriendUser(v.toObject()));
                 }
                 cb(true, users, QString());
             },
             true, true, false);
}

void ApiClient::getFriendRequests(
    std::function<void(bool, const QList<FriendRequest> &, const QString &)> cb)
{
    QJsonObject body;
    body[QStringLiteral("uid")] = m_uid;
    postJson(QStringLiteral("/get_friend_requests"), body,
             [cb = std::move(cb)](int err, const QJsonObject &obj, const QString &msg) {
                 if (!cb) return;
                 if (err != ErrorCodes::SUCCESS) {
                     cb(false, {}, msg);
                     return;
                 }
                 QList<FriendRequest> list;
                 const QJsonArray arr = obj.value(QStringLiteral("requests")).toArray();
                 list.reserve(arr.size());
                 for (const QJsonValue &v : arr) {
                     if (v.isObject()) list.append(parseFriendRequest(v.toObject()));
                 }
                 cb(true, list, QString());
             },
             true, true, false);
}

void ApiClient::getMyFriends(
    std::function<void(bool, const QList<FriendUser> &, const QString &)> cb)
{
    QJsonObject body;
    body[QStringLiteral("uid")] = m_uid;
    postJson(QStringLiteral("/get_my_friends"), body,
             [cb = std::move(cb)](int err, const QJsonObject &obj, const QString &msg) {
                 if (!cb) return;
                 if (err != ErrorCodes::SUCCESS) {
                     cb(false, {}, msg);
                     return;
                 }
                 QList<FriendUser> list;
                 const QJsonArray arr = obj.value(QStringLiteral("friends")).toArray();
                 list.reserve(arr.size());
                 for (const QJsonValue &v : arr) {
                     if (v.isObject()) {
                         FriendUser u = parseFriendUser(v.toObject());
                         u.isFriend = true;
                         list.append(std::move(u));
                     }
                 }
                 cb(true, list, QString());
             },
             true, true, false);
}

void ApiClient::sendFriendRequest(int toUid, const QString &desc,
                                  std::function<void(bool, const QString &)> cb)
{
    QJsonObject body;
    body[QStringLiteral("from_uid")] = m_uid;
    body[QStringLiteral("to_uid")] = toUid;
    body[QStringLiteral("desc")] = desc;
    postJson(QStringLiteral("/send_friend_request"), body,
             [cb = std::move(cb)](int err, const QJsonObject &, const QString &msg) {
                 if (cb) cb(err == ErrorCodes::SUCCESS, msg);
             },
             true, true, false);
}

void ApiClient::replyFriendRequest(int fromUid, bool agree,
                                   std::function<void(bool, const QString &)> cb)
{
    QJsonObject body;
    body[QStringLiteral("from_uid")] = fromUid;
    body[QStringLiteral("to_uid")] = m_uid;
    body[QStringLiteral("agree")] = agree;
    postJson(QStringLiteral("/reply_friend_request"), body,
             [cb = std::move(cb)](int err, const QJsonObject &, const QString &msg) {
                 if (cb) cb(err == ErrorCodes::SUCCESS, msg);
             },
             true, true, false);
}

void ApiClient::postJson(const QString &path, const QJsonObject &body, JsonCallback cb,
                         bool requireAuth, bool allowRefresh, bool isOAuthEndpoint,
                         bool trackSession)
{
    if (m_baseUrl.isEmpty()) {
        if (cb) cb(ErrorCodes::ERR_NETWORK, {}, QStringLiteral("未配置 GateServer 地址"));
        return;
    }

    const quint64 reqEpoch = m_sessionEpoch;
    const QUrl url(m_baseUrl + path);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

    if (requireAuth && !m_accessToken.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + m_accessToken.toUtf8());
    }

    if (path == QStringLiteral("/user_login")) {
        const QByteArray traceId =
            QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-')).toLatin1();
        const QByteArray spanId =
            QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-')).toLatin1().left(16);
        req.setRawHeader("traceparent", "00-" + traceId + "-" + spanId + "-01");
    }

    const QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
    QNetworkReply *reply = m_nam.post(req, payload);
    if (trackSession) {
        m_activeReplies.insert(reply);
    }

    // 15 秒请求超时保护
    QTimer *timeoutTimer = new QTimer(reply);
    timeoutTimer->setSingleShot(true);
    connect(timeoutTimer, &QTimer::timeout, reply, [reply]() {
        if (reply->isRunning()) {
            reply->setProperty("im_timed_out", true);
            reply->abort();
        }
    });
    timeoutTimer->start(15000);

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, path, body, cb = std::move(cb),
             requireAuth, allowRefresh, isOAuthEndpoint, trackSession, reqEpoch]() mutable {
                m_activeReplies.remove(reply);
                if (reply->property("im_cancelled").toBool() ||
                    (trackSession && reqEpoch != m_sessionEpoch)) {
                    reply->deleteLater();
                    return;
                }

                const int httpStatus =
                    reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray respTp = reply->rawHeader("traceparent");
                if (!respTp.isEmpty()) {
                    m_traceparent = QString::fromUtf8(respTp);
                }

                // 401 且允许刷新时，单飞刷新 Token 并重放请求
                if (httpStatus == 401 && requireAuth && allowRefresh) {
                    reply->deleteLater();
                    m_retryQueue.push_back(PendingRequest{path, body, std::move(cb), requireAuth, isOAuthEndpoint});
                    triggerTokenRefresh();
                    return;
                }

                const QByteArray raw = reply->readAll();
                const QNetworkReply::NetworkError netErr = reply->error();
                const QString netErrStr = reply->errorString();
                const bool timedOut = reply->property("im_timed_out").toBool();
                reply->deleteLater();

                // 尝试解析 JSON（GateServer 在 400/401/403/429/503 下同样返回 JSON body）
                QJsonParseError jerr{};
                const QJsonDocument doc = QJsonDocument::fromJson(raw, &jerr);
                const bool hasJsonObj = (jerr.error == QJsonParseError::NoError && doc.isObject());

                if (!hasJsonObj) {
                    if (timedOut) {
                        if (cb) cb(ErrorCodes::ERR_TIMEOUT, {}, QStringLiteral("请求超时，请检查网络连接"));
                        return;
                    }
                    if (netErr != QNetworkReply::NoError || httpStatus >= 400) {
                        if (cb) cb(ErrorCodes::ERR_NETWORK, {},
                                   QStringLiteral("网络连接失败：%1").arg(netErrStr));
                        return;
                    }
                    if (cb) cb(ErrorCodes::ERR_JSON, {}, QStringLiteral("服务端返回数据格式异常"));
                    return;
                }

                const QJsonObject obj = doc.object();

                // 区分 RFC 6749 字符串 error 与业务整型 error
                if (obj.contains(QStringLiteral("error")) && obj.value(QStringLiteral("error")).isString()) {
                    const QString oauthErr = obj.value(QStringLiteral("error")).toString();
                    const QString oauthDesc = obj.value(QStringLiteral("error_description")).toString();
                    int mapped = ErrorCodes::ERR_NETWORK;
                    if (oauthErr == QStringLiteral("invalid_grant")) {
                        mapped = isOAuthEndpoint ? ErrorCodes::ERR_AUTH_EXPIRED
                                                 : ErrorCodes::SRV_PASSWD_INVALID;
                    } else if (httpStatus == 401 || oauthErr == QStringLiteral("invalid_token")) {
                        mapped = ErrorCodes::SRV_TOKEN_INVALID;
                    }
                    if (cb) cb(mapped, obj, translateError(mapped, oauthErr, oauthDesc));
                    return;
                }

                if (isOAuthEndpoint) {
                    if (httpStatus >= 200 && httpStatus < 300) {
                        if (cb) cb(ErrorCodes::SUCCESS, obj, QString());
                    } else {
                        if (cb) cb(ErrorCodes::ERR_NETWORK, obj,
                                   QStringLiteral("认证服务返回异常 (HTTP %1)").arg(httpStatus));
                    }
                    return;
                }

                const int bizErr = obj.value(QStringLiteral("error")).toInt(0);
                if (bizErr != ErrorCodes::SUCCESS) {
                    const QString fallback = obj.value(QStringLiteral("message")).toString();
                    if (cb) cb(bizErr, obj, translateError(bizErr, QString(), fallback));
                    return;
                }

                if (httpStatus >= 400) {
                    if (cb) cb(ErrorCodes::ERR_NETWORK, obj,
                               QStringLiteral("服务请求失败 (HTTP %1)").arg(httpStatus));
                    return;
                }

                if (cb) cb(ErrorCodes::SUCCESS, obj, QString());
            });
}

void ApiClient::triggerTokenRefresh()
{
    if (m_refreshing) return;

    if (m_refreshToken.isEmpty()) {
        completeRefresh(false, true, QStringLiteral("登录已过期，请重新登录"));
        return;
    }

    m_refreshing = true;
    const quint64 refreshEpoch = m_sessionEpoch;
    QJsonObject body;
    body[QStringLiteral("grant_type")] = QStringLiteral("refresh_token");
    body[QStringLiteral("refresh_token")] = m_refreshToken;

    postJson(QStringLiteral("/oauth/token"), body,
             [this, refreshEpoch](int err, const QJsonObject &obj, const QString &msg) {
                 if (refreshEpoch != m_sessionEpoch) return;
                 if (err != ErrorCodes::SUCCESS) {
                     const bool authExpired = (err == ErrorCodes::ERR_AUTH_EXPIRED ||
                                               err == ErrorCodes::SRV_TOKEN_INVALID);
                     const QString defaultMsg = authExpired
                                                    ? QStringLiteral("登录已过期，请重新登录")
                                                    : QStringLiteral("刷新登录凭证失败，请检查网络");
                     completeRefresh(false, authExpired, msg.isEmpty() ? defaultMsg : msg);
                     return;
                 }
                 const QString newAccess = obj.value(QStringLiteral("access_token")).toString();
                 if (newAccess.isEmpty()) {
                     completeRefresh(false, false, QStringLiteral("刷新登录凭证失败"));
                     return;
                 }
                 const QString newRefresh = obj.value(QStringLiteral("refresh_token")).toString();
                 const int expiresIn = obj.value(QStringLiteral("expires_in")).toInt(900);
                 setAuthSession(m_uid, newAccess, newRefresh, expiresIn);
                 completeRefresh(true, false, QString());
             },
             false, false, true);
}

void ApiClient::completeRefresh(bool ok, bool authExpired, const QString &errMsg)
{
    m_refreshing = false;

    const auto waiters = std::move(m_tokenWaiters);
    m_tokenWaiters.clear();
    for (const auto &w : waiters) {
        if (w) w(ok, authExpired, errMsg);
    }

    const auto pending = std::move(m_retryQueue);
    m_retryQueue.clear();
    if (ok) {
        for (const auto &req : pending) {
            postJson(req.path, req.body, req.cb, req.requireAuth, false, req.isOAuthEndpoint);
        }
    } else {
        const int errCode = authExpired ? ErrorCodes::ERR_AUTH_EXPIRED : ErrorCodes::ERR_NETWORK;
        for (const auto &req : pending) {
            if (req.cb) req.cb(errCode, {}, errMsg);
        }
        // 仅在 refresh_token 被服务端明确判定失效时才退回登录窗；断网波动不销毁会话
        if (authExpired) {
            emit sigAuthExpired(errMsg);
        }
    }
}

FriendUser ApiClient::parseFriendUser(const QJsonObject &obj)
{
    FriendUser u;
    u.uid = obj.value(QStringLiteral("uid")).toInt();
    u.name = obj.value(QStringLiteral("name")).toString();
    u.email = obj.value(QStringLiteral("email")).toString();
    u.nick = obj.value(QStringLiteral("nick")).toString();
    u.icon = obj.value(QStringLiteral("icon")).toString();
    u.sex = obj.value(QStringLiteral("sex")).toInt();
    u.desc = obj.value(QStringLiteral("desc")).toString();
    u.isFriend = obj.value(QStringLiteral("isFriend")).toBool(false);
    return u;
}

FriendRequest ApiClient::parseFriendRequest(const QJsonObject &obj)
{
    FriendRequest r;
    r.uid = obj.value(QStringLiteral("uid")).toInt();
    r.name = obj.value(QStringLiteral("name")).toString();
    r.desc = obj.value(QStringLiteral("desc")).toString();
    r.icon = obj.value(QStringLiteral("icon")).toString();
    r.nick = obj.value(QStringLiteral("nick")).toString();
    r.sex = obj.value(QStringLiteral("sex")).toInt();
    r.status = obj.value(QStringLiteral("status")).toInt();
    return r;
}

QString ApiClient::translateError(int code, const QString &oauthError, const QString &fallbackDesc)
{
    if (!oauthError.isEmpty()) {
        if (oauthError == QStringLiteral("invalid_token")) {
            return QStringLiteral("登录凭证已失效，请重新登录");
        }
        if (oauthError == QStringLiteral("invalid_grant")) {
            return QStringLiteral("账号密码错误或登录已过期");
        }
        if (oauthError == QStringLiteral("insufficient_scope")) {
            return QStringLiteral("当前账号缺少接口访问权限");
        }
        if (oauthError == QStringLiteral("temporarily_unavailable")) {
            return QStringLiteral("认证服务暂不可用，请稍后重试");
        }
        return fallbackDesc.isEmpty() ? oauthError : fallbackDesc;
    }

    switch (code) {
    case ErrorCodes::SUCCESS:
        return QString();
    case ErrorCodes::SRV_ERROR_JSON:
        return QStringLiteral("请求参数格式无效");
    case ErrorCodes::SRV_RPC_FAILED:
    case ErrorCodes::SRV_RPC_GET_FAILED:
        return QStringLiteral("聊天服务暂不可用，请稍后重试");
    case ErrorCodes::SRV_VERIFY_EXPIRED:
        return QStringLiteral("验证码已过期，请重新获取");
    case ErrorCodes::SRV_VERIFY_CODE_ERR:
        return QStringLiteral("验证码不正确，请检查后重试");
    case ErrorCodes::SRV_USER_EXIST:
        return QStringLiteral("账号/邮箱已存在，或对方已是好友/已申请");
    case ErrorCodes::SRV_PASSWD_ERR:
    case ErrorCodes::SRV_PASSWD_INVALID:
        return QStringLiteral("账号或密码不正确");
    case ErrorCodes::SRV_EMAIL_NOT_MATCH:
        return QStringLiteral("邮箱与注册信息不匹配");
    case ErrorCodes::SRV_PASSWD_UP_FAILED:
        return QStringLiteral("操作失败或该申请已被处理");
    case ErrorCodes::SRV_UID_INVALID:
        return QStringLiteral("目标用户不存在");
    case ErrorCodes::SRV_TOKEN_INVALID:
        return QStringLiteral("登录凭证已失效，请重新登录");
    case ErrorCodes::SRV_RATE_LIMITED:
        return QStringLiteral("操作过于频繁，请稍后再试");
    default:
        if (!fallbackDesc.isEmpty()) return fallbackDesc;
        return QStringLiteral("请求失败 (错误码: %1)").arg(code);
    }
}
