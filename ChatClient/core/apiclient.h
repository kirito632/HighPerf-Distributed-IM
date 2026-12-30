#ifndef APICLIENT_H
#define APICLIENT_H

#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QVector>
#include <functional>

#include "global.h"

class ApiClient : public QObject
{
    Q_OBJECT
public:
    using JsonCallback = std::function<void(int errorCode, const QJsonObject &obj,
                                            const QString &errorMsg)>;
    using TokenCallback = std::function<void(bool ok, bool authExpired,
                                             const QString &errorMsg)>;

    explicit ApiClient(QObject *parent = nullptr);
    ~ApiClient() override = default;

    void setBaseUrl(const QString &baseUrl);
    QString baseUrl() const { return m_baseUrl; }

    void setAuthSession(int uid, const QString &accessToken,
                        const QString &refreshToken, int expiresInSeconds);
    void clearAuthSession();

    int currentUid() const { return m_uid; }
    QString accessToken() const { return m_accessToken; }
    QString refreshToken() const { return m_refreshToken; }
    QString traceparent() const { return m_traceparent; }
    void setTraceparent(const QString &tp) { m_traceparent = tp; }
    quint64 sessionEpoch() const { return m_sessionEpoch; }

    // 确保 access_token 距过期至少还有 60 秒；供 TcpClient 重连前或 1012 恢复时调用
    void ensureFreshToken(TokenCallback cb, bool forceRefresh = false);

    // 认证与账号接口
    void login(const QString &user, const QString &passwd, JsonCallback cb);
    void getVerifyCode(const QString &email, JsonCallback cb);
    void registerUser(const QString &user, const QString &email,
                      const QString &passwd, const QString &confirm,
                      const QString &verifyCode, JsonCallback cb);
    void resetPassword(const QString &email, const QString &passwd,
                       const QString &verifyCode, JsonCallback cb);
    void logout(std::function<void()> onDone = nullptr);

    // 好友系统接口（自动附带 Bearer Token 及 401 刷新重试）
    void searchFriends(const QString &keyword,
                       std::function<void(bool ok, const QList<FriendUser> &users, const QString &err)> cb);
    void getFriendRequests(
        std::function<void(bool ok, const QList<FriendRequest> &reqs, const QString &err)> cb);
    void getMyFriends(
        std::function<void(bool ok, const QList<FriendUser> &friends, const QString &err)> cb);
    void sendFriendRequest(int toUid, const QString &desc,
                           std::function<void(bool ok, const QString &err)> cb);
    void replyFriendRequest(int fromUid, bool agree,
                            std::function<void(bool ok, const QString &err)> cb);

    static QString translateError(int code, const QString &oauthError = {},
                                  const QString &fallbackDesc = {});

signals:
    void sigAuthExpired(const QString &reason);

private:
    struct PendingRequest {
        QString path;
        QJsonObject body;
        JsonCallback cb;
        bool requireAuth = true;
        bool isOAuthEndpoint = false;
    };

    void postJson(const QString &path, const QJsonObject &body, JsonCallback cb,
                  bool requireAuth, bool allowRefresh, bool isOAuthEndpoint = false,
                  bool trackSession = true);
    void triggerTokenRefresh();
    void completeRefresh(bool ok, bool authExpired, const QString &errMsg);

    static FriendUser parseFriendUser(const QJsonObject &obj);
    static FriendRequest parseFriendRequest(const QJsonObject &obj);

    QNetworkAccessManager m_nam;
    QString m_baseUrl;
    int m_uid = 0;
    quint64 m_sessionEpoch = 1;
    QString m_accessToken;
    QString m_refreshToken;
    QString m_traceparent;
    qint64 m_accessExpireAtMs = 0;

    bool m_refreshing = false;
    QSet<QNetworkReply *> m_activeReplies;
    QVector<PendingRequest> m_retryQueue;
    QVector<TokenCallback> m_tokenWaiters;
};

#endif // APICLIENT_H
