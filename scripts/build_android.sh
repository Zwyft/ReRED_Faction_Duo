#!/usr/bin/env bash
# build_android.sh - one command from your GOG copy to an installable APK.
#
#   scripts/build_android.sh work/setup_red_faction2_2.0.0.6.exe   # installer
#   scripts/build_android.sh work/gog/app                          # unpacked folder
#   scripts/build_android.sh --gen build/gen                       # already translated
#
# It unpacks the installer if it was given one, translates rf2.exe to C,
# builds SDL2/FFmpeg for arm64 the first time, links libmain.so and packages
# the APK into dist/. Every step is the documented one, so you can read it and
# run any of them by hand; docs/android-build.html is the tutorial for this.
#
# Environment overrides: PCRECOMP (PCRecomp checkout, required for the
# translation), ANDROID_NDK, ANDROID_HOME, JAVA_HOME, CMAKE.
set -euo pipefail
cd "$(dirname "$0")/.."

NDK=${ANDROID_NDK:-$HOME/android/ndk}
SDK=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/android/sdk}}
JAVA=${JAVA_HOME:-$HOME/android/jdk}
CMAKE=${CMAKE:-cmake}
GEN=${GEN:-build/gen}
OUT=${OUT:-dist}
APP=""
SKIP_DEPS=0

say() { printf '\n\033[1m== %s\033[0m\n' "$*"; }
die() { printf '\033[31mbuild_android: %s\033[0m\n' "$*" >&2; exit 1; }

usage() {
    cat <<'EOF'
build_android.sh - build the Android APK from your own copy of the game.

usage: scripts/build_android.sh [GOG-INSTALLER-OR-APP-FOLDER] [options]

  GOG-INSTALLER-OR-APP-FOLDER
                the GOG .exe, or a folder holding rf2.exe. Omit with --gen.

  --gen DIR     use code already translated into DIR (default build/gen) and
                skip the translation, for rebuilds
  --out DIR     where to copy the APK (default dist)
  --no-deps     do not build SDL2/SDL2_ttf/FFmpeg even if they are missing
  -h, --help    this text

The tutorial, with every requirement and what to do when a step fails:
  docs/android-build.html
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --gen)     [ $# -ge 2 ] || die "--gen needs a folder"; GEN=$2; shift 2 ;;
        --out)     [ $# -ge 2 ] || die "--out needs a folder"; OUT=$2; shift 2 ;;
        --no-deps) SKIP_DEPS=1; shift ;;
        -h|--help) usage; exit 0 ;;
        -*)        die "unknown option $1 (--help)" ;;
        *)         APP=$1; shift ;;
    esac
done

say "checking the tools"
[ -x "$JAVA/bin/javac" ] || die "no JDK 17 at $JAVA (set JAVA_HOME)"
[ -d "$SDK/platforms/android-34" ] || die "no Android platform 34 in $SDK (set ANDROID_HOME)"
[ -d "$SDK/build-tools/34.0.0" ] || die "no build-tools 34.0.0 in $SDK"
[ -x "$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/clang" ] || die "no NDK at $NDK (set ANDROID_NDK)"

if [ -n "$APP" ]; then
    command -v python3 >/dev/null || die "python3 is not installed"
    python3 -c 'import capstone, pefile' 2>/dev/null ||
        die "python3 needs capstone and pefile: pip install capstone pefile"
    case "$APP" in
        *.exe|*.EXE)
            command -v innoextract >/dev/null || die "innoextract is not installed (apt install innoextract)"
            say "unpacking $(basename "$APP")"
            innoextract -I app -d work/gog "$APP" || die "innoextract could not unpack $APP"
            APP=work/gog/app
            ;;
    esac
    [ -f "$APP/rf2.exe" ] || die "no rf2.exe in $APP - point it at the folder that holds the game"
    [ -n "${PCRECOMP:-}" ] || die "set PCRECOMP to your PCRecomp checkout (see docs/android-build.html)"
    say "translating rf2.exe to C ($GEN) - a few minutes"
    python3 tools/translate.py "$APP" --out "$GEN"
fi

[ -f "$GEN/dispatch.c" ] ||
    die "no translated game code in $GEN - give the game folder, or --gen DIR"

if [ "$SKIP_DEPS" = 0 ] && [ ! -f build/android-deps/arm64-v8a/lib/libSDL2.so ]; then
    say "building SDL2, SDL2_ttf and FFmpeg for arm64 (first time only)"
    command -v "$CMAKE" >/dev/null || die "$CMAKE is not installed (needed for the SDL build)"
    ANDROID_NDK="$NDK" CMAKE="$CMAKE" scripts/setup_android.sh
fi
[ -x android/gradlew ] ||
    die "no Gradle wrapper in android/ - run scripts/setup_android.sh once (or drop --no-deps)"

say "linking libmain.so"
make ARCH=android GEN="$GEN" ANDROID_NDK="$NDK" android-jni

say "packaging the APK"
( cd android && JAVA_HOME="$JAVA" ANDROID_HOME="$SDK" ANDROID_SDK_ROOT="$SDK" \
    PATH="$JAVA/bin:$PATH" ./gradlew --no-daemon assembleDebug )

mkdir -p "$OUT"
APK=$OUT/rered-faction2-$(date +%Y%m%d)-arm64-debug.apk
cp android/app/build/outputs/apk/debug/app-debug.apk "$APK"

say "done"
printf '  %s (%s)\n\n' "$APK" "$(du -h "$APK" | cut -f1)"
printf '  install:  adb install -r %s\n' "$APK"
printf '  data:     adb push data /sdcard/Android/data/com.rered.faction2/files/\n'
printf '  then open Red Faction II. docs/android-build.html if anything fails.\n'
