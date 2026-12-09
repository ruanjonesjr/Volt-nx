#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

OUT_APK="/sdcard/Download/volt_nx_debug.apk"
mkdir -p /sdcard/Download

if [ -f "./gradlew" ]; then
    chmod +x ./gradlew
    ./gradlew assembleDebug
    FOUND=$(find app/build/outputs/apk/debug -name "*.apk" | head -n 1)
    if [ -n "$FOUND" ]; then
        cp "$FOUND" "$OUT_APK"
        echo "APK debug gerado e copiado para $OUT_APK"
        exit 0
    fi
fi

if command -v gradle >/dev/null 2>&1; then
    gradle assembleDebug
    FOUND=$(find app/build/outputs/apk/debug -name "*.apk" | head -n 1)
    if [ -n "$FOUND" ]; then
        cp "$FOUND" "$OUT_APK"
        echo "APK debug gerado e copiado para $OUT_APK"
        exit 0
    fi
fi

echo "Gradle/AGP nao configurado neste ambiente Termux."
echo "Verifique se ANDROID_HOME / android-sdk e gradle estao instalados para rodar ./gradlew assembleDebug."
exit 1
