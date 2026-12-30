#ifndef SESSIONITEMDELEGATE_H
#define SESSIONITEMDELEGATE_H

#include <QStyledItemDelegate>

class ContactRepository;
class ThemeManager;

class SessionItemDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    SessionItemDelegate(ContactRepository *contacts, ThemeManager *theme,
                        QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;

    static QString formatTimestamp(qint64 epochMs);

private:
    ContactRepository *m_contacts = nullptr;
    ThemeManager *m_theme = nullptr;
};

#endif // SESSIONITEMDELEGATE_H
