#include "localdb.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QVariant>
#include <algorithm>
#include <atomic>

namespace {
constexpr qint64 kMaxValidServerMsgId = 1000000000000LL; // 10^12，过滤 13 位毫秒时间戳脏数据
std::atomic<int> g_connSeq{0};
}

LocalDb::LocalDb(QObject *parent)
    : QObject(parent)
{
}

LocalDb::~LocalDb()
{
    close();
}

bool LocalDb::init(int uid)
{
    close();
    if (uid <= 0) {
        return false;
    }

    m_uid = uid;
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dataDir.isEmpty()) {
        dataDir = QDir::currentPath();
    }
    QDir dir(dataDir);
    if (!dir.exists()) {
        dir.mkpath(QStringLiteral("."));
    }

    const QString dbPath = dir.filePath(QStringLiteral("im_chat_%1.db").arg(uid));
    m_connName = QStringLiteral("im_db_conn_%1_%2").arg(uid).arg(++g_connSeq);

    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connName);
    m_db.setDatabaseName(dbPath);
    if (!m_db.open()) {
        qWarning() << "[LocalDb] Failed to open database:" << dbPath << m_db.lastError();
        close();
        return false;
    }

    qDebug() << "[LocalDb] Opened:" << dbPath << "conn:" << m_connName;
    return ensureSchema();
}

void LocalDb::close()
{
    if (!m_connName.isEmpty()) {
        const QString name = m_connName;
        if (m_db.isOpen()) {
            m_db.close();
        }
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(name);
        m_connName.clear();
    }
    m_uid = 0;
}

bool LocalDb::isOpen() const
{
    return m_db.isValid() && m_db.isOpen();
}

bool LocalDb::ensureSchema()
{
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("PRAGMA journal_mode = WAL;"));
    q.exec(QStringLiteral("PRAGMA synchronous = NORMAL;"));
    q.exec(QStringLiteral("PRAGMA busy_timeout = 3000;"));

    if (!migrateLegacyMessageTableIfNeeded()) {
        return false;
    }

    const QString createMsgSql = QStringLiteral(R"(
        CREATE TABLE IF NOT EXISTS message (
            id            INTEGER PRIMARY KEY AUTOINCREMENT,
            server_msg_id INTEGER UNIQUE,
            client_msg_id TEXT NOT NULL,
            peer_uid      INTEGER NOT NULL,
            from_uid      INTEGER NOT NULL,
            to_uid        INTEGER NOT NULL,
            content       TEXT NOT NULL,
            create_time   INTEGER NOT NULL,
            status        INTEGER NOT NULL DEFAULT 1,
            type          INTEGER NOT NULL DEFAULT 0
        )
    )");
    if (!q.exec(createMsgSql)) {
        qWarning() << "[LocalDb] Create message table failed:" << q.lastError();
        return false;
    }

    q.exec(QStringLiteral(
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_msg_sender_client "
        "ON message(from_uid, client_msg_id)"));
    q.exec(QStringLiteral(
        "CREATE INDEX IF NOT EXISTS idx_msg_peer_time_id "
        "ON message(peer_uid, create_time DESC, id DESC)"));

    const QString createConvSql = QStringLiteral(R"(
        CREATE TABLE IF NOT EXISTS conversation (
            peer_uid      INTEGER PRIMARY KEY,
            last_msg_id   INTEGER DEFAULT 0,
            last_preview  TEXT DEFAULT '',
            last_time     INTEGER DEFAULT 0,
            unread_count  INTEGER DEFAULT 0,
            is_pinned     INTEGER DEFAULT 0,
            draft_text    TEXT DEFAULT ''
        )
    )");
    if (!q.exec(createConvSql)) {
        qWarning() << "[LocalDb] Create conversation table failed:" << q.lastError();
        return false;
    }

    return true;
}

bool LocalDb::migrateLegacyMessageTableIfNeeded()
{
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("PRAGMA table_info(message)"))) {
        return true;
    }

    bool hasTable = false;
    bool hasServerMsgId = false;
    bool hasLegacyMsgId = false;
    while (q.next()) {
        hasTable = true;
        const QString col = q.value(1).toString();
        if (col == QStringLiteral("server_msg_id")) hasServerMsgId = true;
        if (col == QStringLiteral("msg_id")) hasLegacyMsgId = true;
    }

    if (!hasTable || hasServerMsgId || !hasLegacyMsgId) {
        return true;
    }

    qDebug() << "[LocalDb] Migrating legacy message table to v2 schema...";
    if (!m_db.transaction()) {
        return false;
    }

    if (!q.exec(QStringLiteral("ALTER TABLE message RENAME TO message_legacy_v1"))) {
        m_db.rollback();
        return false;
    }

    const QString createNewSql = QStringLiteral(R"(
        CREATE TABLE message (
            id            INTEGER PRIMARY KEY AUTOINCREMENT,
            server_msg_id INTEGER UNIQUE,
            client_msg_id TEXT NOT NULL,
            peer_uid      INTEGER NOT NULL,
            from_uid      INTEGER NOT NULL,
            to_uid        INTEGER NOT NULL,
            content       TEXT NOT NULL,
            create_time   INTEGER NOT NULL,
            status        INTEGER NOT NULL DEFAULT 1,
            type          INTEGER NOT NULL DEFAULT 0
        )
    )");
    if (!q.exec(createNewSql)) {
        m_db.rollback();
        return false;
    }

    QSqlQuery insert(m_db);
    insert.prepare(QStringLiteral(
        "INSERT OR IGNORE INTO message "
        "(server_msg_id, client_msg_id, peer_uid, from_uid, to_uid, content, create_time, status, type) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"));

    QSqlQuery sel(m_db);
    if (sel.exec(QStringLiteral(
            "SELECT id, msg_id, from_uid, to_uid, content, create_time, status, type "
            "FROM message_legacy_v1 ORDER BY id ASC"))) {
        while (sel.next()) {
            const qint64 oldRowId = sel.value(0).toLongLong();
            const qint64 oldMsgId = sel.value(1).toLongLong();
            const int fromUid = sel.value(2).toInt();
            const int toUid = sel.value(3).toInt();
            const QString content = sel.value(4).toString();
            qint64 ts = sel.value(5).toLongLong();
            if (ts <= 0) ts = QDateTime::currentMSecsSinceEpoch();
            const int type = sel.value(7).toInt();

            const int peerUid = (fromUid == m_uid) ? toUid : fromUid;
            const bool validServerId = (oldMsgId > 0 && oldMsgId < kMaxValidServerMsgId);
            const QString clientId = QStringLiteral("legacy-%1-%2").arg(oldMsgId).arg(oldRowId);

            insert.bindValue(0, validServerId ? QVariant(oldMsgId) : QVariant());
            insert.bindValue(1, clientId);
            insert.bindValue(2, peerUid);
            insert.bindValue(3, fromUid);
            insert.bindValue(4, toUid);
            insert.bindValue(5, content);
            insert.bindValue(6, ts);
            insert.bindValue(7, static_cast<int>(MsgStatus::Sent));
            insert.bindValue(8, type);
            insert.exec();
        }
    }

    q.exec(QStringLiteral("DROP TABLE IF EXISTS message_legacy_v1"));
    return m_db.commit();
}

qint64 LocalDb::getMaxServerMsgId() const
{
    if (!isOpen()) return 0;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT COALESCE(MAX(server_msg_id), 0) "
        "FROM message "
        "WHERE to_uid = ? AND server_msg_id > 0 AND server_msg_id < ?"));
    q.addBindValue(m_uid);
    q.addBindValue(kMaxValidServerMsgId);
    if (q.exec() && q.next()) {
        return q.value(0).toLongLong();
    }
    return 0;
}

bool LocalDb::insertOutgoingMessage(MessageInfo &msg)
{
    if (!isOpen()) return false;
    if (!m_db.transaction()) return false;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO message "
        "(server_msg_id, client_msg_id, peer_uid, from_uid, to_uid, content, create_time, status, type) "
        "VALUES (NULL, ?, ?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(msg.client_msg_id);
    q.addBindValue(msg.peer_uid);
    q.addBindValue(msg.from_uid);
    q.addBindValue(msg.to_uid);
    q.addBindValue(msg.content);
    q.addBindValue(msg.create_time);
    q.addBindValue(static_cast<int>(msg.status));
    q.addBindValue(msg.type);

    if (!q.exec()) {
        qWarning() << "[LocalDb] insertOutgoingMessage failed:" << q.lastError();
        m_db.rollback();
        return false;
    }

    msg.local_id = q.lastInsertId().toLongLong();
    updateConversationPreview(msg.peer_uid, msg.local_id, msg.content, msg.create_time, 0);
    return m_db.commit();
}

bool LocalDb::markMessageAcked(const QString &clientMsgId, qint64 serverMsgId)
{
    if (!isOpen() || clientMsgId.isEmpty()) return false;

    QSqlQuery q(m_db);
    if (serverMsgId > 0 && serverMsgId < kMaxValidServerMsgId) {
        q.prepare(QStringLiteral(
            "UPDATE message SET status = ?, server_msg_id = COALESCE(server_msg_id, ?) "
            "WHERE from_uid = ? AND client_msg_id = ?"));
        q.addBindValue(static_cast<int>(MsgStatus::Sent));
        q.addBindValue(serverMsgId);
        q.addBindValue(m_uid);
        q.addBindValue(clientMsgId);
    } else {
        q.prepare(QStringLiteral(
            "UPDATE message SET status = ? WHERE from_uid = ? AND client_msg_id = ?"));
        q.addBindValue(static_cast<int>(MsgStatus::Sent));
        q.addBindValue(m_uid);
        q.addBindValue(clientMsgId);
    }

    if (!q.exec()) {
        qWarning() << "[LocalDb] markMessageAcked failed:" << q.lastError();
        return false;
    }
    return true;
}

bool LocalDb::markMessageStatus(const QString &clientMsgId, MsgStatus status)
{
    if (!isOpen() || clientMsgId.isEmpty()) return false;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "UPDATE message SET status = ? WHERE from_uid = ? AND client_msg_id = ?"));
    q.addBindValue(static_cast<int>(status));
    q.addBindValue(m_uid);
    q.addBindValue(clientMsgId);
    return q.exec();
}

bool LocalDb::upsertIncomingBatch(QVector<MessageInfo> &msgs, int activePeerUid)
{
    if (!isOpen() || msgs.isEmpty()) return true;
    if (!m_db.transaction()) return false;

    QSqlQuery existsQuery(m_db);
    existsQuery.prepare(QStringLiteral(
        "SELECT id FROM message WHERE from_uid = ? AND client_msg_id = ? LIMIT 1"));

    QSqlQuery existsByServerIdQuery(m_db);
    existsByServerIdQuery.prepare(QStringLiteral(
        "SELECT id FROM message WHERE server_msg_id = ? LIMIT 1"));

    QSqlQuery upsertQuery(m_db);
    upsertQuery.prepare(QStringLiteral(
        "INSERT INTO message "
        "(server_msg_id, client_msg_id, peer_uid, from_uid, to_uid, content, create_time, status, type) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(from_uid, client_msg_id) DO UPDATE SET "
        "server_msg_id = COALESCE(message.server_msg_id, excluded.server_msg_id)"));

    for (MessageInfo &msg : msgs) {
        const bool validServerId =
            (msg.server_msg_id > 0 && msg.server_msg_id < kMaxValidServerMsgId);

        existsQuery.bindValue(0, msg.from_uid);
        existsQuery.bindValue(1, msg.client_msg_id);
        bool alreadyExists = false;
        qint64 existingId = 0;
        if (existsQuery.exec() && existsQuery.next()) {
            alreadyExists = true;
            existingId = existsQuery.value(0).toLongLong();
        }
        existsQuery.finish();

        // 兜底：防止旧库迁移行（legacy-*）或自发回显在 server_msg_id UNIQUE 约束上冲突
        if (!alreadyExists && validServerId) {
            existsByServerIdQuery.bindValue(0, msg.server_msg_id);
            if (existsByServerIdQuery.exec() && existsByServerIdQuery.next()) {
                alreadyExists = true;
                existingId = existsByServerIdQuery.value(0).toLongLong();
                existsByServerIdQuery.finish();
                msg.local_id = existingId;
                msg.is_new = false;
                continue;
            }
            existsByServerIdQuery.finish();
        }

        upsertQuery.bindValue(0, validServerId ? QVariant(msg.server_msg_id) : QVariant());
        upsertQuery.bindValue(1, msg.client_msg_id);
        upsertQuery.bindValue(2, msg.peer_uid);
        upsertQuery.bindValue(3, msg.from_uid);
        upsertQuery.bindValue(4, msg.to_uid);
        upsertQuery.bindValue(5, msg.content);
        upsertQuery.bindValue(6, msg.create_time);
        upsertQuery.bindValue(7, static_cast<int>(MsgStatus::Sent));
        upsertQuery.bindValue(8, msg.type);

        if (!upsertQuery.exec()) {
            qWarning() << "[LocalDb] upsertIncomingBatch row failed:" << upsertQuery.lastError();
            msg.is_new = false;
            continue;
        }

        if (alreadyExists) {
            msg.local_id = existingId;
            msg.is_new = false;
        } else {
            msg.local_id = upsertQuery.lastInsertId().toLongLong();
            msg.is_new = true;
            const int unreadDelta = (msg.peer_uid == activePeerUid) ? 0 : 1;
            updateConversationPreview(msg.peer_uid, msg.local_id, msg.content,
                                      msg.create_time, unreadDelta);
        }
    }

    return m_db.commit();
}

QVector<MessageInfo> LocalDb::getRecentHistory(int peerUid, int limit) const
{
    QVector<MessageInfo> result;
    if (!isOpen() || peerUid <= 0) return result;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT id, server_msg_id, client_msg_id, peer_uid, from_uid, to_uid, "
        "       content, create_time, status, type "
        "FROM message "
        "WHERE peer_uid = ? "
        "ORDER BY create_time DESC, id DESC "
        "LIMIT ?"));
    q.addBindValue(peerUid);
    q.addBindValue(limit);

    if (q.exec()) {
        while (q.next()) {
            MessageInfo m;
            m.local_id = q.value(0).toLongLong();
            m.server_msg_id = q.value(1).isNull() ? 0 : q.value(1).toLongLong();
            m.client_msg_id = q.value(2).toString();
            m.peer_uid = q.value(3).toInt();
            m.from_uid = q.value(4).toInt();
            m.to_uid = q.value(5).toInt();
            m.content = q.value(6).toString();
            m.create_time = q.value(7).toLongLong();
            m.status = static_cast<MsgStatus>(q.value(8).toInt());
            m.type = q.value(9).toInt();
            result.push_back(std::move(m));
        }
    }

    std::reverse(result.begin(), result.end());
    return result;
}

QVector<MessageInfo> LocalDb::getOlderHistory(int peerUid, qint64 beforeTime,
                                              qint64 beforeLocalId, int limit) const
{
    QVector<MessageInfo> result;
    if (!isOpen() || peerUid <= 0) return result;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT id, server_msg_id, client_msg_id, peer_uid, from_uid, to_uid, "
        "       content, create_time, status, type "
        "FROM message "
        "WHERE peer_uid = ? "
        "  AND (create_time < ? OR (create_time = ? AND id < ?)) "
        "ORDER BY create_time DESC, id DESC "
        "LIMIT ?"));
    q.addBindValue(peerUid);
    q.addBindValue(beforeTime);
    q.addBindValue(beforeTime);
    q.addBindValue(beforeLocalId);
    q.addBindValue(limit);

    if (q.exec()) {
        while (q.next()) {
            MessageInfo m;
            m.local_id = q.value(0).toLongLong();
            m.server_msg_id = q.value(1).isNull() ? 0 : q.value(1).toLongLong();
            m.client_msg_id = q.value(2).toString();
            m.peer_uid = q.value(3).toInt();
            m.from_uid = q.value(4).toInt();
            m.to_uid = q.value(5).toInt();
            m.content = q.value(6).toString();
            m.create_time = q.value(7).toLongLong();
            m.status = static_cast<MsgStatus>(q.value(8).toInt());
            m.type = q.value(9).toInt();
            result.push_back(std::move(m));
        }
    }

    std::reverse(result.begin(), result.end());
    return result;
}

QVector<ConversationInfo> LocalDb::getConversations() const
{
    QVector<ConversationInfo> list;
    if (!isOpen()) return list;

    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral(
            "SELECT peer_uid, last_msg_id, last_preview, last_time, "
            "       unread_count, is_pinned, draft_text "
            "FROM conversation "
            "ORDER BY is_pinned DESC, last_time DESC"))) {
        while (q.next()) {
            ConversationInfo c;
            c.peer_uid = q.value(0).toInt();
            c.last_msg_id = q.value(1).toLongLong();
            c.last_preview = q.value(2).toString();
            c.last_time = q.value(3).toLongLong();
            c.unread_count = q.value(4).toInt();
            c.is_pinned = (q.value(5).toInt() != 0);
            c.draft_text = q.value(6).toString();
            list.push_back(std::move(c));
        }
    }
    return list;
}

bool LocalDb::ensureConversation(int peerUid)
{
    if (!isOpen() || peerUid <= 0) return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT OR IGNORE INTO conversation "
        "(peer_uid, last_msg_id, last_preview, last_time, unread_count, is_pinned, draft_text) "
        "VALUES (?, 0, '', ?, 0, 0, '')"));
    q.addBindValue(peerUid);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    return q.exec();
}

bool LocalDb::clearUnread(int peerUid)
{
    if (!isOpen() || peerUid <= 0) return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE conversation SET unread_count = 0 WHERE peer_uid = ?"));
    q.addBindValue(peerUid);
    return q.exec();
}

bool LocalDb::saveDraft(int peerUid, const QString &draft)
{
    if (!isOpen() || peerUid <= 0) return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE conversation SET draft_text = ? WHERE peer_uid = ?"));
    q.addBindValue(draft);
    q.addBindValue(peerUid);
    return q.exec();
}

bool LocalDb::setPinned(int peerUid, bool pinned)
{
    if (!isOpen() || peerUid <= 0) return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE conversation SET is_pinned = ? WHERE peer_uid = ?"));
    q.addBindValue(pinned ? 1 : 0);
    q.addBindValue(peerUid);
    return q.exec();
}

bool LocalDb::removeConversation(int peerUid)
{
    if (!isOpen() || peerUid <= 0) return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("DELETE FROM conversation WHERE peer_uid = ?"));
    q.addBindValue(peerUid);
    return q.exec();
}

bool LocalDb::deleteMessage(qint64 localId)
{
    if (!isOpen() || localId <= 0) return false;

    int peerUid = 0;
    {
        QSqlQuery findPeer(m_db);
        findPeer.prepare(QStringLiteral("SELECT peer_uid FROM message WHERE id = ? LIMIT 1"));
        findPeer.addBindValue(localId);
        if (!findPeer.exec() || !findPeer.next()) {
            return false;
        }
        peerUid = findPeer.value(0).toInt();
    }

    if (!m_db.transaction()) return false;

    QSqlQuery del(m_db);
    del.prepare(QStringLiteral("DELETE FROM message WHERE id = ?"));
    del.addBindValue(localId);
    if (!del.exec()) {
        m_db.rollback();
        return false;
    }

    // 重新计算该会话的最新消息摘要，避免中栏残留已删除消息内容
    QSqlQuery latest(m_db);
    latest.prepare(QStringLiteral(
        "SELECT id, content, create_time FROM message "
        "WHERE peer_uid = ? ORDER BY create_time DESC, id DESC LIMIT 1"));
    latest.addBindValue(peerUid);

    QSqlQuery updConv(m_db);
    if (latest.exec() && latest.next()) {
        const qint64 newLastId = latest.value(0).toLongLong();
        const QString newPreview = makePreview(latest.value(1).toString());
        const qint64 newLastTime = latest.value(2).toLongLong();
        updConv.prepare(QStringLiteral(
            "UPDATE conversation SET last_msg_id = ?, last_preview = ?, last_time = ? "
            "WHERE peer_uid = ?"));
        updConv.addBindValue(newLastId);
        updConv.addBindValue(newPreview);
        updConv.addBindValue(newLastTime);
        updConv.addBindValue(peerUid);
    } else {
        updConv.prepare(QStringLiteral(
            "UPDATE conversation SET last_msg_id = 0, last_preview = '' WHERE peer_uid = ?"));
        updConv.addBindValue(peerUid);
    }
    updConv.exec();

    return m_db.commit();
}

bool LocalDb::updateConversationPreview(int peerUid, qint64 lastLocalId,
                                        const QString &content, qint64 timestamp,
                                        int unreadDelta)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO conversation "
        "(peer_uid, last_msg_id, last_preview, last_time, unread_count, is_pinned, draft_text) "
        "VALUES (?, ?, ?, ?, ?, 0, '') "
        "ON CONFLICT(peer_uid) DO UPDATE SET "
        "last_msg_id = CASE WHEN conversation.last_msg_id = 0 OR excluded.last_time >= conversation.last_time "
        "                   THEN excluded.last_msg_id ELSE conversation.last_msg_id END, "
        "last_preview = CASE WHEN conversation.last_msg_id = 0 OR excluded.last_time >= conversation.last_time "
        "                    THEN excluded.last_preview ELSE conversation.last_preview END, "
        "last_time = CASE WHEN conversation.last_msg_id = 0 "
        "                 THEN excluded.last_time ELSE MAX(conversation.last_time, excluded.last_time) END, "
        "unread_count = conversation.unread_count + ?"));
    q.addBindValue(peerUid);
    q.addBindValue(lastLocalId);
    q.addBindValue(makePreview(content));
    q.addBindValue(timestamp);
    q.addBindValue(qMax(0, unreadDelta));
    q.addBindValue(qMax(0, unreadDelta));
    return q.exec();
}

QString LocalDb::makePreview(const QString &content)
{
    QString s = content;
    s.replace(QLatin1Char('\r'), QLatin1Char(' '));
    s.replace(QLatin1Char('\n'), QLatin1Char(' '));
    s = s.simplified();
    if (s.size() > 80) {
        s = s.left(80);
    }
    return s;
}
