#include "emojipicker.h"

#include <QGridLayout>
#include <QPushButton>

EmojiPicker::EmojiPicker(QWidget *parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint)
{
    setObjectName(QStringLiteral("AuthCard"));
    setFrameShape(QFrame::StyledPanel);

    static const QStringList kEmojis = {
        QStringLiteral("😀"), QStringLiteral("😄"), QStringLiteral("😁"), QStringLiteral("😂"),
        QStringLiteral("🤣"), QStringLiteral("😊"), QStringLiteral("😉"), QStringLiteral("😍"),
        QStringLiteral("🤔"), QStringLiteral("😎"), QStringLiteral("😢"), QStringLiteral("😭"),
        QStringLiteral("😡"), QStringLiteral("👍"), QStringLiteral("👎"), QStringLiteral("👏"),
        QStringLiteral("🙏"), QStringLiteral("🤝"), QStringLiteral("🎉"), QStringLiteral("🔥"),
        QStringLiteral("❤️"), QStringLiteral("💯"), QStringLiteral("✅"), QStringLiteral("🚀")
    };

    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(8, 8, 8, 8);
    grid->setSpacing(4);

    constexpr int kCols = 6;
    for (int i = 0; i < kEmojis.size(); ++i) {
        const QString &em = kEmojis.at(i);
        auto *btn = new QPushButton(em, this);
        btn->setProperty("role", QStringLiteral("iconBtn"));
        btn->setFixedSize(34, 34);
        btn->setCursor(Qt::PointingHandCursor);
        QFont f = btn->font();
        f.setPixelSize(18);
        btn->setFont(f);
        connect(btn, &QPushButton::clicked, this, [this, em]() {
            emit sigEmojiSelected(em);
            hide();
        });
        grid->addWidget(btn, i / kCols, i % kCols);
    }
}
