#ifndef CHATPANE_H
#define CHATPANE_H

#include <QLabel>
#include <QListView>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

#include "global.h"

class ContactRepository;
class EmojiPicker;
class InlineBanner;
class MessageItemDelegate;
class MessageListModel;
class ThemeManager;

class ChatInputEdit : public QPlainTextEdit
{
    Q_OBJECT
public:
    explicit ChatInputEdit(QWidget *parent = nullptr);

signals:
    void sigSendRequested();

protected:
    void keyPressEvent(QKeyEvent *e) override;
};

class VirtualMessageListView : public QListView
{
    Q_OBJECT
public:
    explicit VirtualMessageListView(QWidget *parent = nullptr);

    void setMessageDelegate(MessageItemDelegate *delegate);

signals:
    void sigCopySelectedRequested();
    void sigContextMenuAt(const QPoint &viewportPos, const QPoint &globalPos);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    MessageItemDelegate *m_msgDelegate = nullptr;
    QTimer m_resizeThrottle;
};

class ChatPane : public QWidget
{
    Q_OBJECT
public:
    ChatPane(ContactRepository *contacts, ThemeManager *theme,
             MessageListModel *model, QWidget *parent = nullptr);

    void bindConversation(int peerUid, const QString &draftText = QString());
    int currentPeerUid() const { return m_peerUid; }
    QString currentDraftText() const;

    void onIncomingMessagesAppended(int newCount);
    void onLocalMessageSent();
    void showFeedback(const QString &msg, bool isError);
    void updateConnectionIndicator(TcpState state);

signals:
    void sigSendTextRequested(int peerUid, const QString &text);
    void sigRetryMessageRequested(qint64 localId);
    void sigDeleteMessageRequested(qint64 localId);
    void sigLoadOlderHistoryRequested();
    void sigDraftChanged(int peerUid, const QString &draft);

protected:
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void onSendClicked();
    void onVerticalScrollChanged(int value);
    void onCopySelected();
    void onContextMenuRequested(const QPoint &viewportPos, const QPoint &globalPos);

private:
    bool isNearBottom() const;
    void scrollToBottom();
    void repositionNewMsgPill();
    void refreshHeader();

    ContactRepository *m_contacts = nullptr;
    ThemeManager *m_theme = nullptr;
    MessageListModel *m_model = nullptr;
    MessageItemDelegate *m_delegate = nullptr;

    int m_peerUid = 0;
    int m_unreadWhileScrolledUp = 0;
    bool m_loadingOlder = false;
    TcpState m_tcpState = TcpState::Ready;

    QLabel *m_avatarLabel = nullptr;
    QLabel *m_nameLabel = nullptr;
    QLabel *m_subLabel = nullptr;
    InlineBanner *m_feedbackBanner = nullptr;
    VirtualMessageListView *m_listView = nullptr;
    QPushButton *m_newMsgPill = nullptr;
    QPushButton *m_emojiBtn = nullptr;
    EmojiPicker *m_emojiPicker = nullptr;
    ChatInputEdit *m_inputEdit = nullptr;
    QPushButton *m_sendBtn = nullptr;
};

#endif // CHATPANE_H
