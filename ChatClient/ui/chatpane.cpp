#include "chatpane.h"

#include "core/chatcontroller.h"
#include "core/contactrepository.h"
#include "core/thememanager.h"
#include "models/messageitemdelegate.h"
#include "models/messagelistmodel.h"
#include "widgets/emojipicker.h"
#include "widgets/inlinebanner.h"

#include <QAbstractItemView>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPersistentModelIndex>
#include <QScrollBar>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

ChatInputEdit::ChatInputEdit(QWidget *parent)
    : QPlainTextEdit(parent)
{
    setObjectName(QStringLiteral("ChatInputEdit"));
    setPlaceholderText(QStringLiteral("输入消息，按 Enter 发送，Shift+Enter 换行..."));
    setMinimumHeight(74);
    setMaximumHeight(132);
}

void ChatInputEdit::keyPressEvent(QKeyEvent *e)
{
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) &&
        !(e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier))) {
        e->accept();
        emit sigSendRequested();
        return;
    }
    QPlainTextEdit::keyPressEvent(e);
}

VirtualMessageListView::VirtualMessageListView(QWidget *parent)
    : QListView(parent)
{
    setObjectName(QStringLiteral("MessageListView"));
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setLayoutMode(QListView::Batched);
    setBatchSize(40);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setMouseTracking(true);
    setSpacing(2);

    m_resizeThrottle.setSingleShot(true);
    m_resizeThrottle.setInterval(16);
    connect(&m_resizeThrottle, &QTimer::timeout, this, [this]() {
        scheduleDelayedItemsLayout();
    });
}

void VirtualMessageListView::setMessageDelegate(MessageItemDelegate *delegate)
{
    m_msgDelegate = delegate;
    setItemDelegate(delegate);
}

void VirtualMessageListView::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    if (m_msgDelegate && viewport()) {
        // 与 QListView ListMode 下 visualRect(idx).width() == viewport()->width() 严格一致
        if (m_msgDelegate->handleViewportWidthChanged(viewport()->width())) {
            m_resizeThrottle.start();
        }
    }
}

void VirtualMessageListView::mouseMoveEvent(QMouseEvent *event)
{
    if (!indexAt(event->pos()).isValid() && viewport()) {
        viewport()->setCursor(Qt::ArrowCursor);
    }
    QListView::mouseMoveEvent(event);
}

void VirtualMessageListView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_msgDelegate) {
        const QModelIndex idx = indexAt(event->pos());
        if (idx.isValid()) {
            QStyleOptionViewItem opt;
            opt.initFrom(this);
            opt.rect = visualRect(idx);
            if (m_msgDelegate->isBubbleAt(idx, opt, event->pos())) {
                edit(idx);
                event->accept();
                return;
            }
        }
    }
    QListView::mouseDoubleClickEvent(event);
}

void VirtualMessageListView::leaveEvent(QEvent *event)
{
    if (viewport()) {
        viewport()->setCursor(Qt::ArrowCursor);
    }
    QListView::leaveEvent(event);
}

void VirtualMessageListView::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Copy)) {
        emit sigCopySelectedRequested();
        event->accept();
        return;
    }
    QListView::keyPressEvent(event);
}

void VirtualMessageListView::contextMenuEvent(QContextMenuEvent *event)
{
    emit sigContextMenuAt(event->pos(), event->globalPos());
    event->accept();
}

ChatPane::ChatPane(ContactRepository *contacts, ThemeManager *theme,
                   MessageListModel *model, QWidget *parent)
    : QWidget(parent)
    , m_contacts(contacts)
    , m_theme(theme)
    , m_model(model)
{
    setObjectName(QStringLiteral("ChatPane"));

    auto *rootLay = new QVBoxLayout(this);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    // 1. 顶部扁平聊天栏 (56px)
    auto *header = new QWidget(this);
    header->setObjectName(QStringLiteral("ChatHeader"));
    header->setFixedHeight(56);
    auto *hLay = new QHBoxLayout(header);
    hLay->setContentsMargins(16, 8, 16, 8);
    hLay->setSpacing(12);

    m_avatarLabel = new QLabel(header);
    m_avatarLabel->setFixedSize(36, 36);

    auto *nameBox = new QVBoxLayout();
    nameBox->setContentsMargins(0, 0, 0, 0);
    nameBox->setSpacing(2);
    m_nameLabel = new QLabel(QStringLiteral("未选择会话"), header);
    QFont nf = m_nameLabel->font();
    nf.setPixelSize(14);
    nf.setWeight(QFont::DemiBold);
    m_nameLabel->setFont(nf);
    m_subLabel = new QLabel(header);
    m_subLabel->setProperty("role", QStringLiteral("subtitle"));
    nameBox->addWidget(m_nameLabel);
    nameBox->addWidget(m_subLabel);

    hLay->addWidget(m_avatarLabel);
    hLay->addLayout(nameBox, 1);
    rootLay->addWidget(header);

    // 非阻塞局部反馈横幅（如 16KB 长度超限或未连接提醒）
    m_feedbackBanner = new InlineBanner(this);
    rootLay->addWidget(m_feedbackBanner);

    // 2. 虚拟化消息流 (QListView + MessageItemDelegate)
    m_listView = new VirtualMessageListView(this);
    m_delegate = new MessageItemDelegate(m_contacts, m_theme, m_listView);
    m_listView->setMessageDelegate(m_delegate);
    m_listView->setModel(m_model);
    rootLay->addWidget(m_listView, 1);

    // 悬浮“↓ N 条新消息”胶囊
    m_newMsgPill = new QPushButton(m_listView);
    m_newMsgPill->setObjectName(QStringLiteral("NewMessagesPill"));
    m_newMsgPill->setCursor(Qt::PointingHandCursor);
    m_newMsgPill->setVisible(false);
    connect(m_newMsgPill, &QPushButton::clicked, this, [this]() {
        m_unreadWhileScrolledUp = 0;
        m_newMsgPill->setVisible(false);
        scrollToBottom();
    });

    // 3. 底部输入与发送区
    auto *composer = new QWidget(this);
    composer->setObjectName(QStringLiteral("ComposerArea"));
    auto *cLay = new QVBoxLayout(composer);
    cLay->setContentsMargins(14, 8, 14, 12);
    cLay->setSpacing(8);

    auto *toolbar = new QHBoxLayout();
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(8);

    m_emojiBtn = new QPushButton(composer);
    m_emojiBtn->setProperty("role", QStringLiteral("iconBtn"));
    m_emojiBtn->setIcon(QIcon(QStringLiteral(":/icons/emoji.svg")));
    m_emojiBtn->setIconSize(QSize(18, 18));
    m_emojiBtn->setFixedSize(30, 30);
    m_emojiBtn->setCursor(Qt::PointingHandCursor);
    m_emojiBtn->setToolTip(QStringLiteral("插入表情"));

    m_emojiPicker = new EmojiPicker(this);
    connect(m_emojiBtn, &QPushButton::clicked, this, [this]() {
        const QPoint p = m_emojiBtn->mapToGlobal(QPoint(0, -m_emojiPicker->sizeHint().height() - 6));
        m_emojiPicker->move(p);
        m_emojiPicker->show();
    });
    connect(m_emojiPicker, &EmojiPicker::sigEmojiSelected, this, [this](const QString &emoji) {
        m_inputEdit->insertPlainText(emoji);
        m_inputEdit->setFocus();
    });

    auto *hintLbl = new QLabel(QStringLiteral("Enter 发送 · Shift+Enter 换行"), composer);
    hintLbl->setProperty("role", QStringLiteral("subtitle"));

    toolbar->addWidget(m_emojiBtn);
    toolbar->addStretch();
    toolbar->addWidget(hintLbl);
    cLay->addLayout(toolbar);

    auto *inputRow = new QHBoxLayout();
    inputRow->setSpacing(10);
    m_inputEdit = new ChatInputEdit(composer);
    m_sendBtn = new QPushButton(QStringLiteral("发送"), composer);
    m_sendBtn->setProperty("role", QStringLiteral("primary"));
    m_sendBtn->setIcon(QIcon(QStringLiteral(":/icons/send.svg")));
    m_sendBtn->setIconSize(QSize(16, 16));
    m_sendBtn->setFixedSize(88, 38);
    m_sendBtn->setCursor(Qt::PointingHandCursor);

    inputRow->addWidget(m_inputEdit, 1);
    inputRow->addWidget(m_sendBtn, 0, Qt::AlignBottom);
    cLay->addLayout(inputRow);

    rootLay->addWidget(composer);

    // 信号连接
    connect(m_sendBtn, &QPushButton::clicked, this, &ChatPane::onSendClicked);
    connect(m_inputEdit, &ChatInputEdit::sigSendRequested, this, &ChatPane::onSendClicked);
    connect(m_inputEdit, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_peerUid > 0) {
            emit sigDraftChanged(m_peerUid, m_inputEdit->toPlainText());
        }
    });

    connect(m_listView->verticalScrollBar(), &QScrollBar::valueChanged,
            this, &ChatPane::onVerticalScrollChanged);
    connect(m_listView, &VirtualMessageListView::sigCopySelectedRequested,
            this, &ChatPane::onCopySelected);
    connect(m_listView, &VirtualMessageListView::sigContextMenuAt,
            this, &ChatPane::onContextMenuRequested);

    connect(m_delegate, &MessageItemDelegate::sigRetryRequested,
            this, &ChatPane::sigRetryMessageRequested);
    connect(m_delegate, &MessageItemDelegate::sigUrlHovered, this, [this](bool hovered) {
        m_listView->viewport()->setCursor(hovered ? Qt::PointingHandCursor : Qt::ArrowCursor);
    });

    if (m_contacts) {
        connect(m_contacts, &ContactRepository::sigFriendsChanged, this, &ChatPane::refreshHeader);
    }
    if (m_theme) {
        connect(m_theme, &ThemeManager::sigThemeChanged, this, [this]() {
            m_delegate->invalidateCache();
            m_listView->viewport()->update();
        });
    }
}

void ChatPane::bindConversation(int peerUid, const QString &draftText)
{
    m_peerUid = peerUid;
    m_unreadWhileScrolledUp = 0;
    m_newMsgPill->setVisible(false);
    m_feedbackBanner->clear();
    m_delegate->invalidateCache();

    refreshHeader();

    m_inputEdit->blockSignals(true);
    m_inputEdit->setPlainText(draftText);
    m_inputEdit->blockSignals(false);
    m_inputEdit->setFocus();

    QTimer::singleShot(0, this, &ChatPane::scrollToBottom);
}

QString ChatPane::currentDraftText() const
{
    return m_inputEdit ? m_inputEdit->toPlainText() : QString();
}

void ChatPane::refreshHeader()
{
    if (m_peerUid <= 0) return;
    const QString name = m_contacts ? m_contacts->displayName(m_peerUid)
                                    : QStringLiteral("用户 #%1").arg(m_peerUid);
    m_nameLabel->setText(name);

    QString connStr = QStringLiteral("TCP 已连接");
    if (m_tcpState == TcpState::Connecting) connStr = QStringLiteral("正在连接...");
    else if (m_tcpState == TcpState::Authenticating) connStr = QStringLiteral("正在验证身份...");
    else if (m_tcpState == TcpState::Reconnecting) connStr = QStringLiteral("连接已断开，重连中...");
    else if (m_tcpState == TcpState::Disconnected) connStr = QStringLiteral("离线");
    m_subLabel->setText(QStringLiteral("UID: %1 · %2").arg(m_peerUid).arg(connStr));

    if (m_contacts) {
        m_avatarLabel->setPixmap(
            m_contacts->avatarPixmap(m_peerUid, name, 36, devicePixelRatioF()));
    }
}

void ChatPane::updateConnectionIndicator(TcpState state)
{
    m_tcpState = state;
    refreshHeader();
}

void ChatPane::onSendClicked()
{
    if (m_peerUid <= 0) return;
    const QString text = m_inputEdit->toPlainText();
    if (text.trimmed().isEmpty()) return;

    // 发送前先校验 16KB UTF-8 长度上限，超限时保留用户输入与草稿不丢失
    if (text.toUtf8().size() > ChatController::kMaxMessageUtf8Bytes) {
        showFeedback(QStringLiteral("单条消息超过 16KB 长度限制，请分段发送"), true);
        return;
    }

    m_inputEdit->clear();
    emit sigSendTextRequested(m_peerUid, text);
    onLocalMessageSent();
}

void ChatPane::onLocalMessageSent()
{
    m_unreadWhileScrolledUp = 0;
    m_newMsgPill->setVisible(false);
    QTimer::singleShot(0, this, &ChatPane::scrollToBottom);
}

void ChatPane::onIncomingMessagesAppended(int newCount)
{
    if (newCount <= 0) return;
    if (isNearBottom()) {
        QTimer::singleShot(0, this, &ChatPane::scrollToBottom);
    } else {
        m_unreadWhileScrolledUp += newCount;
        m_newMsgPill->setText(QStringLiteral("↓ %1 条新消息").arg(m_unreadWhileScrolledUp));
        m_newMsgPill->adjustSize();
        repositionNewMsgPill();
        m_newMsgPill->setVisible(true);
    }
}

void ChatPane::showFeedback(const QString &msg, bool isError)
{
    m_feedbackBanner->showMessage(
        msg, isError ? InlineBanner::Severity::Error : InlineBanner::Severity::Info, 4000);
}

bool ChatPane::isNearBottom() const
{
    QScrollBar *vbar = m_listView->verticalScrollBar();
    if (!vbar) return true;
    return (vbar->maximum() - vbar->value()) <= 48;
}

void ChatPane::scrollToBottom()
{
    if (!m_model || m_model->rowCount() == 0) return;
    m_listView->scrollToBottom();
    if (QScrollBar *vbar = m_listView->verticalScrollBar()) {
        vbar->setValue(vbar->maximum());
    }
}

void ChatPane::repositionNewMsgPill()
{
    if (!m_newMsgPill || !m_listView) return;
    const int x = m_listView->width() - m_newMsgPill->width() - 20;
    const int y = m_listView->height() - m_newMsgPill->height() - 14;
    m_newMsgPill->move(qMax(12, x), qMax(12, y));
}

void ChatPane::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    repositionNewMsgPill();
}

void ChatPane::onVerticalScrollChanged(int value)
{
    if (isNearBottom() && m_unreadWhileScrolledUp > 0) {
        m_unreadWhileScrolledUp = 0;
        m_newMsgPill->setVisible(false);
    }

    // 滚动到顶部自动触发 Keyset 历史懒加载，基于原首条 QPersistentModelIndex 精确保持阅读锚点（兼容 Batched 布局）
    if (value == 0 && !m_loadingOlder && m_model && m_model->hasMoreHistory() && m_model->rowCount() > 0) {
        m_loadingOlder = true;
        const QPersistentModelIndex anchorIdx(m_model->index(0, 0));
        const int oldTopOffset = anchorIdx.isValid() ? m_listView->visualRect(anchorIdx).top() : 0;

        emit sigLoadOlderHistoryRequested();

        if (anchorIdx.isValid() && anchorIdx.row() > 0) {
            m_listView->scrollTo(anchorIdx, QAbstractItemView::PositionAtTop);
            if (QScrollBar *vbar = m_listView->verticalScrollBar()) {
                vbar->setValue(qMax(1, vbar->value() - oldTopOffset));
            }
        }
        QTimer::singleShot(0, this, [this]() {
            m_loadingOlder = false;
        });
    }
}

void ChatPane::onCopySelected()
{
    QModelIndexList selected = m_listView->selectionModel()->selectedIndexes();
    if (selected.isEmpty()) return;

    std::sort(selected.begin(), selected.end(),
              [](const QModelIndex &a, const QModelIndex &b) { return a.row() < b.row(); });

    QStringList parts;
    parts.reserve(selected.size());
    for (const QModelIndex &idx : selected) {
        parts.append(idx.data(MessageListModel::ContentRole).toString());
    }
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        cb->setText(parts.join(QLatin1Char('\n')));
    }
}

void ChatPane::onContextMenuRequested(const QPoint &viewportPos, const QPoint &globalPos)
{
    const QModelIndex idx = m_listView->indexAt(viewportPos);
    if (!idx.isValid()) return;

    QStyleOptionViewItem opt;
    opt.initFrom(m_listView);
    opt.rect = m_listView->visualRect(idx);

    const QString content = idx.data(MessageListModel::ContentRole).toString();
    const qint64 localId = idx.data(MessageListModel::LocalIdRole).toLongLong();
    const bool isSender = idx.data(MessageListModel::IsSenderRole).toBool();
    const MsgStatus status = static_cast<MsgStatus>(idx.data(MessageListModel::StatusRole).toInt());
    const QString hitUrl = m_delegate->urlAt(idx, opt, viewportPos);

    QMenu menu(this);
    QAction *actCopy = menu.addAction(QStringLiteral("复制全文"));
    QAction *actCopyUrl = hitUrl.isEmpty() ? nullptr : menu.addAction(QStringLiteral("复制链接"));
    QAction *actOpenUrl = hitUrl.isEmpty() ? nullptr : menu.addAction(QStringLiteral("打开链接"));
    QAction *actRetry = (isSender && status == MsgStatus::Failed)
                            ? menu.addAction(QStringLiteral("重新发送"))
                            : nullptr;
    menu.addSeparator();
    QAction *actDelete = menu.addAction(QStringLiteral("删除本地记录"));

    QAction *chosen = menu.exec(globalPos);
    if (!chosen) return;

    if (chosen == actCopy) {
        if (QClipboard *cb = QGuiApplication::clipboard()) cb->setText(content);
    } else if (chosen == actCopyUrl) {
        if (QClipboard *cb = QGuiApplication::clipboard()) cb->setText(hitUrl);
    } else if (chosen == actOpenUrl) {
        QDesktopServices::openUrl(QUrl(hitUrl));
    } else if (chosen == actRetry) {
        emit sigRetryMessageRequested(localId);
    } else if (chosen == actDelete) {
        emit sigDeleteMessageRequested(localId);
    }
}
