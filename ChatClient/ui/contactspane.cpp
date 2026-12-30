#include "contactspane.h"

#include "core/contactrepository.h"

#include <QFrame>
#include <QHBoxLayout>

FriendRequestsPage::FriendRequestsPage(ContactRepository *contacts, QWidget *parent)
    : QWidget(parent)
    , m_contacts(contacts)
{
    setObjectName(QStringLiteral("ContactsPage"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *header = new QWidget(this);
    header->setObjectName(QStringLiteral("ContactsHeader"));
    header->setFixedHeight(56);
    auto *hLay = new QHBoxLayout(header);
    hLay->setContentsMargins(20, 0, 20, 0);
    auto *title = new QLabel(QStringLiteral("新朋友申请"), header);
    QFont tf = title->font();
    tf.setPixelSize(15);
    tf.setWeight(QFont::DemiBold);
    title->setFont(tf);
    hLay->addWidget(title);
    hLay->addStretch();
    root->addWidget(header);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    m_listContainer = new QWidget(scroll);
    m_listLayout = new QVBoxLayout(m_listContainer);
    m_listLayout->setContentsMargins(20, 16, 20, 16);
    m_listLayout->setSpacing(10);
    m_listLayout->addStretch();

    scroll->setWidget(m_listContainer);
    root->addWidget(scroll, 1);

    if (m_contacts) {
        connect(m_contacts, &ContactRepository::sigFriendRequestsChanged,
                this, &FriendRequestsPage::refreshRequests);
    }
}

void FriendRequestsPage::refreshRequests()
{
    while (m_listLayout->count() > 1) {
        QLayoutItem *it = m_listLayout->takeAt(0);
        if (it->widget()) it->widget()->deleteLater();
        delete it;
    }

    const QList<FriendRequest> reqs = m_contacts ? m_contacts->friendRequests() : QList<FriendRequest>{};
    if (reqs.isEmpty()) {
        auto *empty = new QLabel(QStringLiteral("暂无待处理的好友申请"), m_listContainer);
        empty->setProperty("role", QStringLiteral("subtitle"));
        empty->setAlignment(Qt::AlignCenter);
        empty->setContentsMargins(0, 48, 0, 0);
        m_listLayout->insertWidget(0, empty);
        return;
    }

    int pos = 0;
    for (const FriendRequest &req : reqs) {
        auto *card = new QFrame(m_listContainer);
        card->setObjectName(QStringLiteral("RequestCard"));
        auto *lay = new QHBoxLayout(card);
        lay->setContentsMargins(14, 12, 14, 12);
        lay->setSpacing(12);

        auto *avatar = new QLabel(card);
        avatar->setFixedSize(44, 44);
        const QString disp = req.displayName();
        if (m_contacts) {
            avatar->setPixmap(m_contacts->avatarPixmap(req.uid, disp, 44, devicePixelRatioF()));
        }

        auto *info = new QVBoxLayout();
        info->setSpacing(3);
        auto *nameLbl = new QLabel(QStringLiteral("%1  (UID: %2)").arg(disp).arg(req.uid), card);
        QFont nf = nameLbl->font();
        nf.setWeight(QFont::DemiBold);
        nameLbl->setFont(nf);

        const QString descText = req.desc.trimmed().isEmpty()
                                     ? QStringLiteral("请求添加你为好友")
                                     : QStringLiteral("附言：%1").arg(req.desc.trimmed());
        auto *descLbl = new QLabel(descText, card);
        descLbl->setProperty("role", QStringLiteral("subtitle"));
        descLbl->setWordWrap(true);
        info->addWidget(nameLbl);
        info->addWidget(descLbl);

        auto *agreeBtn = new QPushButton(QStringLiteral("同意"), card);
        agreeBtn->setProperty("role", QStringLiteral("primary"));
        agreeBtn->setFixedSize(68, 32);
        agreeBtn->setCursor(Qt::PointingHandCursor);

        auto *rejectBtn = new QPushButton(QStringLiteral("拒绝"), card);
        rejectBtn->setProperty("role", QStringLiteral("secondary"));
        rejectBtn->setFixedSize(68, 32);
        rejectBtn->setCursor(Qt::PointingHandCursor);

        connect(agreeBtn, &QPushButton::clicked, this, [this, req, agreeBtn, rejectBtn]() {
            agreeBtn->setEnabled(false);
            rejectBtn->setEnabled(false);
            emit sigReplyRequest(req.uid, true);
        });
        connect(rejectBtn, &QPushButton::clicked, this, [this, req, agreeBtn, rejectBtn]() {
            agreeBtn->setEnabled(false);
            rejectBtn->setEnabled(false);
            emit sigReplyRequest(req.uid, false);
        });

        lay->addWidget(avatar);
        lay->addLayout(info, 1);
        lay->addWidget(agreeBtn);
        lay->addWidget(rejectBtn);

        m_listLayout->insertWidget(pos++, card);
    }
}

ContactProfilePage::ContactProfilePage(ContactRepository *contacts, QWidget *parent)
    : QWidget(parent)
    , m_contacts(contacts)
{
    setObjectName(QStringLiteral("ContactsPage"));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(32, 48, 32, 32);
    outer->setAlignment(Qt::AlignTop | Qt::AlignHCenter);

    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("ProfileCard"));
    card->setFixedWidth(380);
    auto *lay = new QVBoxLayout(card);
    lay->setContentsMargins(28, 28, 28, 28);
    lay->setSpacing(12);

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(14);
    m_avatarLabel = new QLabel(card);
    m_avatarLabel->setFixedSize(56, 56);

    auto *titleBox = new QVBoxLayout();
    titleBox->setSpacing(4);
    m_nameLabel = new QLabel(card);
    m_nameLabel->setProperty("role", QStringLiteral("title"));
    m_uidLabel = new QLabel(card);
    m_uidLabel->setProperty("role", QStringLiteral("subtitle"));
    titleBox->addWidget(m_nameLabel);
    titleBox->addWidget(m_uidLabel);

    topRow->addWidget(m_avatarLabel);
    topRow->addLayout(titleBox, 1);
    lay->addLayout(topRow);

    m_emailLabel = new QLabel(card);
    m_emailLabel->setProperty("role", QStringLiteral("subtitle"));
    m_descLabel = new QLabel(card);
    m_descLabel->setWordWrap(true);
    lay->addWidget(m_emailLabel);
    lay->addWidget(m_descLabel);

    lay->addSpacing(8);
    m_chatBtn = new QPushButton(QStringLiteral("发消息"), card);
    m_chatBtn->setProperty("role", QStringLiteral("primary"));
    m_chatBtn->setFixedHeight(38);
    m_chatBtn->setCursor(Qt::PointingHandCursor);
    connect(m_chatBtn, &QPushButton::clicked, this, [this]() {
        if (m_uid > 0) emit sigStartChat(m_uid);
    });
    lay->addWidget(m_chatBtn);

    outer->addWidget(card);
}

void ContactProfilePage::showUser(const FriendUser &user)
{
    m_uid = user.uid;
    const QString disp = user.displayName();
    m_nameLabel->setText(disp);
    m_uidLabel->setText(QStringLiteral("UID: %1 · 账号: %2").arg(user.uid).arg(user.name));
    m_emailLabel->setText(QStringLiteral("邮箱：%1")
                              .arg(user.email.isEmpty() ? QStringLiteral("未填写") : user.email));
    m_descLabel->setText(user.desc.trimmed().isEmpty()
                             ? QStringLiteral("暂无个性签名")
                             : user.desc.trimmed());
    if (m_contacts) {
        m_avatarLabel->setPixmap(m_contacts->avatarPixmap(user.uid, disp, 56, devicePixelRatioF()));
    }
}
