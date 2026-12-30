#include "sessionitemdelegate.h"

#include "core/contactrepository.h"
#include "core/thememanager.h"
#include "sessionlistmodel.h"

#include <QDate>
#include <QDateTime>
#include <QFont>
#include <QFontMetrics>
#include <QPainter>

SessionItemDelegate::SessionItemDelegate(ContactRepository *contacts, ThemeManager *theme,
                                         QObject *parent)
    : QStyledItemDelegate(parent)
    , m_contacts(contacts)
    , m_theme(theme)
{
}

QSize SessionItemDelegate::sizeHint(const QStyleOptionViewItem &option,
                                    const QModelIndex &index) const
{
    Q_UNUSED(index);
    return QSize(option.rect.width(), 68);
}

QString SessionItemDelegate::formatTimestamp(qint64 epochMs)
{
    if (epochMs <= 0) return QString();
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(epochMs);
    const QDate today = QDate::currentDate();
    if (dt.date() == today) {
        return dt.toString(QStringLiteral("HH:mm"));
    }
    if (dt.date() == today.addDays(-1)) {
        return QStringLiteral("昨天");
    }
    if (dt.date().year() == today.year()) {
        return dt.toString(QStringLiteral("MM-dd"));
    }
    return dt.toString(QStringLiteral("yyyy/MM/dd"));
}

void SessionItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                const QModelIndex &index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const ThemePalette pal = m_theme ? m_theme->palette() : ThemePalette{};
    const QRect r = option.rect;
    const bool selected = (option.state & QStyle::State_Selected);
    const bool hovered = (option.state & QStyle::State_MouseOver);
    const bool isPinned = index.data(SessionListModel::IsPinnedRole).toBool();

    // 背景与左侧选中条
    if (selected) {
        painter->fillRect(r, pal.bgSelected);
        painter->fillRect(QRect(r.left(), r.top() + 8, 3, r.height() - 16), pal.primary);
    } else if (hovered) {
        painter->fillRect(r, pal.bgHover);
    } else if (isPinned) {
        QColor pinBg = pal.bgHover;
        pinBg.setAlpha(150);
        painter->fillRect(r, pal.bgList);
        painter->fillRect(r, pinBg);
    } else {
        painter->fillRect(r, pal.bgList);
    }

    // 底部分隔线
    painter->setPen(pal.borderSubtle);
    painter->drawLine(r.left() + 64, r.bottom(), r.right() - 12, r.bottom());

    const int peerUid = index.data(SessionListModel::PeerUidRole).toInt();
    const QString name = index.data(SessionListModel::DisplayNameRole).toString();
    const QString preview = index.data(SessionListModel::PreviewRole).toString();
    const QString draft = index.data(SessionListModel::DraftRole).toString().trimmed();
    const qint64 lastTime = index.data(SessionListModel::LastTimeRole).toLongLong();
    const int unread = index.data(SessionListModel::UnreadCountRole).toInt();

    // 头像 (40x40)
    const QRect avatarRect(r.left() + 12, r.top() + (r.height() - 40) / 2, 40, 40);
    if (m_contacts) {
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        const QPixmap pix = m_contacts->avatarPixmap(peerUid, name, 40, dpr);
        painter->drawPixmap(avatarRect.topLeft(), pix);
    }

    const int textLeft = avatarRect.right() + 12;
    const int rightPad = r.right() - 12;

    // 第一行：右上时间戳 + 昵称（ElideRight）
    QFont timeFont = option.font;
    timeFont.setPixelSize(11);
    const QFontMetrics timeFm(timeFont);
    const QString baseTime = formatTimestamp(lastTime);
    const QString timeText = isPinned
                                 ? (baseTime.isEmpty() ? QStringLiteral("置顶")
                                                       : QStringLiteral("置顶 · ") + baseTime)
                                 : baseTime;
    const int timeW = timeText.isEmpty() ? 0 : timeFm.horizontalAdvance(timeText);

    QFont nameFont = option.font;
    nameFont.setPixelSize(14);
    nameFont.setWeight(QFont::Medium);
    const QFontMetrics nameFm(nameFont);

    const int nameAvailW = qMax(20, rightPad - textLeft - (timeW > 0 ? timeW + 8 : 0));
    const QString elidedName = nameFm.elidedText(name, Qt::ElideRight, nameAvailW);

    painter->setFont(nameFont);
    painter->setPen(pal.textPrimary);
    painter->drawText(QRect(textLeft, r.top() + 12, nameAvailW, 20),
                      Qt::AlignLeft | Qt::AlignVCenter, elidedName);

    if (!timeText.isEmpty()) {
        painter->setFont(timeFont);
        painter->setPen(pal.textSecondary);
        painter->drawText(QRect(rightPad - timeW, r.top() + 13, timeW, 18),
                          Qt::AlignRight | Qt::AlignVCenter, timeText);
    }

    // 第二行：右下未读胶囊 + 单行摘要（严格 ElideRight 截断）
    int badgeW = 0;
    if (unread > 0) {
        const QString badgeText = (unread > 99) ? QStringLiteral("99+") : QString::number(unread);
        QFont badgeFont = option.font;
        badgeFont.setPixelSize(11);
        badgeFont.setBold(true);
        badgeW = qMax(18, QFontMetrics(badgeFont).horizontalAdvance(badgeText) + 10);
        const QRect badgeRect(rightPad - badgeW, r.top() + 37, badgeW, 18);
        painter->setPen(Qt::NoPen);
        painter->setBrush(pal.statusDanger);
        painter->drawRoundedRect(badgeRect, 9, 9);
        painter->setFont(badgeFont);
        painter->setPen(Qt::white);
        painter->drawText(badgeRect, Qt::AlignCenter, badgeText);
    }

    QFont prevFont = option.font;
    prevFont.setPixelSize(12);
    const QFontMetrics prevFm(prevFont);
    const int prevAvailW = qMax(20, rightPad - textLeft - (badgeW > 0 ? badgeW + 8 : 0));

    QString displayPreview = preview;
    QColor prevColor = pal.textSecondary;
    if (!draft.isEmpty()) {
        displayPreview = QStringLiteral("[草稿] ") + draft;
        prevColor = pal.statusDanger;
    }
    displayPreview.replace(QLatin1Char('\r'), QLatin1Char(' '));
    displayPreview.replace(QLatin1Char('\n'), QLatin1Char(' '));
    const QString elidedPrev = prevFm.elidedText(displayPreview, Qt::ElideRight, prevAvailW);

    painter->setFont(prevFont);
    painter->setPen(prevColor);
    painter->drawText(QRect(textLeft, r.top() + 36, prevAvailW, 20),
                      Qt::AlignLeft | Qt::AlignVCenter, elidedPrev);

    painter->restore();
}
