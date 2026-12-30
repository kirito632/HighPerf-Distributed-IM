#include "tcpclient.h"

#include "apiclient.h"

#include <QDataStream>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QRandomGenerator>
#include <QVariant>

#ifdef _WIN32
#include <winsock2.h>
#include <mstcpip.h>
#elif defined(__linux__)
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif

TcpClient::TcpClient(ApiClient *apiClient, QObject *parent)
    : QObject(parent)
    , m_apiClient(apiClient)
{
    m_socket.setProxy(QNetworkProxy::NoProxy);

    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &TcpClient::onReconnectTimer);

    m_handshakeTimer.setSingleShot(true);
    connect(&m_handshakeTimer, &QTimer::timeout, this, &TcpClient::onHandshakeTimeout);

    connect(&m_socket, &QTcpSocket::connected, this, &TcpClient::onSocketConnected);
    connect(&m_socket, &QTcpSocket::disconnected, this, &TcpClient::onSocketDisconnected);
    connect(&m_socket, &QTcpSocket::readyRead, this, &TcpClient::onSocketReadyRead);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    connect(&m_socket, &QTcpSocket::errorOccurred, this, &TcpClient::onSocketError);
#else
    connect(&m_socket,
            QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error),
            this, &TcpClient::onSocketError);
#endif
}

TcpClient::~TcpClient()
{
    disconnectManual();
}

void TcpClient::connectToServer(const ServerInfo &info)
{
    m_serverInfo = info;
    m_manualClose = false;
    m_hasEverLoggedIn = false;
    m_retriedTokenOn1012 = false;
    m_reconnectAttempt = 0;
    m_reconnectTimer.stop();
    startConnectInternal();
}

void TcpClient::disconnectManual()
{
    m_manualClose = true;
    m_reconnectTimer.stop();
    m_handshakeTimer.stop();
    m_recvBuffer.clear();
    m_recvPending = false;
    if (m_socket.state() != QAbstractSocket::UnconnectedState) {
        m_socket.abort();
    }
    setState(TcpState::Disconnected);
}

void TcpClient::forceReconnect()
{
    if (m_manualClose || m_serverInfo.Host.isEmpty()) return;
    qWarning() << "[TcpClient] forceReconnect triggered";
    m_handshakeTimer.stop();
    m_socket.abort();
    scheduleReconnect();
}

bool TcpClient::sendJson(ReqId reqId, const QJsonObject &obj)
{
    if (m_socket.state() != QAbstractSocket::ConnectedState) {
        return false;
    }

    QByteArray body = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (body.isEmpty()) {
        body = QByteArrayLiteral("{}");
    }
    if (body.size() > kMaxTcpBodyLength) {
        qWarning() << "[TcpClient] Refusing to send frame exceeding MAX_LENGTH:" << body.size();
        return false;
    }

    QByteArray frame;
    frame.reserve(8 + body.size());
    QDataStream out(&frame, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::BigEndian);
    out << static_cast<quint16>(reqId)
        << static_cast<quint16>(0)
        << static_cast<quint32>(body.size());
    frame.append(body);

    const qint64 written = m_socket.write(frame);
    return written == frame.size();
}

void TcpClient::setState(TcpState state)
{
    if (m_state == state && state != TcpState::Reconnecting) {
        return;
    }
    m_state = state;
    emit sigStateChanged(m_state, m_reconnectAttempt);
}

void TcpClient::startConnectInternal()
{
    m_recvBuffer.clear();
    m_recvPending = false;
    m_handshakeTimer.stop();
    if (m_socket.state() != QAbstractSocket::UnconnectedState) {
        m_socket.abort();
    }
    setState(m_reconnectAttempt > 0 ? TcpState::Reconnecting : TcpState::Connecting);
    const quint16 port = static_cast<quint16>(m_serverInfo.Port.toUInt());
    qDebug() << "[TcpClient] Connecting to" << m_serverInfo.Host << ":" << port
             << "attempt=" << m_reconnectAttempt;
    m_handshakeTimer.start(10000);
    m_socket.connectToHost(m_serverInfo.Host, port);
}

void TcpClient::configureKeepAlive()
{
    m_socket.setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    m_socket.setSocketOption(QAbstractSocket::LowDelayOption, 1);

    const qintptr fd = m_socket.socketDescriptor();
    if (fd < 0) return;

#ifdef _WIN32
    struct tcp_keepalive ka;
    ka.onoff = 1;
    ka.keepalivetime = 30000;     // 30s 空闲后开始探测
    ka.keepaliveinterval = 10000; // 10s 探测间隔
    DWORD bytesReturned = 0;
    WSAIoctl(static_cast<SOCKET>(fd), SIO_KEEPALIVE_VALS,
             &ka, sizeof(ka), nullptr, 0, &bytesReturned, nullptr, nullptr);
#elif defined(__linux__)
    int idle = 30;
    int interval = 10;
    int count = 3;
    setsockopt(static_cast<int>(fd), IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    setsockopt(static_cast<int>(fd), IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
    setsockopt(static_cast<int>(fd), IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
#endif
}

void TcpClient::onSocketConnected()
{
    qDebug() << "[TcpClient] Connected, configuring OS KeepAlive and authenticating";
    configureKeepAlive();
    setState(TcpState::Authenticating);
    m_handshakeTimer.start(10000);
    sendChatLoginPacket();
}

void TcpClient::sendChatLoginPacket()
{
    QJsonObject req;
    req[QStringLiteral("uid")] = m_serverInfo.Uid;
    const QString accessToken =
        (m_apiClient && !m_apiClient->accessToken().isEmpty())
            ? m_apiClient->accessToken()
            : m_serverInfo.Token;
    req[QStringLiteral("token")] = accessToken;
    req[QStringLiteral("access_token")] = accessToken;
    if (m_apiClient && !m_apiClient->traceparent().isEmpty()) {
        req[QStringLiteral("traceparent")] = m_apiClient->traceparent();
    }
    sendJson(ReqId::ID_CHAT_LOGIN, req);
}

void TcpClient::onSocketDisconnected()
{
    qWarning() << "[TcpClient] Disconnected, manual=" << m_manualClose;
    m_handshakeTimer.stop();
    if (m_manualClose) {
        setState(TcpState::Disconnected);
        return;
    }

    if (!m_hasEverLoggedIn) {
        m_manualClose = true;
        setState(TcpState::Disconnected);
        emit sigLoginFailed(ErrorCodes::ERR_NETWORK,
                            QStringLiteral("聊天服务器连接在登录完成前断开"));
        return;
    }

    scheduleReconnect();
}

void TcpClient::onSocketError(QAbstractSocket::SocketError socketError)
{
    Q_UNUSED(socketError);
    const QString errStr = m_socket.errorString();
    qWarning() << "[TcpClient] Socket error:" << errStr;

    if (m_manualClose) return;
    m_handshakeTimer.stop();

    if (!m_hasEverLoggedIn) {
        m_manualClose = true;
        setState(TcpState::Disconnected);
        emit sigLoginFailed(ErrorCodes::ERR_NETWORK,
                            QStringLiteral("无法连接聊天服务器：%1").arg(errStr));
        return;
    }

    scheduleReconnect();
}

void TcpClient::onHandshakeTimeout()
{
    if (m_manualClose || m_state == TcpState::Ready) return;
    qWarning() << "[TcpClient] Connect/auth handshake timed out in state="
               << static_cast<int>(m_state);

    if (!m_hasEverLoggedIn) {
        m_manualClose = true;
        m_socket.abort();
        setState(TcpState::Disconnected);
        emit sigLoginFailed(ErrorCodes::ERR_TIMEOUT,
                            QStringLiteral("连接聊天服务器超时，请稍后重试"));
        return;
    }

    m_socket.abort();
    scheduleReconnect();
}

void TcpClient::scheduleReconnect()
{
    if (m_manualClose || m_reconnectTimer.isActive()) return;
    m_handshakeTimer.stop();

    ++m_reconnectAttempt;
    setState(TcpState::Reconnecting);

    if (m_reconnectAttempt == 4) {
        emit sigReconnectNeedsRelogin(
            QStringLiteral("聊天服务器节点多次重连失败，可等待自动重试或重新登录切换可用节点"));
    }

    // 指数退避：1s, 2s, 4s, 8s, 16s, 上限 30s + 0~300ms 抖动
    const int shift = qMin(m_reconnectAttempt - 1, 5);
    const int baseMs = qMin(30000, 1000 * (1 << shift));
    const int jitterMs = QRandomGenerator::global()->bounded(300);
    m_reconnectTimer.start(baseMs + jitterMs);
}

void TcpClient::onReconnectTimer()
{
    if (m_manualClose) return;

    // 重连发 1005 前检查 JWT 是否临近过期，自动先刷新 Token
    if (m_apiClient) {
        const quint64 epoch = m_apiClient->sessionEpoch();
        m_apiClient->ensureFreshToken([this, epoch](bool ok, bool authExpired, const QString &err) {
            if (m_manualClose) return;
            if (m_apiClient && m_apiClient->sessionEpoch() != epoch) return;
            if (!ok) {
                qWarning() << "[TcpClient] Token refresh failed before reconnect:" << err
                           << "authExpired=" << authExpired;
                if (authExpired) {
                    setState(TcpState::Disconnected);
                    emit sigReconnectNeedsRelogin(err);
                } else {
                    // 网络暂未恢复：保留 refresh_token，继续下一轮指数退避重连
                    scheduleReconnect();
                }
                return;
            }
            m_retriedTokenOn1012 = false;
            startConnectInternal();
        });
    } else {
        startConnectInternal();
    }
}

void TcpClient::onSocketReadyRead()
{
    const QByteArray chunk = m_socket.readAll();
    if (!chunk.isEmpty()) {
        m_recvBuffer.append(chunk);
    }

    constexpr int kHeaderSize = 8; // 2B msgId + 2B flags + 4B bodyLen
    while (true) {
        if (!m_recvPending) {
            if (m_recvBuffer.size() < kHeaderSize) {
                return;
            }
            const auto b0 = static_cast<unsigned char>(m_recvBuffer[0]);
            const auto b1 = static_cast<unsigned char>(m_recvBuffer[1]);
            const auto b4 = static_cast<unsigned char>(m_recvBuffer[4]);
            const auto b5 = static_cast<unsigned char>(m_recvBuffer[5]);
            const auto b6 = static_cast<unsigned char>(m_recvBuffer[6]);
            const auto b7 = static_cast<unsigned char>(m_recvBuffer[7]);

            m_pendingMsgId = static_cast<quint16>((b0 << 8) | b1);
            m_pendingMsgLen = (static_cast<quint32>(b4) << 24) |
                              (static_cast<quint32>(b5) << 16) |
                              (static_cast<quint32>(b6) << 8) |
                              static_cast<quint32>(b7);
            m_recvBuffer.remove(0, kHeaderSize);

            if (m_pendingMsgLen == 0) {
                m_recvPending = false;
                continue;
            }
            if (m_pendingMsgLen > static_cast<quint32>(kMaxTcpBodyLength)) {
                qWarning() << "[TcpClient] Invalid frame len:" << m_pendingMsgLen << ", aborting";
                m_socket.abort();
                return;
            }
            m_recvPending = true;
        }

        if (static_cast<quint32>(m_recvBuffer.size()) < m_pendingMsgLen) {
            return;
        }

        const QByteArray body = m_recvBuffer.left(static_cast<int>(m_pendingMsgLen));
        m_recvBuffer.remove(0, static_cast<int>(m_pendingMsgLen));
        const ReqId reqId = static_cast<ReqId>(m_pendingMsgId);
        m_recvPending = false;

        handleFrame(reqId, body);
    }
}

void TcpClient::handleFrame(ReqId reqId, const QByteArray &body)
{
    QJsonParseError jerr{};
    const QJsonDocument doc = QJsonDocument::fromJson(body, &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
        qWarning() << "[TcpClient] Malformed JSON for reqId=" << static_cast<int>(reqId);
        return;
    }
    const QJsonObject obj = doc.object();

    if (obj.contains(QStringLiteral("traceparent")) && m_apiClient) {
        const QString tp = obj.value(QStringLiteral("traceparent")).toString();
        if (!tp.isEmpty()) m_apiClient->setTraceparent(tp);
    }

    switch (reqId) {
    case ReqId::ID_CHAT_LOGIN_RSP: {
        m_handshakeTimer.stop();
        int err = obj.contains(QStringLiteral("error"))
                      ? obj.value(QStringLiteral("error")).toInt(-1)
                      : obj.value(QStringLiteral("err")).toInt(-1);
        if (err == ErrorCodes::SUCCESS) {
            m_hasEverLoggedIn = true;
            m_reconnectAttempt = 0;
            m_retriedTokenOn1012 = false;
            setState(TcpState::Ready);
            emit sigLoginSucceeded(obj);
            return;
        }

        // 重连或登录遇到 1012 TokenInvalid 时，先强制刷新一次 Token 再重试 1005
        if (err == ErrorCodes::SRV_TOKEN_INVALID && m_apiClient && !m_retriedTokenOn1012) {
            m_retriedTokenOn1012 = true;
            const quint64 epoch = m_apiClient->sessionEpoch();
            qWarning() << "[TcpClient] 1006 returned 1012 TokenInvalid, refreshing JWT and retrying 1005";
            m_apiClient->ensureFreshToken([this, epoch](bool ok, bool authExpired, const QString &refreshErr) {
                if (m_manualClose) return;
                if (m_apiClient && m_apiClient->sessionEpoch() != epoch) return;
                if (ok && m_socket.state() == QAbstractSocket::ConnectedState) {
                    m_handshakeTimer.start(10000);
                    sendChatLoginPacket();
                } else if (ok) {
                    startConnectInternal();
                } else if (!authExpired && m_hasEverLoggedIn) {
                    m_socket.abort();
                    scheduleReconnect();
                } else {
                    m_manualClose = true;
                    m_socket.abort();
                    setState(TcpState::Disconnected);
                    if (m_hasEverLoggedIn) {
                        emit sigReconnectNeedsRelogin(refreshErr);
                    } else {
                        emit sigLoginFailed(ErrorCodes::SRV_TOKEN_INVALID, refreshErr);
                    }
                }
            }, true);
            return;
        }

        const QString msg = obj.value(QStringLiteral("msg")).toString(
            ApiClient::translateError(err));
        if (!m_hasEverLoggedIn) {
            m_manualClose = true;
            m_socket.abort();
            setState(TcpState::Disconnected);
            emit sigLoginFailed(err, msg);
        } else {
            m_socket.abort();
            emit sigReconnectNeedsRelogin(msg);
            scheduleReconnect();
        }
        break;
    }

    case ReqId::ID_TEXT_CHAT_MSG_RSP: {
        const int err = obj.value(QStringLiteral("error")).toInt(-1);
        const QString clientMsgId = obj.value(QStringLiteral("client_msg_id")).toString();
        const qint64 serverMsgId = obj.value(QStringLiteral("server_msg_id")).toVariant().toLongLong();
        const int toUid = obj.value(QStringLiteral("touid")).toInt();
        emit sigTextAckReceived(err, clientMsgId, serverMsgId, toUid);
        break;
    }

    case ReqId::ID_NOTIFY_TEXT_CHAT_MSG_REQ: {
        const int err = obj.value(QStringLiteral("error")).toInt(0);
        if (err != ErrorCodes::SUCCESS) return;

        const int fromUid = obj.value(QStringLiteral("fromuid")).toInt();
        const int toUid = obj.value(QStringLiteral("touid")).toInt();
        const qint64 outerServerMsgId = obj.value(QStringLiteral("server_msg_id")).toVariant().toLongLong();
        const QString outerClientMsgId = obj.value(QStringLiteral("client_msg_id")).toString();
        const QString tp = obj.value(QStringLiteral("traceparent")).toString();
        const QJsonArray arr = obj.value(QStringLiteral("text_array")).toArray();

        for (int i = 0; i < arr.size(); ++i) {
            const QJsonObject elem = arr.at(i).toObject();
            const QString content = elem.value(QStringLiteral("content")).toString();
            QString itemClientId = elem.value(QStringLiteral("client_msg_id")).toString();
            if (itemClientId.isEmpty()) {
                itemClientId = elem.value(QStringLiteral("msgid")).toString();
            }
            if (itemClientId.isEmpty()) {
                itemClientId = outerClientMsgId;
            }
            if (itemClientId.isEmpty()) {
                itemClientId = QStringLiteral("srv-%1-%2").arg(outerServerMsgId).arg(i);
            } else if (i > 0) {
                itemClientId += QStringLiteral("#%1").arg(i);
            }

            qint64 itemServerId = 0;
            if (i == 0) {
                itemServerId = elem.value(QStringLiteral("server_msg_id")).toVariant().toLongLong();
                if (itemServerId <= 0) {
                    itemServerId = outerServerMsgId;
                }
            }
            const qint64 sentAt = elem.value(QStringLiteral("sent_at")).toVariant().toLongLong();

            emit sigTextNotifyReceived(fromUid, toUid, itemServerId, itemClientId,
                                       content, sentAt, tp);
        }
        break;
    }

    case ReqId::ID_NOTIFY_ADD_FRIEND_REQ: {
        // 守卫：GateServer 重复申请失败时仍会广播 error != 0 的事件，必须过滤
        if (obj.value(QStringLiteral("error")).toInt(-1) == ErrorCodes::SUCCESS) {
            emit sigFriendApplyReceived();
        }
        break;
    }

    case ReqId::ID_NOTIFY_FRIEND_REPLY: {
        if (obj.value(QStringLiteral("error")).toInt(-1) == ErrorCodes::SUCCESS) {
            const int fromUid = obj.value(QStringLiteral("from_uid")).toInt();
            const bool agree = obj.value(QStringLiteral("agree")).toBool(false);
            emit sigFriendReplyReceived(fromUid, agree);
        }
        break;
    }

    default:
        break;
    }
}
