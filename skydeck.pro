QT += core gui qml quick quickcontrols2 network

CONFIG += c++17 release
TARGET = skydeck
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/refreshpolicy.h \
    src/cycling.h \
    src/theme.h \
    src/translator.h \
    src/weather.h

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/refreshpolicy.cpp \
    src/cycling.cpp \
    src/theme.cpp \
    src/translator.cpp \
    src/weather.cpp

RESOURCES += src/resources.qrc

android {
    SOURCES += src/androidrefresh.cpp
    ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
    ANDROID_MIN_SDK_VERSION = 23
    ANDROID_TARGET_SDK_VERSION = 34

    # Qt's Android TLS backend loads OpenSSL 3 from the APK; without these
    # HTTPS requests fail with "TLS initialization failed".
    OPENSSL_ANDROID_DIR = $$(HOME)/Qt/openssl-android/arm64-v8a
    ANDROID_EXTRA_LIBS += $$OPENSSL_ANDROID_DIR/libcrypto_3.so $$OPENSSL_ANDROID_DIR/libssl_3.so
}
