cmake_minimum_required(VERSION 3.16)
project(ChatClient LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core Gui Widgets Network Sql Svg)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets Network Sql Svg)

set(CHAT_CLIENT_SOURCES
    main.cpp
    core/apiclient.cpp
    core/appcontroller.cpp
    core/chatcontroller.cpp
    core/contactrepository.cpp
    core/localdb.cpp
    core/tcpclient.cpp
    core/thememanager.cpp
    models/messageitemdelegate.cpp
    models/messagelistmodel.cpp
    models/sessionitemdelegate.cpp
    models/sessionlistmodel.cpp
    ui/addfrienddialog.cpp
    ui/authwindow.cpp
    ui/chatpane.cpp
    ui/contactspane.cpp
    ui/mainwindow.cpp
    ui/widgets/emojipicker.cpp
    ui/widgets/inlinebanner.cpp
    ui/widgets/sidebarbutton.cpp
    ui/widgets/timerbtn.cpp
)

set(CHAT_CLIENT_HEADERS
    global.h
    core/apiclient.h
    core/appcontroller.h
    core/chatcontroller.h
    core/contactrepository.h
    core/localdb.h
    core/tcpclient.h
    core/thememanager.h
    models/messageitemdelegate.h
    models/messagelistmodel.h
    models/sessionitemdelegate.h
    models/sessionlistmodel.h
    ui/addfrienddialog.h
    ui/authwindow.h
    ui/chatpane.h
    ui/contactspane.h
    ui/mainwindow.h
    ui/widgets/emojipicker.h
    ui/widgets/inlinebanner.h
    ui/widgets/sidebarbutton.h
    ui/widgets/timerbtn.h
)

add_executable(chat_client WIN32
    ${CHAT_CLIENT_SOURCES}
    ${CHAT_CLIENT_HEADERS}
    src.qrc
)

target_include_directories(chat_client PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(chat_client PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Sql
    Qt${QT_VERSION_MAJOR}::Svg
)

if(WIN32)
    target_link_libraries(chat_client PRIVATE ws2_32)
endif()

add_custom_command(TARGET chat_client POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config.ini"
        "$<TARGET_FILE_DIR:chat_client>/config.ini"
)
