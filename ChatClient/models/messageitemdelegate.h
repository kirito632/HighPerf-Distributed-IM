#ifndef MESSAGEITEMDELEGATE_H
#define MESSAGEITEMDELEGATE_H

#include <QHash>
#include <QRect>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QVector>
#include <memory>

class ContactRepository;
class ThemeManager;

class MessageItemDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    MessageItemDelegate(ContactRepository *contacts, ThemeManager *theme,
                        QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;

    // 双击气泡打开无边框只读 QPlainTextEdit 以支持局部划词复制
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override;
    void setEditorData(QWidget *editor, const QModelIndex &index) const override;
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const override;

    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option,
                     const QModelIndex &index) override;

    // 仅当计算出的 W_max 实际变化时才失效缓存，避免宽屏拖拽无谓重算
    bool handleViewportWidthChanged(int viewportWidth);
    void invalidateCache();

    // 供右键菜单与点击/双击检测调用
    QString urlAt(const QModelIndex &index, const QStyleOptionViewItem &option,
                  const QPoint &pos) const;
    bool isRetryButtonAt(const QModelIndex &index, const QStyleOptionViewItem &option,
                         const QPoint &pos) const;
    bool isBubbleAt(const QModelIndex &index, const QStyleOptionViewItem &option,
                    const QPoint &pos) const;

signals:
    void sigRetryRequested(qint64 localId);
    void sigUrlHovered(bool hovered);

private:
    struct UrlSpan {
        int start = 0;
        int length = 0;
        QString url;
    };

    struct CachedParagraph {
        std::shared_ptr<QTextLayout> layout;
        qreal yOffset = 0.0;
        QVector<UrlSpan> urls;
    };

    struct CachedBubbleLayout {
        int maxTextWidth = 0;
        QSize textSize;
        QVector<CachedParagraph> paragraphs;
    };

    struct ItemGeometry {
        QRect timeRect;
        QRect avatarRect;
        QRect bubbleRect;
        QRect textRect;
        QRect retryRect;
        QRect statusRect;
        int totalHeight = 0;
    };

    int resolveRowWidth(const QStyleOptionViewItem &option) const;
    int computeMaxTextWidth(int rowWidth) const;
    const CachedBubbleLayout &ensureLayout(qint64 localId, const QString &rawText,
                                           const QFont &font, int maxTextWidth) const;
    ItemGeometry computeGeometry(const QStyleOptionViewItem &option,
                                 const QModelIndex &index,
                                 const CachedBubbleLayout &layout) const;
    static QString formatMessageTime(qint64 epochMs);

    ContactRepository *m_contacts = nullptr;
    ThemeManager *m_theme = nullptr;
    mutable int m_lastMaxTextWidth = 420;
    mutable QHash<qint64, CachedBubbleLayout> m_layoutCache;
};

#endif // MESSAGEITEMDELEGATE_H
