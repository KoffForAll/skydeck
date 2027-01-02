QT += core gui quick quickcontrols2 testlib network
CONFIG += c++17 testcase
TARGET = skydeck_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/refreshpolicy.h ../src/backend.h ../src/cycling.h ../src/theme.h ../src/translator.h ../src/weather.h
SOURCES += skydeck_tests.cpp ../src/refreshpolicy.cpp ../src/backend.cpp ../src/cycling.cpp ../src/theme.cpp ../src/translator.cpp ../src/weather.cpp
