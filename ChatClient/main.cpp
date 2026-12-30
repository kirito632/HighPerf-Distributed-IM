#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>

#include "core/appcontroller.h"
#include "global.h"

int main(int argc, char *argv[])
{
    // Qt 5.15 / Qt 6 跨版本零警告高分屏配置（必须在 QApplication 构造前设置）
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#endif

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("IMChatClient"));
    app.setOrganizationName(QStringLiteral("IMDesktop"));

    qRegisterMetaType<ReqId>("ReqId");
    qRegisterMetaType<ErrorCodes>("ErrorCodes");
    qRegisterMetaType<MsgStatus>("MsgStatus");
    qRegisterMetaType<TcpState>("TcpState");
    qRegisterMetaType<ServerInfo>("ServerInfo");
    qRegisterMetaType<FriendUser>("FriendUser");
    qRegisterMetaType<FriendRequest>("FriendRequest");
    qRegisterMetaType<MessageInfo>("MessageInfo");
    qRegisterMetaType<ConversationInfo>("ConversationInfo");

    AppController controller;
    controller.start();
    return app.exec();
}
