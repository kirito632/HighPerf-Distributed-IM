#ifndef TCPCLIENT_H
#define TCPCLIENT_H

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTcpSocket>
#include <QTimer>

#include "global.h"

class ApiClient;

constexpr int kMaxTcpBodyLength = 64 * 1024; // 与 ChatServer MsgNode.h MAX_LENGTH 对齐

class TcpClient : public QObject
{
    Q_OBJECT
public:
    explicit TcpClient(ApiClient *apiClient, QObject *parent = nullptr);
    ~TcpClient() override;

    void connectToServer(const ServerInfo &info);
    void disconnectManual();
    void forceReconnect();

    bool sendJson(ReqId reqId, const QJsonObject &obj);
    TcpState state() const { return m_state; }
    bool isReady() const { return m_state == TcpState::Ready; }

signals:
    void sigStateChanged(TcpState state, int reconnectAttempt);
    void sigLoginSucceeded(const QJsonObject &userInfo);
    void sigLoginFailed(int errorCode, const QString &message);
    void sigReconnectNeedsRelogin(const QString &reason);

    void sigTextAckReceived(int errorCode, const QString &clientMsgId,
                            qint64 serverMsgId, int toUid);
    void sigTextNotifyReceived(int fromUid, int toUid, qint64 serverMsgId,
                               const QString &clientMsgId, const QString &content,
                               qint64 sentAtMs, const QString &traceparent);
    void sigFriendApplyReceived();
    void sigFriendReplyReceived(int fromUid, bool agree);

private slots:
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketReadyRead();
    void onSocketError(QAbstractSocket::SocketError socketError);
    void onReconnectTimer();
    void onHandshakeTimeout();

private:
    void setState(TcpState state);
    void configureKeepAlive();
    void sendChatLoginPacket();
    void handleFrame(ReqId reqId, const QByteArray &body);
    void scheduleReconnect();
    void startConnectInternal();

    ApiClient *m_apiClient = nullptr;
    QTcpSocket m_socket;
    QTimer m_reconnectTimer;
    QTimer m_handshakeTimer;

    ServerInfo m_serverInfo;
    TcpState m_state = TcpState::Disconnected;
    bool m_manualClose = false;
    bool m_hasEverLoggedIn = false;
    bool m_retriedTokenOn1012 = false;
    int m_reconnectAttempt = 0;

    // 帧解析缓冲（2B msgId + 2B flags + 4B bodyLen）
    QByteArray m_recvBuffer;
    bool m_recvPending = false;
    quint16 m_pendingMsgId = 0;
    quint32 m_pendingMsgLen = 0;
};

#endif // TCPCLIENT_H
