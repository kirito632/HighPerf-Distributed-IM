QT       += core gui network sql svg

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++17

DESTDIR = ./bin
INCLUDEPATH += $$PWD

win32 {
    LIBS += -lws2_32
}

SOURCES += \
    main.cpp \
    core/apiclient.cpp \
    core/appcontroller.cpp \
    core/chatcontroller.cpp \
    core/contactrepository.cpp \
    core/localdb.cpp \
    core/tcpclient.cpp \
    core/thememanager.cpp \
    models/messageitemdelegate.cpp \
    models/messagelistmodel.cpp \
    models/sessionitemdelegate.cpp \
    models/sessionlistmodel.cpp \
    ui/addfrienddialog.cpp \
    ui/authwindow.cpp \
    ui/chatpane.cpp \
    ui/contactspane.cpp \
    ui/mainwindow.cpp \
    ui/widgets/emojipicker.cpp \
    ui/widgets/inlinebanner.cpp \
    ui/widgets/sidebarbutton.cpp \
    ui/widgets/timerbtn.cpp

HEADERS += \
    global.h \
    core/apiclient.h \
    core/appcontroller.h \
    core/chatcontroller.h \
    core/contactrepository.h \
    core/localdb.h \
    core/tcpclient.h \
    core/thememanager.h \
    models/messageitemdelegate.h \
    models/messagelistmodel.h \
    models/sessionitemdelegate.h \
    models/sessionlistmodel.h \
    ui/addfrienddialog.h \
    ui/authwindow.h \
    ui/chatpane.h \
    ui/contactspane.h \
    ui/mainwindow.h \
    ui/widgets/emojipicker.h \
    ui/widgets/inlinebanner.h \
    ui/widgets/sidebarbutton.h \
    ui/widgets/timerbtn.h

DISTFILES += \
    config.ini

win32 {
    TargetConfig = $${PWD}/config.ini
    TargetConfig = $$replace(TargetConfig, /, \\)
    OutputDir = $${OUT_PWD}/$${DESTDIR}
    OutputDir = $$replace(OutputDir, /, \\)
    QMAKE_POST_LINK += if not exist \"$$OutputDir\" mkdir \"$$OutputDir\" $$escape_expand(\\n\\t)
    QMAKE_POST_LINK += copy /Y \"$$TargetConfig\" \"$$OutputDir\"
}
unix {
    QMAKE_POST_LINK += mkdir -p \"$${OUT_PWD}/$${DESTDIR}\" && cp -f \"$${PWD}/config.ini\" \"$${OUT_PWD}/$${DESTDIR}/config.ini\"
}

RESOURCES += \
    src.qrc
