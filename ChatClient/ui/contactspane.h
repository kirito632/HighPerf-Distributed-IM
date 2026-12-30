#ifndef CONTACTSPANE_H
#define CONTACTSPANE_H

#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWidget>

#include "global.h"

class ContactRepository;

class FriendRequestsPage : public QWidget
{
    Q_OBJECT
public:
    explicit FriendRequestsPage(ContactRepository *contacts, QWidget *parent = nullptr);

    void refreshRequests();

signals:
    void sigReplyRequest(int fromUid, bool agree);

private:
    ContactRepository *m_contacts = nullptr;
    QWidget *m_listContainer = nullptr;
    QVBoxLayout *m_listLayout = nullptr;
};

class ContactProfilePage : public QWidget
{
    Q_OBJECT
public:
    explicit ContactProfilePage(ContactRepository *contacts, QWidget *parent = nullptr);

    void showUser(const FriendUser &user);

signals:
    void sigStartChat(int peerUid);

private:
    ContactRepository *m_contacts = nullptr;
    int m_uid = 0;

    QLabel *m_avatarLabel = nullptr;
    QLabel *m_nameLabel = nullptr;
    QLabel *m_uidLabel = nullptr;
    QLabel *m_emailLabel = nullptr;
    QLabel *m_descLabel = nullptr;
    QPushButton *m_chatBtn = nullptr;
};

#endif // CONTACTSPANE_H
