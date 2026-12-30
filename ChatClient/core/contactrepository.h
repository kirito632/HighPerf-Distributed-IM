#ifndef CONTACTREPOSITORY_H
#define CONTACTREPOSITORY_H

#include <QColor>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPixmap>
#include <QString>

#include "global.h"

class ContactRepository : public QObject
{
    Q_OBJECT
public:
    explicit ContactRepository(QObject *parent = nullptr);

    void clear();

    void setSelfUser(const FriendUser &self);
    FriendUser selfUser() const { return m_self; }

    void setFriends(const QList<FriendUser> &friends);
    QList<FriendUser> friends() const { return m_friendList; }
    bool hasFriend(int uid) const { return m_friendsByUid.contains(uid); }
    FriendUser friendByUid(int uid) const;

    void setFriendRequests(const QList<FriendRequest> &requests);
    QList<FriendRequest> friendRequests() const { return m_requests; }
    int pendingRequestCount() const { return m_requests.size(); }

    QString displayName(int uid) const;
    QString initials(const QString &name) const;
    QColor avatarColor(int uid) const;
    QPixmap avatarPixmap(int uid, const QString &nameOverride = QString(),
                         int logicalSize = 40, qreal dpr = 1.0) const;

signals:
    void sigSelfUpdated();
    void sigFriendsChanged();
    void sigFriendRequestsChanged();

private:
    FriendUser m_self;
    QList<FriendUser> m_friendList;
    QHash<int, FriendUser> m_friendsByUid;
    QList<FriendRequest> m_requests;
    mutable QHash<QString, QPixmap> m_avatarCache;
};

#endif // CONTACTREPOSITORY_H
