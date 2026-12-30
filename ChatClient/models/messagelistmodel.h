#ifndef MESSAGELISTMODEL_H
#define MESSAGELISTMODEL_H

#include <QAbstractListModel>
#include <QVector>

#include "global.h"

class MessageListModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles {
        LocalIdRole = Qt::UserRole + 1,
        ServerMsgIdRole,
        ClientMsgIdRole,
        FromUidRole,
        IsSenderRole,
        ContentRole,
        CreateTimeRole,
        StatusRole,
        ShowTimeSeparatorRole
    };

    explicit MessageListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void setMyUid(int uid) { m_myUid = uid; }
    int currentPeerUid() const { return m_peerUid; }
    bool hasMoreHistory() const { return m_hasMoreHistory; }
    void setHasMoreHistory(bool more) { m_hasMoreHistory = more; }

    void clear();
    void setMessages(int peerUid, const QVector<MessageInfo> &msgs, bool hasMore);
    void prependMessages(const QVector<MessageInfo> &olderMsgs, bool hasMore);
    void appendMessage(const MessageInfo &msg);
    void appendMessages(const QVector<MessageInfo> &msgs);

    bool updateMessageStatus(const QString &clientMsgId, MsgStatus status,
                             qint64 serverMsgId = 0);
    bool removeMessageByLocalId(qint64 localId);

    bool findByLocalId(qint64 localId, MessageInfo &out) const;
    bool oldestMessage(MessageInfo &out) const;

private:
    int m_myUid = 0;
    int m_peerUid = 0;
    bool m_hasMoreHistory = false;
    QVector<MessageInfo> m_items;
};

#endif // MESSAGELISTMODEL_H
