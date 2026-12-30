#ifndef CHATCONTROLLER_H
#define CHATCONTROLLER_H

#include <QHash>
#include <QObject>
#include <QQueue>
#include <QTimer>
#include <QVector>

#include "global.h"

class ApiClient;
class ContactRepository;
class LocalDb;
class MessageListModel;
class SessionListModel;
class TcpClient;

class ChatController : public QObject
{
    Q_OBJECT
public:
    static constexpr int kMaxMessageUtf8Bytes = 16 * 1024; // 远低于 64KB TCP 帧上限

    ChatController(LocalDb *db, ApiClient *api, TcpClient *tcp,
                   ContactRepository *contacts,
                   SessionListModel *sessionModel,
                   MessageListModel *messageModel,
                   QObject *parent = nullptr);

    void initForUser(int uid);
    void reset();

    int activePeerUid() const { return m_activePeerUid; }
    void openConversation(int peerUid);
    void closeActiveConversation();
    void saveDraft(int peerUid, const QString &draft);
    void setConversationPinned(int peerUid, bool pinned);
    void markConversationRead(int peerUid);
    void removeConversation(int peerUid);

    bool sendTextMessage(int peerUid, const QString &text);
    void retryMessage(qint64 localId);
    void deleteLocalMessage(qint64 localId);
    int loadOlderHistory();

    // 触发 1023 离线消息分页拉取与好友/申请刷新
    void startOfflineSync();
    void refreshContactsAndRequests();

signals:
    void sigActiveConversationChanged(int peerUid);
    void sigIncomingMessagesForActiveChat(int newCount);
    void sigUserMessageFeedback(const QString &msg, bool isError);

private slots:
    void onTextAckReceived(int errorCode, const QString &clientMsgId,
                           qint64 serverMsgId, int toUid);
    void onTextNotifyReceived(int fromUid, int toUid, qint64 serverMsgId,
                              const QString &clientMsgId, const QString &content,
                              qint64 sentAtMs, const QString &traceparent);
    void onFlushIncomingBatch();
    void onOfflineIdleTimeout();
    void onAckTimeoutTick();

private:
    struct InFlightMsg {
        QString clientMsgId;
        int peerUid = 0;
        QString content;
        qint64 sentAtMs = 0;
        qint64 deadlineMs = 0;
    };

    void dispatchTextPacket(const InFlightMsg &msg);
    void sendOfflineFetchRequest(qint64 cursor);
    void failInFlightMessage(const QString &clientMsgId);
    void failAllInFlight();

    LocalDb *m_db = nullptr;
    ApiClient *m_api = nullptr;
    TcpClient *m_tcp = nullptr;
    ContactRepository *m_contacts = nullptr;
    SessionListModel *m_sessionModel = nullptr;
    MessageListModel *m_messageModel = nullptr;

    int m_myUid = 0;
    int m_activePeerUid = 0;
    qint64 m_clientMsgSeq = 0;

    // 1017 -> 1018 在途 FIFO + 精确 client_msg_id 双索引
    QQueue<QString> m_inFlightQueue;
    QHash<QString, InFlightMsg> m_inFlightMap;
    QTimer m_ackWatchdogTimer;

    // 1019 20ms 微批合并缓冲
    QVector<MessageInfo> m_incomingBuffer;
    QTimer m_coalesceTimer;
    QString m_lastNotifyTraceparent;

    // 1023 LIMIT 50 离线分页续拉状态
    bool m_offlineSyncActive = false;
    qint64 m_offlineReqCursor = 0;
    qint64 m_offlineMaxSeenId = 0;
    int m_offlineBatchCount = 0;
    QTimer m_offlineIdleTimer;
    bool m_unknownPeerRefreshPending = false;
};

#endif // CHATCONTROLLER_H
