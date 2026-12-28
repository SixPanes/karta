QT += core gui network qml quick quickcontrols2 testlib dbus
LIBS += -lmd4c-html -lmd4c
CONFIG += c++17 testcase
TARGET = karta_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += \
    canvas_tests.h \
    ../src/backend.h \
    ../src/canvasdocument.h \
    ../src/edgecanvasitem.h \
    ../src/filepicker.h \
    ../src/gridcanvasitem.h \
    ../src/markdowneditor/livemarkdownhighlighter.h \
    ../src/markdowneditor/markdownblockops.h \
    ../src/portalfilepicker.h \
    ../src/richcontent.h \
    ../src/theme.h \
    ../src/translator.h

SOURCES += \
    canvas_tests.cpp \
    ../src/backend.cpp \
    ../src/canvasdocument.cpp \
    ../src/edgecanvasitem.cpp \
    ../src/gridcanvasitem.cpp \
    ../src/markdowneditor/livemarkdownhighlighter.cpp \
    ../src/markdowneditor/markdownblockops.cpp \
    ../src/portalfilepicker.cpp \
    ../src/richcontent.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp

RESOURCES += ../src/resources.qrc
