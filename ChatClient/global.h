#ifndef GLOBAL_H
#define GLOBAL_H

#include <QByteArray>
#include <QMetaType>
#include <QString>

enum ReqId {
    ID_GET_VERTIFY_CODE = 1001,        // 获取验证码
    ID_REG_USER = 1002,                // 注册用户
    ID_FORGET_PASSWORD = 1003,         // 找回密码
    ID_LOGIN_USER = 1004,              // 用户登录
    ID_CHAT_LOGIN = 1005,              // 登录聊天服务器
    ID_CHAT_LOGIN_RSP = 1006,          // 登录聊天服务器回包

    ID_GET_CONTACTS = 1010,
    ID_CONTACT_UPDATE = 1011,
    ID_CHAT_NEW_MSG = 1012,
    ID_ADD_FRIEND = 1013,
    ID_FRIEND_REQUESTS = 1014,
    ID_SEARCH_USER = 1015,

    // 文本聊天（与 ChatServer const.h 对齐）
    ID_TEXT_CHAT_MSG_REQ = 1017,
    ID_TEXT_CHAT_MSG_RSP = 1018,
    ID_NOTIFY_TEXT_CHAT_MSG_REQ = 1019,

    ID_SEARCH_USER_RSP = 1020,
    ID_NOTIFY_ADD_FRIEND_REQ = 1021,
    ID_NOTIFY_FRIEND_REPLY = 1022,
    ID_GET_OFFLINE_MSG_REQ = 1023,
    ID_NOTIFY_TEXT_CHAT_MSG_RSP = 1024 // 客户端确认收到通知 (ACK)
};

enum ErrorCodes {
    SUCCESS = 0,
    ERR_JSON = 1,
    ERR_NETWORK = 2,
    ERR_TIMEOUT = 3,
    ERR_AUTH_EXPIRED = 4,

    // 与 GateServer / ChatServer const.h 对齐的服务端错误码
    SRV_ERROR_JSON = 1001,
    SRV_RPC_FAILED = 1002,
    SRV_VERIFY_EXPIRED = 1003,
    SRV_VERIFY_CODE_ERR = 1004,
    SRV_USER_EXIST = 1005,
    SRV_PASSWD_ERR = 1006,
    SRV_EMAIL_NOT_MATCH = 1007,
    SRV_PASSWD_UP_FAILED = 1008,
    SRV_PASSWD_INVALID = 1009,
    SRV_RPC_GET_FAILED = 1010,
    SRV_UID_INVALID = 1011,
    SRV_TOKEN_INVALID = 1012,
    SRV_RATE_LIMITED = 1013,
    SRV_RECIPIENT_OFFLINE = 1020
};

enum class MsgStatus : int {
    Sending = 0,
    Sent = 1,
    Failed = 2
};

enum class TcpState : int {
    Disconnected = 0,
    Connecting = 1,
    Authenticating = 2,
    Ready = 3,
    Reconnecting = 4
};

struct ServerInfo {
    QString Host;
    QString Port;
    QString Token;
    int Uid = 0;
};

struct FriendUser {
    int uid = 0;
    QString name;
    QString email;
    QString nick;
    QString icon;
    int sex = 0;
    QString desc;
    bool isFriend = false;

    QString displayName() const {
        if (!nick.trimmed().isEmpty()) return nick.trimmed();
        if (!name.trimmed().isEmpty()) return name.trimmed();
        return QStringLiteral("用户 #%1").arg(uid);
    }
};

struct FriendRequest {
    int uid = 0;
    QString name;
    QString desc;
    QString icon;
    QString nick;
    int sex = 0;
    int status = 0;

    QString displayName() const {
        if (!nick.trimmed().isEmpty()) return nick.trimmed();
        if (!name.trimmed().isEmpty()) return name.trimmed();
        return QStringLiteral("用户 #%1").arg(uid);
    }
};

struct MessageInfo {
    qint64 local_id = 0;          // 本地 SQLite 自增主键
    qint64 server_msg_id = 0;     // 服务端自增 ID；0 表示数据库 NULL
    QString client_msg_id;        // 客户端幂等唯一键
    int peer_uid = 0;             // 对端好友 UID
    int from_uid = 0;
    int to_uid = 0;
    QString content;
    qint64 create_time = 0;       // 毫秒时间戳
    MsgStatus status = MsgStatus::Sent;
    int type = 0;                 // 0: 文本
    bool is_new = false;          // Upsert 后标记是否为新消息（不落库）
};

struct ConversationInfo {
    int peer_uid = 0;
    qint64 last_msg_id = 0;
    QString last_preview;
    qint64 last_time = 0;
    int unread_count = 0;
    bool is_pinned = false;
    QString draft_text;
};

Q_DECLARE_METATYPE(ReqId)
Q_DECLARE_METATYPE(ErrorCodes)
Q_DECLARE_METATYPE(MsgStatus)
Q_DECLARE_METATYPE(TcpState)
Q_DECLARE_METATYPE(ServerInfo)
Q_DECLARE_METATYPE(FriendUser)
Q_DECLARE_METATYPE(FriendRequest)
Q_DECLARE_METATYPE(MessageInfo)
Q_DECLARE_METATYPE(ConversationInfo)

#endif // GLOBAL_H
