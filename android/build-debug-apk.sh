#!/bin/sh
# Rebuilds the skydeck Android debug APK and copies it to ~/Projects.
# Toolchain: see ~/.config/opencode/skills/uutiset-android-build/SKILL.md —
# both apps use the same Qt 6.7.3 / NDK 26 / Java 17 setup.
#
# Run after any change under src/ (QML lives in the qrc, so QML edits need a
# full rebuild) or skydeck.pro / android/.
set -eu

SRC="${SKYDECK_SRC:-$HOME/Work/skydeck}"
BUILD="${SKYDECK_ANDROID_BUILD:-/tmp/opencode/skydeck-android}"
OUT="${SKYDECK_APK_OUT:-$HOME/Projects/skydeck-debug.apk}"
SKILL_DIR="$HOME/.config/opencode/skills/uutiset-android-build"
QT="$HOME/Qt/6.7.3"
SDK="$HOME/Android/Sdk"
NDK="$SDK/ndk/26.3.11579264"
ICU="$HOME/Qt/icu73/lib"

export JAVA_HOME=/usr/lib/jvm/java-17-openjdk
export PATH="$JAVA_HOME/bin:$SDK/platform-tools:$PATH"
export ANDROID_HOME="$SDK" ANDROID_SDK_ROOT="$SDK" ANDROID_NDK_ROOT="$NDK"
export LD_LIBRARY_PATH="$ICU:${LD_LIBRARY_PATH:-}"

mkdir -p "$BUILD"
cd "$BUILD"

# 1. Regenerate the Makefile (picks up skydeck.pro changes such as OpenSSL libs).
"$QT/gcc_64/bin/qmake6" -o Makefile "$SRC/skydeck.pro" \
    -qtconf "$QT/android_arm64_v8a/bin/target_qt.conf" -spec android-clang

# 2. Build the native library. QML is compiled in through rcc.
make -j"$(nproc)"

# 3. Deploy. The import scanner is replaced by a wrapper that drops .js
#    entries, which androiddeployqt would otherwise reject (exit code 4).
python3 - "$BUILD/android-skydeck-deployment-settings.json" \
    "$BUILD/settings-noscript.json" "$SKILL_DIR/scripts/qmlimportscanner-noscript" <<'EOF'
import json, sys
src, dst, wrapper = sys.argv[1:4]
d = json.load(open(src))
d['qml-importscanner-binary'] = wrapper
json.dump(d, open(dst, 'w'), indent=4)
EOF

DEPLOY="$BUILD/android-build-deploy"
rm -rf "$DEPLOY"
mkdir -p "$DEPLOY/libs/arm64-v8a"
cp "$BUILD/libskydeck_arm64-v8a.so" "$DEPLOY/libs/arm64-v8a/"
"$QT/gcc_64/bin/androiddeployqt" --input "$BUILD/settings-noscript.json" \
    --output "$DEPLOY" --gradle

APK="$DEPLOY/build/outputs/apk/debug/android-build-deploy-debug.apk"
mkdir -p "$(dirname "$OUT")"
cp "$APK" "$OUT"
sha256sum "$OUT"
