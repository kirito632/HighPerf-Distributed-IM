#include "chatcontroller.h"

#include "apiclient.h"
#include "contactrepository.h"
#include "localdb.h"
#include "models/messagelistmodel.h"
#include "models/sessionlistmodel.h"
#include "tcpclient.h"

#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

namespace {
constexpr int kPageSize = 40;
constexpr int kServerOfflineBatchLimit = 50;
constexpr int kCoalesceWindowMs = 20;
constexpr int kOfflineIdleMs = 1500;
constexpr qint64 kAckTimeoutMs = 10000;
}

ChatController::ChatController(LocalDb *db, ApiClient *api, TcpClient *tcp,
                               ContactRepository *contacts,
                               SessionListModel *sessionModel,
                               MessageListModel *messageModel,
                               QObject *parent)
    : QObject(parent)
    , m_db(db)
    , m_api(api)
    , m_tcp(tcp)
    , m_contacts(contacts)
    , m_sessionModel(sessionModel)
    , m_messageModel(messageModel)
{
    m_coalesceTimer.setSingleShot(true);
    connect(&m_coalesceTimer, &QTimer::timeout, this, &ChatController::onFlushIncomingBatch);

    m_offlineIdleTimer.setSingleShot(true);
    connect(&m_offlineIdleTimer, &QTimer::timeout, this, &ChatController::onOfflineIdleTimeout);

    m_ackWatchdogTimer.setInterval(1000);
    connect(&m_ackWatchdogTimer, &QTimer::timeout, this, &ChatController::onAckTimeoutTick);

    if (m_tcp) {
        connect(m_tcp, &TcpClient::sigTextAckReceived,
                this, &ChatController::onTextAckReceived);
        connect(m_tcp, &TcpClient::sigTextNotifyReceived,
                this, &ChatController::onTextNotifyReceived);
        connect(m_tcp, &TcpClient::sigFriendApplyReceived, this, [this]() {
            refreshContactsAndRequests();
        });
        connect(m_tcp, &TcpClient::sigFriendReplyReceived, this, [this](int, bool) {
            refreshContactsAndRequests();
        });
        connect(m_tcp, &TcpClient::sigStateChanged, this, [this](TcpState state, int) {
            if (state != TcpState::Ready) {
                failAllInFlight();
            }
        });
    }
}

void ChatController::initForUser(int uid)
{
    reset();
    m_myUid = uid;
    if (m_messageModel) {
        m_messageModel->setMyUid(uid);
    }
    if (m_db && m_db->init(uid)) {
        if (m_sessionModel) {
            m_sessionModel->setConversations(m_db->getConversations());
        }
    }
    m_ackWatchdogTimer.start();
}

void ChatController::reset()
{
    m_ackWatchdogTimer.stop();
    m_coalesceTimer.stop();
    m_offlineIdleTimer.stop();
    m_inFlightQueue.clear();
    m_inFlightMap.clear();
    m_incomingBuffer.clear();
    m_offlineSyncActive = false;
    m_offlineReqCursor = 0;
    m_offlineMaxSeenId = 0;
    m_offlineBatchCount = 0;
    m_unknownPeerRefreshPending = false;
    m_myUid = 0;
    m_activePeerUid = 0;

    if (m_sessionModel) m_sessionModel->clear();
    if (m_messageModel) m_messageModel->clear();
    if (m_contacts) m_contacts->clear();
    if (m_db) m_db->close();
}

void ChatController::openConversation(int peerUid)
{
    if (peerUid <= 0) return;

    m_activePeerUid = peerUid;
    if (m_db) {
        m_db->ensureConversation(peerUid);
        m_db->clearUnread(peerUid);
        const QVector<MessageInfo> recent = m_db->getRecentHistory(peerUid, kPageSize);
        const bool hasMore = (recent.size() >= kPageSize);
        if (m_messageModel) {
            m_messageModel->setMessages(peerUid, recent, hasMore);
        }
        if (m_sessionModel) {
            m_sessionModel->setConversations(m_db->getConversations());
        }
    }
    emit sigActiveConversationChanged(peerUid);
}

void ChatController::closeActiveConversation()
{
    m_activePeerUid = 0;
    if (m_messageModel) m_messageModel->clear();
}

void ChatController::saveDraft(int peerUid, const QString &draft)
{
    if (peerUid <= 0) return;
    if (m_db) m_db->saveDraft(peerUid, draft);
    if (m_sessionModel) m_sessionModel->updateDraft(peerUid, draft);
}

void ChatController::setConversationPinned(int peerUid, bool pinned)
{
    if (peerUid <= 0 || !m_db) return;
    if (m_db->setPinned(peerUid, pinned) && m_sessionModel) {
        m_sessionModel->setConversations(m_db->getConversations());
    }
}

void ChatController::markConversationRead(int peerUid)
{
    if (peerUid <= 0 || !m_db) return;
    if (m_db->clearUnread(peerUid) && m_sessionModel) {
        m_sessionModel->clearUnread(peerUid);
    }
}

void ChatController::removeConversation(int peerUid)
{
    if (peerUid <= 0 || !m_db) return;
    if (m_db->removeConversation(peerUid)) {
        if (m_activePeerUid == peerUid) {
            closeActiveConversation();
            emit sigActiveConversationChanged(0);
        }
        if (m_sessionModel) {
            m_sessionModel->setConversations(m_db->getConversations());
        }
    }
}

bool ChatController::sendTextMessage(int peerUid, const QString &text)
{
    if (peerUid <= 0 || m_myUid <= 0) return false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) return false;

    if (text.toUtf8().size() > kMaxMessageUtf8Bytes) {
        emit sigUserMessageFeedback(
            QStringLiteral("单条消息超过 16KB 长度限制，请分段发送"), true);
        return false;
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const QString clientMsgId =
        QStringLiteral("c-%1-%2-%3").arg(m_myUid).arg(nowMs).arg(++m_clientMsgSeq);

    MessageInfo msg;
    msg.server_msg_id = 0;
    msg.client_msg_id = clientMsgId;
    msg.peer_uid = peerUid;
    msg.from_uid = m_myUid;
    msg.to_uid = peerUid;
    msg.content = text;
    msg.create_time = nowMs;
    msg.status = (m_tcp && m_tcp->isReady()) ? MsgStatus::Sending : MsgStatus::Failed;
    msg.type = 0;

    if (m_db) {
        m_db->insertOutgoingMessage(msg);
        if (m_sessionModel) {
            m_sessionModel->setConversations(m_db->getConversations());
        }
    }

    if (m_messageModel && m_activePeerUid == peerUid) {
        m_messageModel->appendMessage(msg);
    }

    if (msg.status == MsgStatus::Failed) {
        emit sigUserMessageFeedback(
            QStringLiteral("当前未连接聊天服务器，消息已保存，重连后可点击重发"), true);
        return true;
    }

    InFlightMsg inflight{clientMsgId, peerUid, text, nowMs, nowMs + kAckTimeoutMs};
    dispatchTextPacket(inflight);
    return true;
}

void ChatController::retryMessage(qint64 localId)
{
    if (!m_messageModel || !m_tcp) return;
    MessageInfo msg;
    if (!m_messageModel->findByLocalId(localId, msg)) return;
    if (msg.from_uid != m_myUid) return;

    if (!m_tcp->isReady()) {
        emit sigUserMessageFeedback(
            QStringLiteral("聊天服务器尚未恢复连接，请稍后再试"), true);
        return;
    }

    if (m_db) m_db->markMessageStatus(msg.client_msg_id, MsgStatus::Sending);
    m_messageModel->updateMessageStatus(msg.client_msg_id, MsgStatus::Sending);

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    InFlightMsg inflight{msg.client_msg_id, msg.peer_uid, msg.content,
                         msg.create_time, nowMs + kAckTimeoutMs};
    dispatchTextPacket(inflight);
}

void ChatController::deleteLocalMessage(qint64 localId)
{
    if (localId <= 0) return;
    if (m_db) m_db->deleteMessage(localId);
    if (m_messageModel) m_messageModel->removeMessageByLocalId(localId);
    if (m_db && m_sessionModel) {
        m_sessionModel->setConversations(m_db->getConversations());
    }
}

int ChatController::loadOlderHistory()
{
    if (!m_db || !m_messageModel || m_activePeerUid <= 0) return 0;
    if (!m_messageModel->hasMoreHistory()) return 0;

    MessageInfo oldest;
    if (!m_messageModel->oldestMessage(oldest)) return 0;

    const QVector<MessageInfo> older =
        m_db->getOlderHistory(m_activePeerUid, oldest.create_time, oldest.local_id, kPageSize);
    const bool hasMore = (older.size() >= kPageSize);
    m_messageModel->prependMessages(older, hasMore);
    return older.size();
}

void ChatController::dispatchTextPacket(const InFlightMsg &msg)
{
    QJsonObject elem;
    elem[QStringLiteral("content")] = msg.content;
    elem[QStringLiteral("client_msg_id")] = msg.clientMsgId;
    elem[QStringLiteral("msgid")] = msg.clientMsgId;
    elem[QStringLiteral("sent_at")] = msg.sentAtMs;

    QJsonArray arr;
    arr.append(elem);

    QJsonObject root;
    root[QStringLiteral("fromuid")] = m_myUid;
    root[QStringLiteral("touid")] = msg.peerUid;
    root[QStringLiteral("client_msg_id")] = msg.clientMsgId;
    root[QStringLiteral("text_array")] = arr;
    if (m_api && !m_api->traceparent().isEmpty()) {
        root[QStringLiteral("traceparent")] = m_api->traceparent();
    }

    if (!m_inFlightMap.contains(msg.clientMsgId)) {
        m_inFlightQueue.enqueue(msg.clientMsgId);
    }
    m_inFlightMap.insert(msg.clientMsgId, msg);

    if (!m_tcp || !m_tcp->sendJson(ReqId::ID_TEXT_CHAT_MSG_REQ, root)) {
        failInFlightMessage(msg.clientMsgId);
    }
}

void ChatController::onTextAckReceived(int errorCode, const QString &clientMsgId,
                                       qint64 serverMsgId, int toUid)
{
    Q_UNUSED(toUid);

    QString targetId = clientMsgId;
    if (targetId.isEmpty()) {
        // 服务端早期校验错误（如 1012/1001）不回显 client_msg_id，按单连接 FIFO 弹出队首
        while (!m_inFlightQueue.isEmpty()) {
            const QString head = m_inFlightQueue.dequeue();
            if (m_inFlightMap.contains(head)) {
                targetId = head;
                break;
            }
        }
    } else {
        m_inFlightQueue.removeAll(targetId);
    }

    if (targetId.isEmpty() || !m_inFlightMap.contains(targetId)) {
        return;
    }

    m_inFlightMap.remove(targetId);

    if (errorCode == ErrorCodes::SUCCESS) {
        if (m_db) m_db->markMessageAcked(targetId, serverMsgId);
        if (m_messageModel) {
            m_messageModel->updateMessageStatus(targetId, MsgStatus::Sent, serverMsgId);
        }
    } else {
        if (m_db) m_db->markMessageStatus(targetId, MsgStatus::Failed);
        if (m_messageModel) {
            m_messageModel->updateMessageStatus(targetId, MsgStatus::Failed);
        }
        if (errorCode == ErrorCodes::SRV_TOKEN_INVALID && m_tcp) {
            m_tcp->forceReconnect();
        }
    }
}

void ChatController::onTextNotifyReceived(int fromUid, int toUid, qint64 serverMsgId,
                                          const QString &clientMsgId, const QString &content,
                                          qint64 sentAtMs, const QString &traceparent)
{
    if (m_myUid <= 0 || toUid != m_myUid) {
        return;
    }

    MessageInfo msg;
    msg.server_msg_id = serverMsgId;
    msg.client_msg_id = clientMsgId;
    msg.peer_uid = fromUid;
    msg.from_uid = fromUid;
    msg.to_uid = toUid;
    msg.content = content;
    msg.create_time = (sentAtMs > 0) ? sentAtMs : QDateTime::currentMSecsSinceEpoch();
    msg.status = MsgStatus::Sent;
    msg.type = 0;

    if (!traceparent.isEmpty()) {
        m_lastNotifyTraceparent = traceparent;
    }

    // 统计 1023 离线分页进度
    if (m_offlineSyncActive && serverMsgId > m_offlineReqCursor) {
        ++m_offlineBatchCount;
        if (serverMsgId > m_offlineMaxSeenId) {
            m_offlineMaxSeenId = serverMsgId;
        }
        m_offlineIdleTimer.start(kOfflineIdleMs);
    }

    m_incomingBuffer.push_back(std::move(msg));
    if (m_incomingBuffer.size() >= kServerOfflineBatchLimit) {
        m_coalesceTimer.stop();
        onFlushIncomingBatch();
    } else if (!m_coalesceTimer.isActive()) {
        m_coalesceTimer.start(kCoalesceWindowMs);
    }
}

void ChatController::onFlushIncomingBatch()
{
    if (m_incomingBuffer.isEmpty()) return;

    QVector<MessageInfo> batch = std::move(m_incomingBuffer);
    m_incomingBuffer.clear();

    if (m_db) {
        m_db->upsertIncomingBatch(batch, m_activePeerUid);
    }

    // 无论本地是否命中去重，凡是携带 server_msg_id > 0 一律批量 1024 ACK
    QJsonArray ackIds;
    QSet<qint64> seenAckIds;
    QVector<MessageInfo> activeNewMsgs;
    bool hasUnknownPeer = false;

    for (const MessageInfo &m : batch) {
        if (m.server_msg_id > 0 && !seenAckIds.contains(m.server_msg_id)) {
            seenAckIds.insert(m.server_msg_id);
            ackIds.append(m.server_msg_id);
        }
        if (m.is_new) {
            if (m.peer_uid == m_activePeerUid) {
                activeNewMsgs.push_back(m);
            }
            if (m_contacts && !m_contacts->hasFriend(m.peer_uid)) {
                hasUnknownPeer = true;
            }
        }
    }

    if (!ackIds.isEmpty() && m_tcp && m_tcp->isReady()) {
        QJsonObject ack;
        ack[QStringLiteral("uid")] = m_myUid;
        ack[QStringLiteral("ids")] = ackIds;
        if (!m_lastNotifyTraceparent.isEmpty()) {
            ack[QStringLiteral("traceparent")] = m_lastNotifyTraceparent;
        }
        m_tcp->sendJson(ReqId::ID_NOTIFY_TEXT_CHAT_MSG_RSP, ack);
    }

    if (m_db && m_sessionModel) {
        m_sessionModel->setConversations(m_db->getConversations());
    }

    if (!activeNewMsgs.isEmpty() && m_messageModel) {
        m_messageModel->appendMessages(activeNewMsgs);
        emit sigIncomingMessagesForActiveChat(activeNewMsgs.size());
    }

    // 收到未知好友的新消息，静默刷新一次好友列表以便补全昵称
    if (hasUnknownPeer && !m_unknownPeerRefreshPending) {
        m_unknownPeerRefreshPending = true;
        refreshContactsAndRequests();
    }

    // 1023 离线分页续拉：本轮收满 50 条则用严格递增游标拉取下一页
    if (m_offlineSyncActive && m_offlineBatchCount >= kServerOfflineBatchLimit &&
        m_offlineMaxSeenId > m_offlineReqCursor) {
        sendOfflineFetchRequest(m_offlineMaxSeenId);
    }
}

void ChatController::startOfflineSync()
{
    if (!m_db || !m_tcp || !m_tcp->isReady()) return;
    const qint64 cursor = m_db->getMaxServerMsgId();
    m_offlineSyncActive = true;
    sendOfflineFetchRequest(cursor);
}

void ChatController::sendOfflineFetchRequest(qint64 cursor)
{
    m_offlineReqCursor = cursor;
    m_offlineMaxSeenId = cursor;
    m_offlineBatchCount = 0;

    QJsonObject req;
    req[QStringLiteral("uid")] = m_myUid;
    req[QStringLiteral("cursor")] = cursor;
    if (m_api && !m_api->traceparent().isEmpty()) {
        req[QStringLiteral("traceparent")] = m_api->traceparent();
    }
    qDebug() << "[ChatController] Sending 1023 offline fetch cursor=" << cursor;
    m_tcp->sendJson(ReqId::ID_GET_OFFLINE_MSG_REQ, req);
    m_offlineIdleTimer.start(kOfflineIdleMs);
}

void ChatController::onOfflineIdleTimeout()
{
    if (!m_offlineSyncActive) return;
    if (m_offlineBatchCount >= kServerOfflineBatchLimit && m_offlineMaxSeenId > m_offlineReqCursor) {
        sendOfflineFetchRequest(m_offlineMaxSeenId);
        return;
    }
    m_offlineSyncActive = false;
    qDebug() << "[ChatController] Offline sync settled, last cursor=" << m_offlineMaxSeenId;
}

void ChatController::onAckTimeoutTick()
{
    if (m_inFlightMap.isEmpty()) return;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    QVector<QString> expired;
    for (auto it = m_inFlightMap.constBegin(); it != m_inFlightMap.constEnd(); ++it) {
        if (nowMs >= it.value().deadlineMs) {
            expired.push_back(it.key());
        }
    }
    if (expired.isEmpty()) return;

    for (const QString &id : expired) {
        failInFlightMessage(id);
    }
    // 1017->1018 连续超时表明可能存在半开死连接，触发强制重连
    if (m_tcp && m_tcp->isReady()) {
        m_tcp->forceReconnect();
    }
}

void ChatController::failInFlightMessage(const QString &clientMsgId)
{
    m_inFlightMap.remove(clientMsgId);
    m_inFlightQueue.removeAll(clientMsgId);
    if (m_db) m_db->markMessageStatus(clientMsgId, MsgStatus::Failed);
    if (m_messageModel) m_messageModel->updateMessageStatus(clientMsgId, MsgStatus::Failed);
}

void ChatController::failAllInFlight()
{
    const auto keys = m_inFlightMap.keys();
    m_inFlightMap.clear();
    m_inFlightQueue.clear();
    for (const QString &id : keys) {
        if (m_db) m_db->markMessageStatus(id, MsgStatus::Failed);
        if (m_messageModel) m_messageModel->updateMessageStatus(id, MsgStatus::Failed);
    }
}

void ChatController::refreshContactsAndRequests()
{
    if (!m_api || !m_contacts || m_myUid <= 0) return;
    const int reqUid = m_myUid;

    m_api->getMyFriends([this, reqUid](bool ok, const QList<FriendUser> &friends, const QString &) {
        if (reqUid != m_myUid) return;
        m_unknownPeerRefreshPending = false;
        if (ok && m_contacts) {
            m_contacts->setFriends(friends);
        }
    });

    m_api->getFriendRequests([this, reqUid](bool ok, const QList<FriendRequest> &reqs, const QString &) {
        if (reqUid != m_myUid) return;
        if (ok && m_contacts) {
            m_contacts->setFriendRequests(reqs);
        }
    });
}
