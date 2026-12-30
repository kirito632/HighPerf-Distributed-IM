#include "sessionlistmodel.h"

#include "core/contactrepository.h"

#include <algorithm>

SessionListModel::SessionListModel(ContactRepository *contacts, QObject *parent)
    : QAbstractListModel(parent)
    , m_contacts(contacts)
{
    if (m_contacts) {
        connect(m_contacts, &ContactRepository::sigFriendsChanged, this, [this]() {
            if (!m_items.isEmpty()) {
                emit dataChanged(index(0), index(m_items.size() - 1), {DisplayNameRole});
            }
        });
    }
}

int SessionListModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) return 0;
    return m_items.size();
}

QVariant SessionListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) {
        return {};
    }
    const ConversationInfo &c = m_items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case DisplayNameRole:
        return m_contacts ? m_contacts->displayName(c.peer_uid)
                          : QStringLiteral("用户 #%1").arg(c.peer_uid);
    case PeerUidRole:
        return c.peer_uid;
    case PreviewRole:
        return c.last_preview;
    case LastTimeRole:
        return c.last_time;
    case UnreadCountRole:
        return c.unread_count;
    case IsPinnedRole:
        return c.is_pinned;
    case DraftRole:
        return c.draft_text;
    default:
        return {};
    }
}

void SessionListModel::clear()
{
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit sigTotalUnreadChanged(0);
}

void SessionListModel::setConversations(const QVector<ConversationInfo> &list)
{
    beginResetModel();
    m_items = list;
    sortConversations();
    endResetModel();
    emit sigTotalUnreadChanged(totalUnreadCount());
}

void SessionListModel::upsertConversation(const ConversationInfo &conv)
{
    beginResetModel();
    int idx = rowForPeer(conv.peer_uid);
    if (idx >= 0) {
        m_items[idx] = conv;
    } else {
        m_items.push_back(conv);
    }
    sortConversations();
    endResetModel();
    emit sigTotalUnreadChanged(totalUnreadCount());
}

void SessionListModel::clearUnread(int peerUid)
{
    const int idx = rowForPeer(peerUid);
    if (idx < 0 || m_items[idx].unread_count == 0) return;
    m_items[idx].unread_count = 0;
    emit dataChanged(index(idx), index(idx), {UnreadCountRole});
    emit sigTotalUnreadChanged(totalUnreadCount());
}

void SessionListModel::updateDraft(int peerUid, const QString &draft)
{
    const int idx = rowForPeer(peerUid);
    if (idx < 0) return;
    m_items[idx].draft_text = draft;
    emit dataChanged(index(idx), index(idx), {DraftRole});
}

int SessionListModel::rowForPeer(int peerUid) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).peer_uid == peerUid) return i;
    }
    return -1;
}

int SessionListModel::totalUnreadCount() const
{
    int total = 0;
    for (const ConversationInfo &c : m_items) {
        total += qMax(0, c.unread_count);
    }
    return total;
}

ConversationInfo SessionListModel::conversationForPeer(int peerUid) const
{
    const int idx = rowForPeer(peerUid);
    if (idx >= 0) return m_items.at(idx);
    ConversationInfo c;
    c.peer_uid = peerUid;
    return c;
}

void SessionListModel::sortConversations()
{
    std::stable_sort(m_items.begin(), m_items.end(),
                     [](const ConversationInfo &a, const ConversationInfo &b) {
                         if (a.is_pinned != b.is_pinned) return a.is_pinned > b.is_pinned;
                         return a.last_time > b.last_time;
                     });
}

SessionFilterProxyModel::SessionFilterProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
}

void SessionFilterProxyModel::setKeyword(const QString &keyword)
{
    m_keyword = keyword.trimmed();
    invalidateFilter();
}

bool SessionFilterProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    if (m_keyword.isEmpty()) return true;
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    const QString name = idx.data(SessionListModel::DisplayNameRole).toString();
    const QString preview = idx.data(SessionListModel::PreviewRole).toString();
    const QString uidStr = QString::number(idx.data(SessionListModel::PeerUidRole).toInt());
    return name.contains(m_keyword, Qt::CaseInsensitive) ||
           preview.contains(m_keyword, Qt::CaseInsensitive) ||
           uidStr.contains(m_keyword, Qt::CaseInsensitive);
}
