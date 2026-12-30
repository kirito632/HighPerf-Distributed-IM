#ifndef LOCALDB_H
#define LOCALDB_H

#include <QObject>
#include <QSqlDatabase>
#include <QString>
#include <QVector>

#include "global.h"

class LocalDb : public QObject
{
    Q_OBJECT
public:
    explicit LocalDb(QObject *parent = nullptr);
    ~LocalDb() override;

    bool init(int uid);
    void close();
    bool isOpen() const;
    int currentUid() const { return m_uid; }

    // 仅统计发给当前用户的合法服务端自增 ID，免疫旧库毫秒时间戳脏数据
    qint64 getMaxServerMsgId() const;

    // 写入我方发出的消息（server_msg_id = NULL, status = Sending），返回本地自增 id
    bool insertOutgoingMessage(MessageInfo &msg);

    // 1018 ACK 回写状态与真实 server_msg_id
    bool markMessageAcked(const QString &clientMsgId, qint64 serverMsgId);
    bool markMessageStatus(const QString &clientMsgId, MsgStatus status);

    // 批量 Upsert 下行 1019 消息（单事务），自动处理跨服无 server_msg_id 后的二次补齐
    bool upsertIncomingBatch(QVector<MessageInfo> &msgs, int activePeerUid);

    // 首次拉取最近 limit 条（返回时间升序）
    QVector<MessageInfo> getRecentHistory(int peerUid, int limit = 40) const;

    // Keyset 游标向前翻页（返回时间升序，免疫收发新消息造成的 OFFSET 漂移）
    QVector<MessageInfo> getOlderHistory(int peerUid, qint64 beforeTime,
                                         qint64 beforeLocalId, int limit = 40) const;

    // 会话列表与元数据操作
    QVector<ConversationInfo> getConversations() const;
    bool ensureConversation(int peerUid);
    bool clearUnread(int peerUid);
    bool saveDraft(int peerUid, const QString &draft);
    bool setPinned(int peerUid, bool pinned);
    bool removeConversation(int peerUid);
    bool deleteMessage(qint64 localId);

private:
    bool ensureSchema();
    bool migrateLegacyMessageTableIfNeeded();
    bool updateConversationPreview(int peerUid, qint64 lastLocalId,
                                   const QString &content, qint64 timestamp,
                                   int unreadDelta);
    static QString makePreview(const QString &content);

    QSqlDatabase m_db;
    QString m_connName;
    int m_uid = 0;
};

#endif // LOCALDB_H
