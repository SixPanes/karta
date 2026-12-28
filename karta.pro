QT += core gui network qml quick quickcontrols2 dbus webenginequick
DEFINES += CANVAS_HAS_WEBENGINE
LIBS += -lmd4c-html -lmd4c

CONFIG += c++17 release
TARGET = karta
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/canvasdocument.h \
    src/cli.h \
    src/edgecanvasitem.h \
    src/filepicker.h \
    src/gridcanvasitem.h \
    src/markdowneditor/livemarkdownhighlighter.h \
    src/markdowneditor/markdownblockops.h \
    src/portalfilepicker.h \
    src/richcontent.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/backend.cpp \
    src/canvasdocument.cpp \
    src/cli.cpp \
    src/edgecanvasitem.cpp \
    src/gridcanvasitem.cpp \
    src/markdowneditor/livemarkdownhighlighter.cpp \
    src/markdowneditor/markdownblockops.cpp \
    src/main.cpp \
    src/portalfilepicker.cpp \
    src/richcontent.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
