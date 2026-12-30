#include "addfrienddialog.h"

#include "core/apiclient.h"
#include "core/contactrepository.h"
#include "widgets/inlinebanner.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QVBoxLayout>

AddFriendDialog::AddFriendDialog(ApiClient *api, ContactRepository *contacts, QWidget *parent)
    : QDialog(parent)
    , m_api(api)
    , m_contacts(contacts)
{
    setWindowTitle(QStringLiteral("查找并添加好友"));
    setMinimumSize(460, 440);
    resize(480, 460);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);

    auto *searchRow = new QHBoxLayout();
    searchRow->setSpacing(8);
    m_keywordEdit = new QLineEdit(this);
    m_keywordEdit->setPlaceholderText(QStringLiteral("输入用户名或邮箱关键词"));
    m_keywordEdit->setFixedHeight(36);

    m_searchBtn = new QPushButton(QStringLiteral("查找"), this);
    m_searchBtn->setProperty("role", QStringLiteral("primary"));
    m_searchBtn->setFixedSize(76, 36);
    m_searchBtn->setCursor(Qt::PointingHandCursor);
    searchRow->addWidget(m_keywordEdit, 1);
    searchRow->addWidget(m_searchBtn);
    root->addLayout(searchRow);

    m_greetingEdit = new QLineEdit(this);
    m_greetingEdit->setPlaceholderText(QStringLiteral("申请附言（可选，例如：你好，我是...）"));
    m_greetingEdit->setFixedHeight(34);
    root->addWidget(m_greetingEdit);

    m_banner = new InlineBanner(this);
    root->addWidget(m_banner);

    m_resultList = new QListWidget(this);
    m_resultList->setSpacing(6);
    m_resultList->setSelectionMode(QAbstractItemView::NoSelection);
    root->addWidget(m_resultList, 1);

    connect(m_searchBtn, &QPushButton::clicked, this, &AddFriendDialog::onSearchClicked);
    connect(m_keywordEdit, &QLineEdit::returnPressed, this, &AddFriendDialog::onSearchClicked);
}

void AddFriendDialog::onSearchClicked()
{
    if (!m_api) return;
    const QString kw = m_keywordEdit->text().trimmed();
    if (kw.isEmpty()) {
        m_banner->showMessage(QStringLiteral("请输入用户名或邮箱关键词"), InlineBanner::Severity::Warning);
        return;
    }

    m_banner->clear();
    m_searchBtn->setEnabled(false);
    QPointer<AddFriendDialog> self(this);
    m_api->searchFriends(kw, [self](bool ok, const QList<FriendUser> &users, const QString &err) {
        if (!self) return;
        self->m_searchBtn->setEnabled(true);
        if (!ok) {
            self->m_banner->showMessage(err.isEmpty() ? QStringLiteral("搜索失败") : err,
                                        InlineBanner::Severity::Error);
            return;
        }
        self->renderResults(users);
        if (users.isEmpty()) {
            self->m_banner->showMessage(QStringLiteral("未找到匹配的用户，请尝试其他关键词"),
                                        InlineBanner::Severity::Info);
        }
    });
}

void AddFriendDialog::renderResults(const QList<FriendUser> &users)
{
    m_resultList->clear();
    const int myUid = m_api ? m_api->currentUid() : 0;

    for (const FriendUser &u : users) {
        auto *item = new QListWidgetItem(m_resultList);
        auto *card = new QFrame(m_resultList);
        card->setObjectName(QStringLiteral("RequestCard"));
        auto *lay = new QHBoxLayout(card);
        lay->setContentsMargins(12, 10, 12, 10);
        lay->setSpacing(12);

        auto *avatar = new QLabel(card);
        avatar->setFixedSize(40, 40);
        const QString disp = u.displayName();
        if (m_contacts) {
            avatar->setPixmap(m_contacts->avatarPixmap(u.uid, disp, 40, devicePixelRatioF()));
        }

        auto *info = new QVBoxLayout();
        info->setSpacing(2);
        auto *nameLbl = new QLabel(QStringLiteral("%1  (UID: %2)").arg(disp).arg(u.uid), card);
        QFont nf = nameLbl->font();
        nf.setWeight(QFont::DemiBold);
        nameLbl->setFont(nf);
        auto *emailLbl = new QLabel(
            u.email.isEmpty() ? QStringLiteral("暂无邮箱") : u.email, card);
        emailLbl->setProperty("role", QStringLiteral("subtitle"));
        info->addWidget(nameLbl);
        info->addWidget(emailLbl);

        QPushButton *actionBtn = new QPushButton(card);
        actionBtn->setFixedSize(84, 32);

        if (u.uid == myUid) {
            actionBtn->setText(QStringLiteral("我自己"));
            actionBtn->setProperty("role", QStringLiteral("secondary"));
            actionBtn->setEnabled(false);
        } else if (u.isFriend) {
            actionBtn->setText(QStringLiteral("已是好友"));
            actionBtn->setProperty("role", QStringLiteral("secondary"));
            actionBtn->setEnabled(false);
        } else {
            actionBtn->setText(QStringLiteral("加为好友"));
            actionBtn->setProperty("role", QStringLiteral("primary"));
            actionBtn->setCursor(Qt::PointingHandCursor);
            connect(actionBtn, &QPushButton::clicked, this, [this, u, actionBtn]() {
                if (!m_api) return;
                actionBtn->setEnabled(false);
                actionBtn->setText(QStringLiteral("发送中..."));
                QPointer<AddFriendDialog> self(this);
                QPointer<QPushButton> btnGuard(actionBtn);
                m_api->sendFriendRequest(
                    u.uid, m_greetingEdit->text().trimmed(),
                    [self, btnGuard](bool ok, const QString &err) {
                        if (!self) return;
                        if (ok) {
                            if (btnGuard) {
                                btnGuard->setText(QStringLiteral("已申请"));
                                btnGuard->setProperty("role", QStringLiteral("secondary"));
                            }
                            self->m_banner->showMessage(QStringLiteral("好友申请已发送"),
                                                        InlineBanner::Severity::Success, 3500);
                        } else {
                            if (btnGuard) {
                                btnGuard->setEnabled(true);
                                btnGuard->setText(QStringLiteral("加为好友"));
                            }
                            self->m_banner->showMessage(
                                err.isEmpty() ? QStringLiteral("发送申请失败") : err,
                                InlineBanner::Severity::Error);
                        }
                    });
            });
        }

        lay->addWidget(avatar);
        lay->addLayout(info, 1);
        lay->addWidget(actionBtn);

        item->setSizeHint(QSize(0, 66));
        m_resultList->addItem(item);
        m_resultList->setItemWidget(item, card);
    }
}
