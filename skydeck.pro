QT += core gui qml quick quickcontrols2 network

CONFIG += c++17 release
TARGET = skydeck
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/theme.h \
    src/translator.h \
    src/weather.h

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/theme.cpp \
    src/translator.cpp \
    src/weather.cpp

RESOURCES += src/resources.qrc
