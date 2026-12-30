#include "messageitemdelegate.h"

#include "core/contactrepository.h"
#include "core/thememanager.h"
#include "global.h"
#include "messagelistmodel.h"

#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QEvent>
#include <QFontMetricsF>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QTextDocument>
#include <QTextOption>
#include <QUrl>
#include <cmath>

namespace {
constexpr int kOuterMarginX = 16;
constexpr int kAvatarSize = 36;
constexpr int kAvatarGap = 10;
constexpr int kBubblePadX = 12;
constexpr int kBubblePadY = 9;
constexpr int kTimeBarHeight = 28;
constexpr int kRowPadTop = 6;
constexpr int kRowPadBottom = 6;
constexpr int kStatusRowHeight = 16;
constexpr qreal kLineLeading = 4.0;
}

MessageItemDelegate::MessageItemDelegate(ContactRepository *contacts, ThemeManager *theme,
                                         QObject *parent)
    : QStyledItemDelegate(parent)
    , m_contacts(contacts)
    , m_theme(theme)
{
}

int MessageItemDelegate::resolveRowWidth(const QStyleOptionViewItem &option) const
{
    // 注意：Qt 6 QAbstractItemView::initViewItemOption 在 sizeHint 阶段会把 option.rect 设为整个 QListView 的 rect（含滚动条宽度）
    // 因此当 option.widget 是 QListView 且 option.rect 等于 widget->rect() 时，必须取 viewport()->width()
    if (const auto *lv = qobject_cast<const QListView *>(option.widget)) {
        if (option.rect.width() <= 0 || option.rect.width() == lv->width()) {
            return lv->viewport() ? lv->viewport()->width() : lv->width();
        }
    }
    if (option.rect.width() > 0) {
        return option.rect.width();
    }
    if (option.widget && option.widget->width() > 0) {
        return option.widget->width();
    }
    return 640;
}

int MessageItemDelegate::computeMaxTextWidth(int rowWidth) const
{
    const int safeRowW = (rowWidth > 0) ? rowWidth : 640;
    const int target = static_cast<int>(safeRowW * 0.62);
    return qBound(180, target, 560);
}

bool MessageItemDelegate::handleViewportWidthChanged(int rowWidth)
{
    const int newMaxW = computeMaxTextWidth(rowWidth);
    if (newMaxW == m_lastMaxTextWidth) {
        return false;
    }
    m_lastMaxTextWidth = newMaxW;
    m_layoutCache.clear();
    return true;
}

void MessageItemDelegate::invalidateCache()
{
    m_layoutCache.clear();
}

const MessageItemDelegate::CachedBubbleLayout &MessageItemDelegate::ensureLayout(
    qint64 localId, const QString &rawText, const QFont &font, int maxTextWidth) const
{
    auto it = m_layoutCache.find(localId);
    if (it != m_layoutCache.end() && it->maxTextWidth == maxTextWidth) {
        return *it;
    }

    CachedBubbleLayout entry;
    entry.maxTextWidth = maxTextWidth;

    QTextOption opt;
    // 核心防溢出契约：正常英文按词断行，单 Token 超宽时自动降级字符级折行
    opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);

    QFont msgFont = font;
    msgFont.setPixelSize(14);
    const qreal emptyLineH = QFontMetricsF(msgFont).height();

    static const QRegularExpression urlRe(QStringLiteral(R"((https?://[^\s<>"]+))"));

    qreal y = 0.0;
    qreal maxLineW = 0.0;

    QString normalized = rawText;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList paragraphs = normalized.split(QLatin1Char('\n'));

    for (const QString &para : paragraphs) {
        auto layout = std::make_shared<QTextLayout>(para, msgFont);
        layout->setTextOption(opt);
        layout->beginLayout();

        int lineCount = 0;
        while (true) {
            QTextLine line = layout->createLine();
            if (!line.isValid()) break;
            line.setLineWidth(maxTextWidth);
            line.setPosition(QPointF(0.0, lineCount * (line.height() + kLineLeading)));
            maxLineW = qMax(maxLineW, line.naturalTextWidth());
            ++lineCount;
        }
        layout->endLayout();

        CachedParagraph cp;
        cp.layout = std::move(layout);
        cp.yOffset = y;

        auto matchIt = urlRe.globalMatch(para);
        while (matchIt.hasNext()) {
            const QRegularExpressionMatch m = matchIt.next();
            cp.urls.push_back(UrlSpan{static_cast<int>(m.capturedStart(1)),
                                      static_cast<int>(m.capturedLength(1)),
                                      m.captured(1)});
        }
        entry.paragraphs.push_back(std::move(cp));

        if (lineCount == 0) {
            y += emptyLineH + kLineLeading;
        } else {
            const QTextLine lastLine = entry.paragraphs.last().layout->lineAt(lineCount - 1);
            y += lastLine.position().y() + lastLine.height() + kLineLeading;
        }
    }

    const int finalW = qBound(24, static_cast<int>(std::ceil(maxLineW)), maxTextWidth);
    const int finalH = qMax(static_cast<int>(std::ceil(emptyLineH)),
                            static_cast<int>(std::ceil(y - kLineLeading)));
    entry.textSize = QSize(finalW, finalH);

    return *m_layoutCache.insert(localId, std::move(entry));
}

MessageItemDelegate::ItemGeometry MessageItemDelegate::computeGeometry(
    const QStyleOptionViewItem &option, const QModelIndex &index,
    const CachedBubbleLayout &layout) const
{
    ItemGeometry g;
    const QRect r = option.rect;
    const bool showTime = index.data(MessageListModel::ShowTimeSeparatorRole).toBool();
    const bool isSender = index.data(MessageListModel::IsSenderRole).toBool();

    int curY = r.top() + kRowPadTop;
    if (showTime) {
        g.timeRect = QRect(r.left(), curY, r.width(), kTimeBarHeight);
        curY += kTimeBarHeight + 4;
    }

    const int bubbleW = layout.textSize.width() + kBubblePadX * 2;
    const int bubbleH = layout.textSize.height() + kBubblePadY * 2;

    if (isSender) {
        g.avatarRect = QRect(r.right() - kOuterMarginX - kAvatarSize, curY, kAvatarSize, kAvatarSize);
        const int bubbleRight = g.avatarRect.left() - kAvatarGap;
        g.bubbleRect = QRect(bubbleRight - bubbleW, curY, bubbleW, bubbleH);
        g.retryRect = QRect(g.bubbleRect.left() - 28,
                            g.bubbleRect.center().y() - 10, 20, 20);
        g.statusRect = QRect(g.bubbleRect.left() - 40, g.bubbleRect.bottom() + 2,
                             g.bubbleRect.width() + 40, kStatusRowHeight);
    } else {
        g.avatarRect = QRect(r.left() + kOuterMarginX, curY, kAvatarSize, kAvatarSize);
        const int bubbleLeft = g.avatarRect.right() + kAvatarGap;
        g.bubbleRect = QRect(bubbleLeft, curY, bubbleW, bubbleH);
    }

    g.textRect = g.bubbleRect.adjusted(kBubblePadX, kBubblePadY, -kBubblePadX, -kBubblePadY);

    const int contentBottom = qMax(g.avatarRect.bottom(),
                                   isSender ? g.statusRect.bottom() : g.bubbleRect.bottom());
    g.totalHeight = (contentBottom - r.top()) + kRowPadBottom + 2;
    return g;
}

QSize MessageItemDelegate::sizeHint(const QStyleOptionViewItem &option,
                                    const QModelIndex &index) const
{
    const int rowW = resolveRowWidth(option);
    const int maxTextW = computeMaxTextWidth(rowW);
    m_lastMaxTextWidth = maxTextW;

    const qint64 localId = index.data(MessageListModel::LocalIdRole).toLongLong();
    const QString text = index.data(MessageListModel::ContentRole).toString();
    const CachedBubbleLayout &layout = ensureLayout(localId, text, option.font, maxTextW);

    QStyleOptionViewItem opt = option;
    opt.rect = QRect(0, 0, rowW, 0);
    const ItemGeometry g = computeGeometry(opt, index, layout);
    return QSize(opt.rect.width(), g.totalHeight);
}

void MessageItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                const QModelIndex &index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const ThemePalette pal = m_theme ? m_theme->palette() : ThemePalette{};
    const int maxTextW = computeMaxTextWidth(resolveRowWidth(option));
    const qint64 localId = index.data(MessageListModel::LocalIdRole).toLongLong();
    const QString text = index.data(MessageListModel::ContentRole).toString();
    const bool isSender = index.data(MessageListModel::IsSenderRole).toBool();
    const int fromUid = index.data(MessageListModel::FromUidRole).toInt();
    const qint64 createTime = index.data(MessageListModel::CreateTimeRole).toLongLong();
    const MsgStatus status = static_cast<MsgStatus>(index.data(MessageListModel::StatusRole).toInt());

    const CachedBubbleLayout &layout = ensureLayout(localId, text, option.font, maxTextW);
    const ItemGeometry g = computeGeometry(option, index, layout);

    // 1. 时间分隔条
    if (g.timeRect.isValid()) {
        QFont tf = option.font;
        tf.setPixelSize(11);
        painter->setFont(tf);
        painter->setPen(pal.textSecondary);
        painter->drawText(g.timeRect, Qt::AlignCenter, formatMessageTime(createTime));
    }

    // 2. 头像
    if (m_contacts) {
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        const QPixmap av = m_contacts->avatarPixmap(fromUid, QString(), kAvatarSize, dpr);
        painter->drawPixmap(g.avatarRect.topLeft(), av);
    }

    // 3. 气泡背景（发送方：主色蓝底白字；接收方：卡片白底/深灰底+细描边）
    QPainterPath bubblePath;
    bubblePath.addRoundedRect(g.bubbleRect, 12, 12);
    if (isSender) {
        painter->fillPath(bubblePath, pal.primary);
    } else {
        painter->fillPath(bubblePath, pal.bgSurface);
        painter->setPen(QPen(pal.borderSubtle, 1.0));
        painter->drawPath(bubblePath);
    }

    // 选中态微高亮描边
    if (option.state & QStyle::State_Selected) {
        painter->setPen(QPen(pal.primaryHover, 1.5));
        painter->drawPath(bubblePath);
    }

    // 4. 逐段调用 QTextLayout::draw()，与 sizeHint() 100% 同源无错位
    const QColor textColor = isSender ? pal.textOnPrimary : pal.textPrimary;
    const QColor linkColor = isSender ? pal.linkOnOutgoing : pal.linkOnIncoming;

    painter->setClipRect(g.bubbleRect.adjusted(2, 2, -2, -2));
    for (const CachedParagraph &cp : layout.paragraphs) {
        QVector<QTextLayout::FormatRange> formats;
        for (const UrlSpan &u : cp.urls) {
            QTextLayout::FormatRange fr;
            fr.start = u.start;
            fr.length = u.length;
            fr.format.setForeground(linkColor);
            fr.format.setFontUnderline(true);
            formats.push_back(fr);
        }
        painter->setPen(textColor);
        const QPointF origin(g.textRect.left(), g.textRect.top() + cp.yOffset);
        cp.layout->draw(painter, origin, formats);
    }
    painter->setClipping(false);

    // 5. 我方消息状态与失败重试感叹号
    if (isSender) {
        if (status == MsgStatus::Failed) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.statusDanger);
            painter->drawEllipse(g.retryRect);
            QFont ef = option.font;
            ef.setPixelSize(13);
            ef.setBold(true);
            painter->setFont(ef);
            painter->setPen(Qt::white);
            painter->drawText(g.retryRect, Qt::AlignCenter, QStringLiteral("!"));
        }

        QString statusText;
        QColor statusColor = pal.textSecondary;
        if (status == MsgStatus::Sending) {
            statusText = QStringLiteral("发送中...");
        } else if (status == MsgStatus::Failed) {
            statusText = QStringLiteral("发送失败 · 点击感叹号重试");
            statusColor = pal.statusDanger;
        } else {
            statusText = QStringLiteral("已送达");
        }
        QFont sf = option.font;
        sf.setPixelSize(11);
        painter->setFont(sf);
        painter->setPen(statusColor);
        painter->drawText(g.statusRect, Qt::AlignRight | Qt::AlignVCenter, statusText);
    }

    painter->restore();
}

QWidget *MessageItemDelegate::createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                                           const QModelIndex &index) const
{
    const ThemePalette pal = m_theme ? m_theme->palette() : ThemePalette{};
    const bool isSender = index.data(MessageListModel::IsSenderRole).toBool();

    auto *edit = new QPlainTextEdit(parent);
    edit->setObjectName(QStringLiteral("BubbleCopyEditor"));
    edit->setReadOnly(true);
    edit->setFrameShape(QFrame::NoFrame);
    edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    edit->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    edit->setContextMenuPolicy(Qt::DefaultContextMenu);
    if (edit->document()) {
        edit->document()->setDocumentMargin(0);
    }

    QFont f = option.font;
    f.setPixelSize(14);
    edit->setFont(f);

    const QString bg = (isSender ? pal.primary : pal.bgSurface).name();
    const QString fg = (isSender ? pal.textOnPrimary : pal.textPrimary).name();
    const QString border = isSender
                               ? QStringLiteral("none")
                               : QStringLiteral("1px solid %1").arg(pal.borderSubtle.name());
    const QString selBg = isSender ? QStringLiteral("#1E40AF") : pal.primary.name();
    edit->setStyleSheet(
        QStringLiteral("QPlainTextEdit#BubbleCopyEditor {"
                       " background-color: %1; color: %2; border: %3;"
                       " border-radius: 12px; padding: %4px %5px;"
                       " selection-background-color: %6; selection-color: #FFFFFF; }")
            .arg(bg, fg, border)
            .arg(kBubblePadY - 1)
            .arg(kBubblePadX)
            .arg(selBg));
    return edit;
}

void MessageItemDelegate::setEditorData(QWidget *editor, const QModelIndex &index) const
{
    auto *edit = qobject_cast<QPlainTextEdit *>(editor);
    if (!edit) return;
    edit->setPlainText(index.data(MessageListModel::ContentRole).toString());
    edit->selectAll();
}

void MessageItemDelegate::updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                                               const QModelIndex &index) const
{
    const int maxTextW = computeMaxTextWidth(resolveRowWidth(option));
    const qint64 localId = index.data(MessageListModel::LocalIdRole).toLongLong();
    const QString text = index.data(MessageListModel::ContentRole).toString();
    const CachedBubbleLayout &layout = ensureLayout(localId, text, option.font, maxTextW);
    const ItemGeometry g = computeGeometry(option, index, layout);
    editor->setGeometry(g.bubbleRect);
}

QString MessageItemDelegate::urlAt(const QModelIndex &index, const QStyleOptionViewItem &option,
                                   const QPoint &pos) const
{
    if (!index.isValid()) return QString();
    const int maxTextW = computeMaxTextWidth(resolveRowWidth(option));
    const qint64 localId = index.data(MessageListModel::LocalIdRole).toLongLong();
    const QString text = index.data(MessageListModel::ContentRole).toString();
    const CachedBubbleLayout &layout = ensureLayout(localId, text, option.font, maxTextW);
    const ItemGeometry g = computeGeometry(option, index, layout);

    if (!g.textRect.contains(pos)) return QString();

    const qreal localX = pos.x() - g.textRect.left();
    const qreal localY = pos.y() - g.textRect.top();

    for (const CachedParagraph &cp : layout.paragraphs) {
        if (cp.urls.isEmpty()) continue;
        const int lineCount = cp.layout->lineCount();
        for (int i = 0; i < lineCount; ++i) {
            const QTextLine line = cp.layout->lineAt(i);
            const qreal lineTop = cp.yOffset + line.position().y();
            const qreal lineBottom = lineTop + line.height();
            if (localY >= lineTop && localY <= lineBottom) {
                const int charPos = line.xToCursor(localX);
                for (const UrlSpan &u : cp.urls) {
                    if (charPos >= u.start && charPos <= u.start + u.length) {
                        return u.url;
                    }
                }
            }
        }
    }
    return QString();
}

bool MessageItemDelegate::isRetryButtonAt(const QModelIndex &index,
                                          const QStyleOptionViewItem &option,
                                          const QPoint &pos) const
{
    if (!index.isValid()) return false;
    const bool isSender = index.data(MessageListModel::IsSenderRole).toBool();
    const MsgStatus status = static_cast<MsgStatus>(index.data(MessageListModel::StatusRole).toInt());
    if (!isSender || status != MsgStatus::Failed) return false;

    const int maxTextW = computeMaxTextWidth(resolveRowWidth(option));
    const qint64 localId = index.data(MessageListModel::LocalIdRole).toLongLong();
    const QString text = index.data(MessageListModel::ContentRole).toString();
    const CachedBubbleLayout &layout = ensureLayout(localId, text, option.font, maxTextW);
    const ItemGeometry g = computeGeometry(option, index, layout);
    return g.retryRect.adjusted(-4, -4, 4, 4).contains(pos);
}

bool MessageItemDelegate::isBubbleAt(const QModelIndex &index,
                                     const QStyleOptionViewItem &option,
                                     const QPoint &pos) const
{
    if (!index.isValid()) return false;
    const int maxTextW = computeMaxTextWidth(resolveRowWidth(option));
    const qint64 localId = index.data(MessageListModel::LocalIdRole).toLongLong();
    const QString text = index.data(MessageListModel::ContentRole).toString();
    const CachedBubbleLayout &layout = ensureLayout(localId, text, option.font, maxTextW);
    const ItemGeometry g = computeGeometry(option, index, layout);
    return g.bubbleRect.contains(pos);
}

bool MessageItemDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                      const QStyleOptionViewItem &option,
                                      const QModelIndex &index)
{
    if (event->type() == QEvent::MouseMove) {
        auto *me = static_cast<QMouseEvent *>(event);
        const bool overInteractive =
            isRetryButtonAt(index, option, me->pos()) || !urlAt(index, option, me->pos()).isEmpty();
        emit sigUrlHovered(overInteractive);
    } else if (event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            if (isRetryButtonAt(index, option, me->pos())) {
                emit sigRetryRequested(index.data(MessageListModel::LocalIdRole).toLongLong());
                return true;
            }
            const QString url = urlAt(index, option, me->pos());
            if (!url.isEmpty()) {
                QDesktopServices::openUrl(QUrl(url));
                return true;
            }
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

QString MessageItemDelegate::formatMessageTime(qint64 epochMs)
{
    if (epochMs <= 0) return QString();
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(epochMs);
    const QDate today = QDate::currentDate();
    if (dt.date() == today) {
        return dt.toString(QStringLiteral("HH:mm"));
    }
    if (dt.date() == today.addDays(-1)) {
        return QStringLiteral("昨天 ") + dt.toString(QStringLiteral("HH:mm"));
    }
    return dt.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}
