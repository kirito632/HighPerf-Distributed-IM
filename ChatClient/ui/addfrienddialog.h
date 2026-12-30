#ifndef ADDFRIENDDIALOG_H
#define ADDFRIENDDIALOG_H

#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>

#include "global.h"

class ApiClient;
class ContactRepository;
class InlineBanner;

class AddFriendDialog : public QDialog
{
    Q_OBJECT
public:
    AddFriendDialog(ApiClient *api, ContactRepository *contacts, QWidget *parent = nullptr);

private slots:
    void onSearchClicked();

private:
    void renderResults(const QList<FriendUser> &users);

    ApiClient *m_api = nullptr;
    ContactRepository *m_contacts = nullptr;

    QLineEdit *m_keywordEdit = nullptr;
    QLineEdit *m_greetingEdit = nullptr;
    QPushButton *m_searchBtn = nullptr;
    InlineBanner *m_banner = nullptr;
    QListWidget *m_resultList = nullptr;
};

#endif // ADDFRIENDDIALOG_H
