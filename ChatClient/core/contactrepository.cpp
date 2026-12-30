#include "contactrepository.h"

#include <QFont>
#include <QPainter>
#include <QPainterPath>

namespace {
const QColor kAvatarPalette[] = {
    QColor(QStringLiteral("#2563EB")),
    QColor(QStringLiteral("#0D9488")),
    QColor(QStringLiteral("#7C3AED")),
    QColor(QStringLiteral("#D97706")),
    QColor(QStringLiteral("#DB2777")),
    QColor(QStringLiteral("#0284C7")),
    QColor(QStringLiteral("#059669")),
    QColor(QStringLiteral("#4F46E5"))
};
}

ContactRepository::ContactRepository(QObject *parent)
    : QObject(parent)
{
}

void ContactRepository::clear()
{
    m_self = FriendUser{};
    m_friendList.clear();
    m_friendsByUid.clear();
    m_requests.clear();
    m_avatarCache.clear();
    emit sigFriendsChanged();
    emit sigFriendRequestsChanged();
}

void ContactRepository::setSelfUser(const FriendUser &self)
{
    m_self = self;
    m_avatarCache.clear();
    emit sigSelfUpdated();
}

void ContactRepository::setFriends(const QList<FriendUser> &friends)
{
    m_friendList = friends;
    m_friendsByUid.clear();
    for (const FriendUser &u : friends) {
        m_friendsByUid.insert(u.uid, u);
    }
    m_avatarCache.clear();
    emit sigFriendsChanged();
}

FriendUser ContactRepository::friendByUid(int uid) const
{
    if (uid == m_self.uid && m_self.uid > 0) {
        return m_self;
    }
    auto it = m_friendsByUid.constFind(uid);
    if (it != m_friendsByUid.constEnd()) {
        return it.value();
    }
    FriendUser fallback;
    fallback.uid = uid;
    fallback.name = QStringLiteral("用户 #%1").arg(uid);
    return fallback;
}

void ContactRepository::setFriendRequests(const QList<FriendRequest> &requests)
{
    m_requests = requests;
    emit sigFriendRequestsChanged();
}

QString ContactRepository::displayName(int uid) const
{
    if (uid == m_self.uid && m_self.uid > 0) {
        return m_self.displayName();
    }
    auto it = m_friendsByUid.constFind(uid);
    if (it != m_friendsByUid.constEnd()) {
        return it.value().displayName();
    }
    return QStringLiteral("用户 #%1").arg(uid);
}

QString ContactRepository::initials(const QString &name) const
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return QStringLiteral("?");
    if (trimmed.startsWith(QStringLiteral("用户 #"))) {
        return trimmed.mid(4, 2);
    }
    // 中文取前 2 字（或单字），英文取前 2 字符大写
    const bool hasCjk = trimmed.at(0).unicode() >= 0x4E00 && trimmed.at(0).unicode() <= 0x9FFF;
    return hasCjk ? trimmed.left(2) : trimmed.left(2).toUpper();
}

QColor ContactRepository::avatarColor(int uid) const
{
    constexpr int kCount = sizeof(kAvatarPalette) / sizeof(kAvatarPalette[0]);
    const int idx = (uid >= 0 ? uid : -uid) % kCount;
    return kAvatarPalette[idx];
}

QPixmap ContactRepository::avatarPixmap(int uid, const QString &nameOverride,
                                        int logicalSize, qreal dpr) const
{
    const QString label = initials(nameOverride.isEmpty() ? displayName(uid) : nameOverride);
    const qreal safeDpr = qMax<qreal>(1.0, dpr);
    const QString key = QStringLiteral("%1|%2|%3|%4")
                            .arg(uid)
                            .arg(label)
                            .arg(logicalSize)
                            .arg(int(safeDpr * 100));

    auto it = m_avatarCache.constFind(key);
    if (it != m_avatarCache.constEnd()) {
        return it.value();
    }

    const int px = qRound(logicalSize * safeDpr);
    QPixmap pix(px, px);
    pix.setDevicePixelRatio(safeDpr);
    pix.fill(Qt::transparent);

    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const QRectF rect(0, 0, logicalSize, logicalSize);
    const qreal radius = logicalSize * 0.25;
    QPainterPath path;
    path.addRoundedRect(rect, radius, radius);
    p.fillPath(path, avatarColor(uid));

    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(qMax(11, int(logicalSize * 0.34)));
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(rect, Qt::AlignCenter, label);
    p.end();

    m_avatarCache.insert(key, pix);
    return pix;
}
