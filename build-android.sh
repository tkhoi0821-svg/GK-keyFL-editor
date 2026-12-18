#!/usr/bin/env bash
# GK KeyFL Editor -> APK Android (chay tren Fedora, chi can dong lenh).
#   bash build-android.sh            # build ban debug  -> GK-KeyFL-Editor-android.apk
#   bash build-android.sh --install  # build xong cai len dien thoai qua adb (bat USB debugging)
# Co san JDK 17+ (JDK 21 OK) va Gradle 8.7 trong PATH thi dung luon, khong thi script tu tai ve ~/.gk-android.
set -e
cd "$(dirname "$(readlink -f "$0")")"
ROOT="$(pwd)"; TOOLS="$HOME/.gk-android"; mkdir -p "$TOOLS"
SDL_TAG="${SDL_TAG:-release-3.4.22}"
INSTALL=0; for a in "$@"; do [ "$a" = "--install" ] && INSTALL=1; done

[ -f gk_editor.c ] && [ -d android ] || { echo "Chay trong thu muc co gk_editor.c va android/"; exit 1; }
for f in stb_image.h stb_truetype.h; do
  [ -f $f ] || curl -fsSL -o $f https://raw.githubusercontent.com/nothings/stb/master/${f}
done

# --- Java (Gradle 8.7 can JDK 17-21; tu tai JDK 21 neu may khong co ban phu hop) ---
jv() { "$1" -version 2>&1 | sed -n 's/.*version "\([0-9]*\).*/\1/p' | head -1; }
if [ -x "$TOOLS/jdk/bin/javac" ]; then export JAVA_HOME="$TOOLS/jdk"; export PATH="$JAVA_HOME/bin:$PATH"
else
  V=""; command -v javac >/dev/null && V="$(jv javac)"
  if [ -z "$V" ] || [ "$V" -lt 17 ] || [ "$V" -gt 21 ]; then
    echo ">> Tai JDK 21 (Temurin)..."; mkdir -p "$TOOLS/jdk"
    curl -fL "https://api.adoptium.net/v3/binary/latest/21/ga/linux/x64/jdk/hotspot/normal/eclipse" | tar xz -C "$TOOLS/jdk" --strip-components=1
    export JAVA_HOME="$TOOLS/jdk"; export PATH="$JAVA_HOME/bin:$PATH"
  fi
fi
echo ">> $(javac -version 2>&1)"

# --- Gradle 8.7 ---
if ! gradle --version 2>/dev/null | grep -q "Gradle 8\."; then
  if [ ! -x "$TOOLS/gradle-8.7/bin/gradle" ]; then
    echo ">> Tai Gradle 8.7..."; curl -fsSL -o "$TOOLS/gradle.zip" https://services.gradle.org/distributions/gradle-8.7-bin.zip
    unzip -q -o "$TOOLS/gradle.zip" -d "$TOOLS"; rm -f "$TOOLS/gradle.zip"
  fi
  export PATH="$TOOLS/gradle-8.7/bin:$PATH"
fi

# --- Android SDK / NDK ---
export ANDROID_HOME="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}"; export ANDROID_SDK_ROOT="$ANDROID_HOME"
SDKM="$(ls "$ANDROID_HOME"/cmdline-tools/*/bin/sdkmanager 2>/dev/null | head -1)"
if [ -z "$SDKM" ]; then
  echo ">> Tai Android command-line tools..."; mkdir -p "$ANDROID_HOME/cmdline-tools"
  curl -fsSL -o "$TOOLS/clt.zip" https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
  unzip -q -o "$TOOLS/clt.zip" -d "$ANDROID_HOME/cmdline-tools"; rm -f "$TOOLS/clt.zip"
  rm -rf "$ANDROID_HOME/cmdline-tools/latest"; mv "$ANDROID_HOME/cmdline-tools/cmdline-tools" "$ANDROID_HOME/cmdline-tools/latest"
  SDKM="$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager"
fi
yes | "$SDKM" --licenses >/dev/null 2>&1 || true
need=()
[ -d "$ANDROID_HOME/platforms/android-34" ]        || need+=("platforms;android-34")
[ -d "$ANDROID_HOME/build-tools/34.0.0" ]          || need+=("build-tools;34.0.0")
[ -d "$ANDROID_HOME/platform-tools" ]              || need+=("platform-tools")
[ -d "$ANDROID_HOME/ndk/27.2.12479018" ]           || need+=("ndk;27.2.12479018")
[ -d "$ANDROID_HOME/cmake/3.22.1" ]                || need+=("cmake;3.22.1")
[ ${#need[@]} -gt 0 ] && { echo ">> Cai: ${need[*]}"; "$SDKM" "${need[@]}"; }

# --- SDL3 + ma Java cua SDL ---
JNI="$ROOT/android/app/jni"
if [ ! -d "$JNI/SDL" ]; then
  echo ">> Tai SDL3 ($SDL_TAG)..."; git clone -q --depth 1 --branch "$SDL_TAG" https://github.com/libsdl-org/SDL.git "$JNI/SDL"
fi
JAVA_DST="$ROOT/android/app/src/main/java/org/libsdl/app"; mkdir -p "$JAVA_DST"
cp -f "$JNI"/SDL/android-project/app/src/main/java/org/libsdl/app/*.java "$JAVA_DST/"

# --- Build ---
echo "sdk.dir=$ANDROID_HOME" > "$ROOT/android/local.properties"
cd "$ROOT/android"
gradle --no-daemon assembleDebug
APK="$ROOT/android/app/build/outputs/apk/debug/app-debug.apk"
cp -f "$APK" "$ROOT/GK-KeyFL-Editor-android.apk"
echo ">> Xong: $ROOT/GK-KeyFL-Editor-android.apk"
if [ "$INSTALL" = 1 ]; then "$ANDROID_HOME/platform-tools/adb" install -r "$ROOT/GK-KeyFL-Editor-android.apk"; fi
