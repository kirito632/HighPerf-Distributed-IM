#include "mainwindow.h"

#include "addfrienddialog.h"
#include "chatpane.h"
#include "contactspane.h"
#include "core/apiclient.h"
#include "core/chatcontroller.h"
#include "core/contactrepository.h"
#include "core/tcpclient.h"
#include "core/thememanager.h"
#include "models/messagelistmodel.h"
#include "models/sessionitemdelegate.h"
#include "models/sessionlistmodel.h"
#include "widgets/inlinebanner.h"
#include "widgets/sidebarbutton.h"

#include <QCursor>
#include <QHBoxLayout>
#include <QMenu>
#include <QVBoxLayout>

MainWindow::MainWindow(ApiClient *api, TcpClient *tcp, ContactRepository *contacts,
                       ChatController *chatController, SessionListModel *sessionModel,
                       MessageListModel *messageModel, ThemeManager *theme,
                       QWidget *parent)
    : QMainWindow(parent)
    , m_api(api)
    , m_tcp(tcp)
    , m_contacts(contacts)
    , m_chatController(chatController)
    , m_sessionModel(sessionModel)
    , m_messageModel(messageModel)
    , m_theme(theme)
{
    setWindowTitle(QStringLiteral("IM 桌面客户端"));
    setMinimumSize(900, 600);
    resize(1080, 720);

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("MainWindowCentral"));
    auto *rootLay = new QHBoxLayout(central);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    QWidget *navRail = buildNavRail();
    auto *splitter = new QSplitter(Qt::Horizontal, central);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(1);
    splitter->addWidget(buildMiddlePane());
    splitter->addWidget(buildRightWorkspace());
    splitter->setSizes({280, 736});
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);

    rootLay->addWidget(navRail);
    rootLay->addWidget(splitter, 1);
    setCentralWidget(central);

    // 永久信号绑定（彻底废除动态 disconnect/connect lambda）
    connect(m_chatPane, &ChatPane::sigSendTextRequested,
            m_chatController, &ChatController::sendTextMessage);
    connect(m_chatPane, &ChatPane::sigRetryMessageRequested,
            m_chatController, &ChatController::retryMessage);
    connect(m_chatPane, &ChatPane::sigDeleteMessageRequested,
            m_chatController, &ChatController::deleteLocalMessage);
    connect(m_chatPane, &ChatPane::sigLoadOlderHistoryRequested,
            m_chatController, &ChatController::loadOlderHistory);
    connect(m_chatPane, &ChatPane::sigDraftChanged,
            m_chatController, &ChatController::saveDraft);

    connect(m_chatController, &ChatController::sigIncomingMessagesForActiveChat,
            m_chatPane, &ChatPane::onIncomingMessagesAppended);
    connect(m_chatController, &ChatController::sigUserMessageFeedback,
            m_chatPane, &ChatPane::showFeedback);
    connect(m_chatController, &ChatController::sigActiveConversationChanged,
            this, [this](int peerUid) {
                if (peerUid <= 0 && m_rightStack->currentWidget() == m_chatPane) {
                    m_rightStack->setCurrentWidget(m_emptyPage);
                }
            });

    connect(m_sessionModel, &SessionListModel::sigTotalUnreadChanged,
            m_navChatBtn, &SidebarButton::setBadgeCount);

    connect(m_contacts, &ContactRepository::sigSelfUpdated, this, &MainWindow::refreshSelfAvatar);
    connect(m_contacts, &ContactRepository::sigFriendsChanged, this, &MainWindow::rebuildContactsList);
    connect(m_contacts, &ContactRepository::sigFriendRequestsChanged, this, [this]() {
        m_navContactsBtn->setRedDot(m_contacts->pendingRequestCount() > 0);
        rebuildContactsList();
    });

    connect(m_requestsPage, &FriendRequestsPage::sigReplyRequest, this,
            [this](int fromUid, bool agree) {
                if (!m_api) return;
                m_api->replyFriendRequest(fromUid, agree, [this](bool ok, const QString &err) {
                    if (ok) {
                        m_chatController->refreshContactsAndRequests();
                    } else {
                        // 失败时重绘恢复同意/拒绝按钮可点击态
                        if (m_requestsPage) m_requestsPage->refreshRequests();
                        if (!err.isEmpty()) {
                            m_connBanner->showMessage(err, InlineBanner::Severity::Error, 4000);
                        }
                    }
                });
            });

    connect(m_profilePage, &ContactProfilePage::sigStartChat, this, &MainWindow::openChatWithPeer);

    if (m_tcp) {
        connect(m_tcp, &TcpClient::sigStateChanged, this, &MainWindow::onTcpStateChanged);
        connect(m_tcp, &TcpClient::sigReconnectNeedsRelogin, this, [this](const QString &reason) {
            m_connBanner->showMessage(reason, InlineBanner::Severity::Warning);
        });
    }

    if (m_theme) {
        connect(m_theme, &ThemeManager::sigThemeChanged, this, [this](AppTheme t) {
            m_navThemeBtn->setIcon(QIcon(t == AppTheme::Dark ? QStringLiteral(":/icons/sun.svg")
                                                             : QStringLiteral(":/icons/moon.svg")));
            m_sessionListView->viewport()->update();
        });
    }
}

void MainWindow::onSessionActivated()
{
    refreshSelfAvatar();
    rebuildContactsList();
    m_navChatBtn->setChecked(true);
    onNavModeChanged(0);
    m_rightStack->setCurrentWidget(m_emptyPage);
    onTcpStateChanged(m_tcp ? m_tcp->state() : TcpState::Ready, 0);
}

QWidget *MainWindow::buildNavRail()
{
    auto *rail = new QWidget(this);
    rail->setObjectName(QStringLiteral("NavRail"));
    rail->setFixedWidth(64);

    auto *lay = new QVBoxLayout(rail);
    lay->setContentsMargins(10, 16, 10, 16);
    lay->setSpacing(12);
    lay->setAlignment(Qt::AlignHCenter);

    m_selfAvatarBtn = new QPushButton(rail);
    m_selfAvatarBtn->setFixedSize(40, 40);
    m_selfAvatarBtn->setIconSize(QSize(40, 40));
    m_selfAvatarBtn->setFlat(true);
    m_selfAvatarBtn->setCursor(Qt::PointingHandCursor);
    m_selfAvatarBtn->setStyleSheet(QStringLiteral("QPushButton { border: none; background: transparent; }"));
    connect(m_selfAvatarBtn, &QPushButton::clicked, this, &MainWindow::showAccountMenu);

    m_navChatBtn = new SidebarButton(QStringLiteral(":/icons/chat.svg"),
                                     QStringLiteral("会话消息"), m_theme, rail);
    m_navContactsBtn = new SidebarButton(QStringLiteral(":/icons/contacts.svg"),
                                         QStringLiteral("通讯录"), m_theme, rail);
    m_navChatBtn->setChecked(true);

    m_navGroup = new QButtonGroup(this);
    m_navGroup->setExclusive(true);
    m_navGroup->addButton(m_navChatBtn, 0);
    m_navGroup->addButton(m_navContactsBtn, 1);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    connect(m_navGroup, &QButtonGroup::idClicked, this, &MainWindow::onNavModeChanged);
#else
    connect(m_navGroup, QOverload<int>::of(&QButtonGroup::buttonClicked),
            this, &MainWindow::onNavModeChanged);
#endif

    m_navAddFriendBtn = new QPushButton(rail);
    m_navAddFriendBtn->setProperty("role", QStringLiteral("iconBtn"));
    m_navAddFriendBtn->setFixedSize(40, 40);
    m_navAddFriendBtn->setIcon(QIcon(QStringLiteral(":/icons/add_friend.svg")));
    m_navAddFriendBtn->setIconSize(QSize(20, 20));
    m_navAddFriendBtn->setToolTip(QStringLiteral("添加好友"));
    m_navAddFriendBtn->setCursor(Qt::PointingHandCursor);
    connect(m_navAddFriendBtn, &QPushButton::clicked, this, &MainWindow::onAddFriendClicked);

    m_navThemeBtn = new QPushButton(rail);
    m_navThemeBtn->setProperty("role", QStringLiteral("iconBtn"));
    m_navThemeBtn->setFixedSize(40, 40);
    m_navThemeBtn->setIcon(QIcon((m_theme && m_theme->isDark())
                                     ? QStringLiteral(":/icons/sun.svg")
                                     : QStringLiteral(":/icons/moon.svg")));
    m_navThemeBtn->setIconSize(QSize(20, 20));
    m_navThemeBtn->setToolTip(QStringLiteral("切换浅色 / 深色主题"));
    m_navThemeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_navThemeBtn, &QPushButton::clicked, this, [this]() {
        if (m_theme) m_theme->toggleTheme();
    });

    m_navSettingsBtn = new QPushButton(rail);
    m_navSettingsBtn->setProperty("role", QStringLiteral("iconBtn"));
    m_navSettingsBtn->setFixedSize(40, 40);
    m_navSettingsBtn->setIcon(QIcon(QStringLiteral(":/icons/settings.svg")));
    m_navSettingsBtn->setIconSize(QSize(20, 20));
    m_navSettingsBtn->setToolTip(QStringLiteral("账号与设置"));
    m_navSettingsBtn->setCursor(Qt::PointingHandCursor);
    connect(m_navSettingsBtn, &QPushButton::clicked, this, &MainWindow::showAccountMenu);

    lay->addWidget(m_selfAvatarBtn, 0, Qt::AlignHCenter);
    lay->addSpacing(6);
    lay->addWidget(m_navChatBtn, 0, Qt::AlignHCenter);
    lay->addWidget(m_navContactsBtn, 0, Qt::AlignHCenter);
    lay->addStretch();
    lay->addWidget(m_navAddFriendBtn, 0, Qt::AlignHCenter);
    lay->addWidget(m_navThemeBtn, 0, Qt::AlignHCenter);
    lay->addWidget(m_navSettingsBtn, 0, Qt::AlignHCenter);
    return rail;
}

QWidget *MainWindow::buildMiddlePane()
{
    auto *pane = new QWidget(this);
    pane->setObjectName(QStringLiteral("MiddlePane"));
    pane->setMinimumWidth(240);
    pane->setMaximumWidth(360);

    auto *lay = new QVBoxLayout(pane);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // 顶部搜索框 + 快捷加好友按钮
    auto *header = new QWidget(pane);
    header->setObjectName(QStringLiteral("MiddleHeader"));
    header->setFixedHeight(56);
    auto *hLay = new QHBoxLayout(header);
    hLay->setContentsMargins(12, 10, 12, 10);
    hLay->setSpacing(8);

    m_searchEdit = new QLineEdit(header);
    m_searchEdit->setObjectName(QStringLiteral("SearchInput"));
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索联系人或消息..."));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFixedHeight(34);

    auto *quickAddBtn = new QPushButton(QStringLiteral("+"), header);
    quickAddBtn->setObjectName(QStringLiteral("QuickAddBtn"));
    quickAddBtn->setFixedSize(34, 34);
    quickAddBtn->setToolTip(QStringLiteral("查找并添加好友"));
    quickAddBtn->setCursor(Qt::PointingHandCursor);
    connect(quickAddBtn, &QPushButton::clicked, this, &MainWindow::onAddFriendClicked);

    hLay->addWidget(m_searchEdit, 1);
    hLay->addWidget(quickAddBtn);
    lay->addWidget(header);

    // TCP 断线重连非阻塞黄条
    m_connBanner = new InlineBanner(pane);
    lay->addWidget(m_connBanner);

    m_middleStack = new QStackedWidget(pane);

    // Page 0: 虚拟化最近会话列表
    m_sessionProxy = new SessionFilterProxyModel(this);
    m_sessionProxy->setSourceModel(m_sessionModel);

    m_sessionListView = new QListView(m_middleStack);
    m_sessionListView->setObjectName(QStringLiteral("SessionListView"));
    m_sessionListView->setModel(m_sessionProxy);
    m_sessionDelegate = new SessionItemDelegate(m_contacts, m_theme, m_sessionListView);
    m_sessionListView->setItemDelegate(m_sessionDelegate);
    m_sessionListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_sessionListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sessionListView->setMouseTracking(true);
    m_sessionListView->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &kw) {
        m_sessionProxy->setKeyword(kw);
        rebuildContactsList();
    });
    connect(m_sessionListView, &QListView::clicked, this, &MainWindow::onSessionClicked);
    connect(m_sessionListView, &QListView::customContextMenuRequested,
            this, &MainWindow::onSessionContextMenu);

    // Page 1: 通讯录列表（新朋友申请入口 + 我的好友）
    m_contactsListWidget = new QListWidget(m_middleStack);
    m_contactsListWidget->setSpacing(2);
    m_contactsListWidget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_contactsListWidget, &QListWidget::itemClicked,
            this, &MainWindow::onContactListItemClicked);

    m_middleStack->addWidget(m_sessionListView);
    m_middleStack->addWidget(m_contactsListWidget);
    lay->addWidget(m_middleStack, 1);

    return pane;
}

QWidget *MainWindow::buildRightWorkspace()
{
    m_rightStack = new QStackedWidget(this);

    m_emptyPage = buildEmptyStatePage();
    m_chatPane = new ChatPane(m_contacts, m_theme, m_messageModel, m_rightStack);
    m_requestsPage = new FriendRequestsPage(m_contacts, m_rightStack);
    m_profilePage = new ContactProfilePage(m_contacts, m_rightStack);

    m_rightStack->addWidget(m_emptyPage);
    m_rightStack->addWidget(m_chatPane);
    m_rightStack->addWidget(m_requestsPage);
    m_rightStack->addWidget(m_profilePage);
    m_rightStack->setCurrentWidget(m_emptyPage);

    return m_rightStack;
}

QWidget *MainWindow::buildEmptyStatePage()
{
    auto *page = new QWidget(this);
    page->setObjectName(QStringLiteral("EmptyStatePage"));
    auto *lay = new QVBoxLayout(page);
    lay->setAlignment(Qt::AlignCenter);
    lay->setSpacing(8);

    auto *logo = new QLabel(QStringLiteral("IM"), page);
    logo->setFixedSize(56, 56);
    logo->setAlignment(Qt::AlignCenter);
    logo->setStyleSheet(QStringLiteral(
        "background-color: #2563EB; color: #FFFFFF; border-radius: 16px; font-size: 22px; font-weight: 700;"));

    auto *title = new QLabel(QStringLiteral("选择一个会话开始聊天"), page);
    title->setProperty("role", QStringLiteral("title"));
    title->setAlignment(Qt::AlignCenter);

    auto *sub = new QLabel(QStringLiteral("或点击左侧通讯录 / 右上 + 号添加好友"), page);
    sub->setProperty("role", QStringLiteral("subtitle"));
    sub->setAlignment(Qt::AlignCenter);

    lay->addWidget(logo, 0, Qt::AlignHCenter);
    lay->addWidget(title);
    lay->addWidget(sub);
    return page;
}

void MainWindow::onNavModeChanged(int mode)
{
    m_middleStack->setCurrentIndex(mode);
    if (mode == 1 && m_chatController) {
        m_chatController->refreshContactsAndRequests();
    }
}

void MainWindow::onSessionClicked(const QModelIndex &proxyIndex)
{
    if (!proxyIndex.isValid()) return;
    const int peerUid = proxyIndex.data(SessionListModel::PeerUidRole).toInt();
    openChatWithPeer(peerUid);
}

void MainWindow::onSessionContextMenu(const QPoint &pos)
{
    if (!m_sessionListView || !m_chatController) return;
    const QModelIndex proxyIdx = m_sessionListView->indexAt(pos);
    if (!proxyIdx.isValid()) return;

    const int peerUid = proxyIdx.data(SessionListModel::PeerUidRole).toInt();
    const bool isPinned = proxyIdx.data(SessionListModel::IsPinnedRole).toBool();
    const int unread = proxyIdx.data(SessionListModel::UnreadCountRole).toInt();

    QMenu menu(this);
    QAction *actPin = menu.addAction(isPinned ? QStringLiteral("取消置顶")
                                              : QStringLiteral("置顶会话"));
    QAction *actRead = (unread > 0) ? menu.addAction(QStringLiteral("标为已读")) : nullptr;
    menu.addSeparator();
    QAction *actRemove = menu.addAction(QStringLiteral("从会话列表移除"));

    QAction *chosen = menu.exec(m_sessionListView->viewport()->mapToGlobal(pos));
    if (!chosen) return;
    if (chosen == actPin) {
        m_chatController->setConversationPinned(peerUid, !isPinned);
    } else if (chosen == actRead) {
        m_chatController->markConversationRead(peerUid);
    } else if (chosen == actRemove) {
        m_chatController->removeConversation(peerUid);
    }
}

void MainWindow::openChatWithPeer(int peerUid)
{
    if (peerUid <= 0 || !m_chatController) return;

    m_navChatBtn->setChecked(true);
    m_middleStack->setCurrentIndex(0);

    m_chatController->openConversation(peerUid);
    const ConversationInfo conv = m_sessionModel->conversationForPeer(peerUid);
    m_chatPane->bindConversation(peerUid, conv.draft_text);
    m_rightStack->setCurrentWidget(m_chatPane);

    // 同步高亮中栏会话选中行
    const int srcRow = m_sessionModel->rowForPeer(peerUid);
    if (srcRow >= 0) {
        const QModelIndex proxyIdx = m_sessionProxy->mapFromSource(m_sessionModel->index(srcRow));
        if (proxyIdx.isValid()) {
            m_sessionListView->setCurrentIndex(proxyIdx);
        }
    }
}

void MainWindow::rebuildContactsList()
{
    if (!m_contactsListWidget || !m_contacts) return;
    m_contactsListWidget->clear();

    const QString kw = m_searchEdit ? m_searchEdit->text().trimmed() : QString();

    // 1. 新朋友申请入口
    const int reqCount = m_contacts->pendingRequestCount();
    auto *reqItem = new QListWidgetItem(
        reqCount > 0 ? QStringLiteral("新朋友申请  (%1 待处理)").arg(reqCount)
                     : QStringLiteral("新朋友申请"),
        m_contactsListWidget);
    reqItem->setData(Qt::UserRole, QStringLiteral("requests"));
    reqItem->setIcon(QIcon(QStringLiteral(":/icons/add_friend.svg")));
    reqItem->setSizeHint(QSize(0, 48));

    // 2. 分组标题
    auto *hdr = new QListWidgetItem(QStringLiteral("我的好友 (%1)").arg(m_contacts->friends().size()),
                                    m_contactsListWidget);
    hdr->setFlags(Qt::NoItemFlags);
    hdr->setSizeHint(QSize(0, 30));

    // 3. 好友列表
    for (const FriendUser &u : m_contacts->friends()) {
        const QString disp = u.displayName();
        if (!kw.isEmpty() && !disp.contains(kw, Qt::CaseInsensitive) &&
            !u.name.contains(kw, Qt::CaseInsensitive) &&
            !u.email.contains(kw, Qt::CaseInsensitive)) {
            continue;
        }
        auto *it = new QListWidgetItem(disp, m_contactsListWidget);
        it->setData(Qt::UserRole, QStringLiteral("friend"));
        it->setData(Qt::UserRole + 1, u.uid);
        it->setIcon(QIcon(m_contacts->avatarPixmap(u.uid, disp, 32, devicePixelRatioF())));
        it->setSizeHint(QSize(0, 48));
    }
}

void MainWindow::onContactListItemClicked(QListWidgetItem *item)
{
    if (!item) return;
    const QString type = item->data(Qt::UserRole).toString();
    if (type == QStringLiteral("requests")) {
        m_requestsPage->refreshRequests();
        m_rightStack->setCurrentWidget(m_requestsPage);
    } else if (type == QStringLiteral("friend")) {
        const int uid = item->data(Qt::UserRole + 1).toInt();
        m_profilePage->showUser(m_contacts->friendByUid(uid));
        m_rightStack->setCurrentWidget(m_profilePage);
    }
}

void MainWindow::onAddFriendClicked()
{
    // 使用异步模态 open() 取代阻塞嵌套事件循环的 exec()，避免后台登出销毁父窗口引发栈悬空
    auto *dlg = new AddFriendDialog(m_api, m_contacts, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setModal(true);
    connect(dlg, &QDialog::finished, this, [this](int) {
        if (m_chatController) {
            m_chatController->refreshContactsAndRequests();
        }
    });
    dlg->open();
}

void MainWindow::onTcpStateChanged(TcpState state, int attempt)
{
    if (m_chatPane) {
        m_chatPane->updateConnectionIndicator(state);
    }
    if (state == TcpState::Reconnecting) {
        m_connBanner->showMessage(
            QStringLiteral("连接已断开，正在重连 (第 %1 次)...").arg(qMax(1, attempt)),
            InlineBanner::Severity::Warning);
    } else if (state == TcpState::Ready) {
        m_connBanner->clear();
    } else if (state == TcpState::Disconnected) {
        m_connBanner->showMessage(QStringLiteral("已断开与聊天服务器的连接"),
                                  InlineBanner::Severity::Error);
    }
}

void MainWindow::refreshSelfAvatar()
{
    if (!m_contacts || !m_selfAvatarBtn) return;
    const FriendUser self = m_contacts->selfUser();
    const QString disp = self.displayName();
    m_selfAvatarBtn->setIcon(QIcon(m_contacts->avatarPixmap(self.uid, disp, 40, devicePixelRatioF())));
    m_selfAvatarBtn->setToolTip(QStringLiteral("%1 (UID: %2)").arg(disp).arg(self.uid));
    setWindowTitle(QStringLiteral("IM 桌面客户端 - %1").arg(disp));
}

void MainWindow::showAccountMenu()
{
    QMenu menu(this);
    const FriendUser self = m_contacts ? m_contacts->selfUser() : FriendUser{};
    QAction *infoAct = menu.addAction(
        QStringLiteral("%1  (UID: %2)").arg(self.displayName()).arg(self.uid));
    infoAct->setEnabled(false);
    menu.addSeparator();

    QAction *themeAct = menu.addAction(
        (m_theme && m_theme->isDark()) ? QStringLiteral("切换浅色主题")
                                       : QStringLiteral("切换深色主题"));
    QAction *logoutAct = menu.addAction(QIcon(QStringLiteral(":/icons/logout.svg")),
                                        QStringLiteral("退出登录 / 切换账号"));

    QAction *chosen = menu.exec(QCursor::pos());
    if (!chosen) return;
    if (chosen == themeAct && m_theme) {
        m_theme->toggleTheme();
    } else if (chosen == logoutAct) {
        emit sigLogoutRequested(QString());
    }
}
