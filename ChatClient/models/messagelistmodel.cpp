#include "messagelistmodel.h"

namespace {
constexpr qint64 kTimeSeparatorGapMs = 5 * 60 * 1000LL; // 5 分钟分段显示时间条
}

MessageListModel::MessageListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int MessageListModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) return 0;
    return m_items.size();
}

QVariant MessageListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) {
        return {};
    }
    const int row = index.row();
    const MessageInfo &m = m_items.at(row);

    switch (role) {
    case Qt::DisplayRole:
    case ContentRole:
        return m.content;
    case LocalIdRole:
        return m.local_id;
    case ServerMsgIdRole:
        return m.server_msg_id;
    case ClientMsgIdRole:
        return m.client_msg_id;
    case FromUidRole:
        return m.from_uid;
    case IsSenderRole:
        return (m.from_uid == m_myUid);
    case CreateTimeRole:
        return m.create_time;
    case StatusRole:
        return static_cast<int>(m.status);
    case ShowTimeSeparatorRole: {
        if (row == 0) return true;
        const qint64 prevTs = m_items.at(row - 1).create_time;
        return (m.create_time - prevTs) >= kTimeSeparatorGapMs;
    }
    default:
        return {};
    }
}

void MessageListModel::clear()
{
    beginResetModel();
    m_peerUid = 0;
    m_hasMoreHistory = false;
    m_items.clear();
    endResetModel();
}

void MessageListModel::setMessages(int peerUid, const QVector<MessageInfo> &msgs, bool hasMore)
{
    beginResetModel();
    m_peerUid = peerUid;
    m_items = msgs;
    m_hasMoreHistory = hasMore;
    endResetModel();
}

void MessageListModel::prependMessages(const QVector<MessageInfo> &olderMsgs, bool hasMore)
{
    m_hasMoreHistory = hasMore;
    if (olderMsgs.isEmpty()) return;

    beginInsertRows(QModelIndex(), 0, olderMsgs.size() - 1);
    QVector<MessageInfo> merged;
    merged.reserve(olderMsgs.size() + m_items.size());
    merged += olderMsgs;
    merged += m_items;
    m_items = std::move(merged);
    endInsertRows();

    // 原第 0 条（现第 olderMsgs.size() 条）的时间分隔条状态可能变化
    const int boundary = olderMsgs.size();
    if (boundary < m_items.size()) {
        emit dataChanged(index(boundary), index(boundary), {ShowTimeSeparatorRole});
    }
}

void MessageListModel::appendMessage(const MessageInfo &msg)
{
    const int row = m_items.size();
    beginInsertRows(QModelIndex(), row, row);
    m_items.push_back(msg);
    endInsertRows();
}

void MessageListModel::appendMessages(const QVector<MessageInfo> &msgs)
{
    if (msgs.isEmpty()) return;
    const int first = m_items.size();
    const int last = first + msgs.size() - 1;
    beginInsertRows(QModelIndex(), first, last);
    m_items += msgs;
    endInsertRows();
}

bool MessageListModel::updateMessageStatus(const QString &clientMsgId, MsgStatus status,
                                           qint64 serverMsgId)
{
    for (int i = m_items.size() - 1; i >= 0; --i) {
        if (m_items.at(i).client_msg_id == clientMsgId) {
            m_items[i].status = status;
            if (serverMsgId > 0) {
                m_items[i].server_msg_id = serverMsgId;
            }
            emit dataChanged(index(i), index(i), {StatusRole, ServerMsgIdRole});
            return true;
        }
    }
    return false;
}

bool MessageListModel::removeMessageByLocalId(qint64 localId)
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).local_id == localId) {
            beginRemoveRows(QModelIndex(), i, i);
            m_items.removeAt(i);
            endRemoveRows();
            if (i < m_items.size()) {
                emit dataChanged(index(i), index(i), {ShowTimeSeparatorRole});
            }
            return true;
        }
    }
    return false;
}

bool MessageListModel::findByLocalId(qint64 localId, MessageInfo &out) const
{
    for (const MessageInfo &m : m_items) {
        if (m.local_id == localId) {
            out = m;
            return true;
        }
    }
    return false;
}

bool MessageListModel::oldestMessage(MessageInfo &out) const
{
    if (m_items.isEmpty()) return false;
    out = m_items.first();
    return true;
}
