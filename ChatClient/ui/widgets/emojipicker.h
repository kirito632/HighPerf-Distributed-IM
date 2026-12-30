#ifndef EMOJIPICKER_H
#define EMOJIPICKER_H

#include <QFrame>
#include <QString>

class EmojiPicker : public QFrame
{
    Q_OBJECT
public:
    explicit EmojiPicker(QWidget *parent = nullptr);

signals:
    void sigEmojiSelected(const QString &emoji);
};

#endif // EMOJIPICKER_H
