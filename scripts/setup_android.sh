#!/usr/bin/env bash
# setup_android.sh - fetch and build what the Android port links against.
#
#   build/android-deps/<abi>/{include,lib}: SDL2 and SDL2_ttf (with FreeType),
#     built for Android from source, plus the static FFmpeg the port uses for
#     Bink movies and Miles MP3 (scripts/build_ffmpeg.sh ANDROID=1)
#   android/app/src/main/java/org/libsdl/app: SDL's Java classes (SDLActivity)
#   android/gradlew, android/gradle: the Gradle wrapper
#
# Needs: the NDK (ANDROID_NDK, default ~/android/ndk), cmake, curl, tar.
# After this and "make ARCH=android android-jni":
#
#   cd android && ./gradlew assembleDebug
#
# (with ANDROID_HOME / ANDROID_SDK_ROOT pointing at an SDK with platform 34
# and build-tools 34.0.0, and JDK 17 for Gradle).
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
NDK=${ANDROID_NDK:-$HOME/android/ndk}
ABI=${ANDROID_ABI:-arm64-v8a}
API=${ANDROID_API:-24}
CMAKE=${CMAKE:-cmake}
SDL_VER=${SDL_VER:-2.30.9}
TTF_VER=${TTF_VER:-2.22.0}
SRC=$ROOT/work/android
DEPS=$ROOT/build/android-deps/$ABI

[ -x "$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang" ] ||
    { echo "setup_android: no NDK at $NDK (set ANDROID_NDK)"; exit 1; }
mkdir -p "$SRC" "$DEPS" build/logs

fetch() {   # fetch URL FILE
    [ -f "$2" ] || curl -fsSL --retry 3 -o "$2" "$1"
}
fetch "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-$SDL_VER.tar.gz" "$SRC/SDL2-$SDL_VER.tar.gz"
fetch "https://github.com/libsdl-org/SDL_ttf/releases/download/release-$TTF_VER/SDL2_ttf-$TTF_VER.tar.gz" "$SRC/SDL2_ttf-$TTF_VER.tar.gz"
[ -d "$SRC/SDL2-$SDL_VER" ] || tar xf "$SRC/SDL2-$SDL_VER.tar.gz" -C "$SRC"
[ -d "$SRC/SDL2_ttf-$TTF_VER" ] || tar xf "$SRC/SDL2_ttf-$TTF_VER.tar.gz" -C "$SRC"

TCFILE=$NDK/build/cmake/android.toolchain.cmake
# 16 KB segments: Android 15+ devices can use 16 KB pages and refuse to load a
# library whose segments assume 4 KB.
common=(-DCMAKE_TOOLCHAIN_FILE="$TCFILE" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$API"
        -DCMAKE_INSTALL_PREFIX="$DEPS" -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,max-page-size=16384
        -DCMAKE_MODULE_LINKER_FLAGS=-Wl,-z,max-page-size=16384)

echo "== SDL2 $SDL_VER ($ABI)"
"$CMAKE" -S "$SRC/SDL2-$SDL_VER" -B "$SRC/build-sdl-$ABI" "${common[@]}" \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF \
    > build/logs/cmake-sdl.log 2>&1 || { tail -20 build/logs/cmake-sdl.log; exit 1; }
"$CMAKE" --build "$SRC/build-sdl-$ABI" -j"$(nproc)" > build/logs/build-sdl.log 2>&1 ||
    { tail -20 build/logs/build-sdl.log; exit 1; }
"$CMAKE" --install "$SRC/build-sdl-$ABI" > /dev/null

echo "== SDL2_ttf $TTF_VER ($ABI)"
"$CMAKE" -S "$SRC/SDL2_ttf-$TTF_VER" -B "$SRC/build-ttf-$ABI" "${common[@]}" \
    -DSDL2TTF_VENDORED=ON -DSDL2TTF_HARFBUZZ=OFF -DSDL2TTF_SAMPLES=OFF -DBUILD_SHARED_LIBS=ON \
    -DSDL2_DIR="$DEPS/lib/cmake/SDL2" -DSDL2_INCLUDE_DIR="$DEPS/include/SDL2" \
    -DSDL2_LIBRARY="$DEPS/lib/libSDL2.so" \
    > build/logs/cmake-ttf.log 2>&1 || { tail -20 build/logs/cmake-ttf.log; exit 1; }
"$CMAKE" --build "$SRC/build-ttf-$ABI" -j"$(nproc)" > build/logs/build-ttf.log 2>&1 ||
    { tail -20 build/logs/build-ttf.log; exit 1; }
"$CMAKE" --install "$SRC/build-ttf-$ABI" > /dev/null

echo "== SDL's Java classes and the Gradle wrapper"
mkdir -p android/app/src/main/java/org/libsdl
cp -r "$SRC/SDL2-$SDL_VER/android-project/app/src/main/java/org/libsdl/app" android/app/src/main/java/org/libsdl/
cp "$SRC/SDL2-$SDL_VER/android-project/gradlew" "$SRC/SDL2-$SDL_VER/android-project/gradlew.bat" android/
mkdir -p android/gradle/wrapper
cp "$SRC/SDL2-$SDL_VER/android-project/gradle/wrapper/"* android/gradle/wrapper/
chmod +x android/gradlew

if [ "${SKIP_FFMPEG:-0}" != 1 ]; then
    echo "== FFmpeg (Bink + MP3 decoders), static"
    ANDROID=1 ANDROID_NDK="$NDK" ANDROID_ABI="$ABI" ANDROID_API="$API" scripts/build_ffmpeg.sh
fi

echo
echo "ready: $DEPS"
ls "$DEPS/lib"
