#ifndef SESSIONLISTMODEL_H
#define SESSIONLISTMODEL_H

#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QVector>

#include "global.h"

class ContactRepository;

class SessionListModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles {
        PeerUidRole = Qt::UserRole + 1,
        DisplayNameRole,
        PreviewRole,
        LastTimeRole,
        UnreadCountRole,
        IsPinnedRole,
        DraftRole
    };

    explicit SessionListModel(ContactRepository *contacts, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void clear();
    void setConversations(const QVector<ConversationInfo> &list);
    void upsertConversation(const ConversationInfo &conv);
    void clearUnread(int peerUid);
    void updateDraft(int peerUid, const QString &draft);

    int rowForPeer(int peerUid) const;
    int totalUnreadCount() const;
    ConversationInfo conversationForPeer(int peerUid) const;

signals:
    void sigTotalUnreadChanged(int totalUnread);

private:
    void sortConversations();

    ContactRepository *m_contacts = nullptr;
    QVector<ConversationInfo> m_items;
};

class SessionFilterProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit SessionFilterProxyModel(QObject *parent = nullptr);

    void setKeyword(const QString &keyword);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QString m_keyword;
};

#endif // SESSIONLISTMODEL_H
