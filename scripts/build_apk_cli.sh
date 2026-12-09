#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

BUILD_DIR="build_cli"
OUT_APK="/sdcard/Download/volt_nx_debug.apk"
KEYSTORE="$BUILD_DIR/debug.keystore"

ANDROID_JAR=$(find /data/data/com.termux/files/home/android-sdk/platforms -name "android.jar" 2>/dev/null | sort -V | tail -n 1)
if [ -z "$ANDROID_JAR" ]; then
    echo "Erro: android.jar nao encontrado em ~/android-sdk/platforms."
    exit 1
fi

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR/res_compiled" "$BUILD_DIR/classes" "$BUILD_DIR/dex" "$BUILD_DIR/jni_arm64" "$BUILD_DIR/apk_stage" /sdcard/Download

# 1. Compilar recursos e manifest com aapt2
if [ -d "android/res" ] && [ -n "$(find android/res -type f 2>/dev/null)" ]; then
    aapt2 compile --dir android/res -o "$BUILD_DIR/res_compiled/"
    RES_FLATS=$(find "$BUILD_DIR/res_compiled" -name "*.flat" | tr '\n' ' ')
else
    RES_FLATS=""
fi

aapt2 link \
    -I "$ANDROID_JAR" \
    --manifest android/AndroidManifest.xml \
    $RES_FLATS \
    --java "$BUILD_DIR/classes" \
    -o "$BUILD_DIR/base_unsigned.apk"

# 2. Compilar biblioteca nativa arm64-v8a com CMake + clang++
cmake -S . -B "$BUILD_DIR/cmake_arm64" \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_C_COMPILER=clang
cmake --build "$BUILD_DIR/cmake_arm64" --target volt_nx -j"$(nproc 2>/dev/null || echo 2)"

SO_FILE=$(find "$BUILD_DIR/cmake_arm64" -name "libvolt_nx.so" | head -n 1)
if [ -z "$SO_FILE" ]; then
    echo "Erro: libvolt_nx.so nao foi gerada pelo CMake."
    exit 1
fi
mkdir -p "$BUILD_DIR/apk_stage/lib/arm64-v8a"
cp "$SO_FILE" "$BUILD_DIR/apk_stage/lib/arm64-v8a/libvolt_nx.so"

# 3. Compilar classes Java e converter para classes.dex
JAVA_SRCS=$(find android/src "$BUILD_DIR/classes" -name "*.java" 2>/dev/null)
if [ -n "$JAVA_SRCS" ]; then
    if command -v javac >/dev/null 2>&1; then
        javac -cp "$ANDROID_JAR" -d "$BUILD_DIR/classes" $JAVA_SRCS
    elif command -v ecj >/dev/null 2>&1; then
        ecj -cp "$ANDROID_JAR" -d "$BUILD_DIR/classes" $JAVA_SRCS
    else
        echo "Erro: nem javac nem ecj encontrado para compilar Java."
        exit 1
    fi

    D8_JAR=$(find /data/data/com.termux/files /sdcard -maxdepth 5 \( -name "d8.jar" -o -name "r8.jar" \) 2>/dev/null | head -n 1)
    DX_JAR=$(find /data/data/com.termux/files /sdcard -maxdepth 5 -name "dx.jar" 2>/dev/null | head -n 1)

    if command -v d8 >/dev/null 2>&1; then
        d8 --lib "$ANDROID_JAR" --output "$BUILD_DIR/dex" $(find "$BUILD_DIR/classes" -name "*.class")
    elif [ -n "$D8_JAR" ] && command -v java >/dev/null 2>&1; then
        java -cp "$D8_JAR" com.android.tools.r8.D8 --lib "$ANDROID_JAR" --output "$BUILD_DIR/dex" $(find "$BUILD_DIR/classes" -name "*.class")
    elif command -v dx >/dev/null 2>&1; then
        dx --dex --output="$BUILD_DIR/dex/classes.dex" "$BUILD_DIR/classes"
    elif [ -n "$DX_JAR" ] && command -v java >/dev/null 2>&1; then
        java -jar "$DX_JAR" --dex --output="$BUILD_DIR/dex/classes.dex" "$BUILD_DIR/classes"
    else
        echo "Erro: nem d8 nem dx (nem d8.jar/dx.jar com java) encontrado para gerar classes.dex."
        echo "Coloque d8.jar/dx.jar no ambiente ou use um chroot/container Android SDK."
        exit 1
    fi
fi

# 4. Montar APK final e assinar com apksigner
cp "$BUILD_DIR/base_unsigned.apk" "$BUILD_DIR/aligned.apk"
cd "$BUILD_DIR/apk_stage"
if [ -f "../dex/classes.dex" ]; then
    cp "../dex/classes.dex" classes.dex
fi
zip -qr "../aligned.apk" lib classes.dex 2>/dev/null || zip -qr "../aligned.apk" lib
cd "$OLDPWD"

if command -v keytool >/dev/null 2>&1; then
    keytool -genkeypair -v -keystore "$KEYSTORE" -storepass android -keypass android \
        -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=Android Debug,O=Android,C=US" >/dev/null 2>&1
    apksigner sign --ks "$KEYSTORE" --ks-pass pass:android --key-pass pass:android \
        --out "$OUT_APK" "$BUILD_DIR/aligned.apk"
    echo "APK assinado salvo em $OUT_APK"
else
    cp "$BUILD_DIR/aligned.apk" "$OUT_APK"
    echo "APK salvo em $OUT_APK (sem keytool para assinar; instale openjdk-17 e android-tools se precisar assinar)."
fi
