# Debug APK

`rered-faction2-0.2-arm64-debug.apk` — the app built from this tree: the shell
screen (finding the game, ready to play, the run report with the log share
button), the on-screen controls, and saves under `Android/data/`.

**It contains no game code.** The translated `rf2.exe` is derived from the
player's own copy, so it cannot live in this repository: installing this APK
lets you see the shell and try the touch layout, but starting the game stops in
the loader and the report says so (exit code 2, no `rf2.exe` readable). For a
playable APK, run the wrapper on a machine with your GOG copy:

```sh
PCRECOMP=~/pcrecomp ANDROID_NDK=~/android/ndk ANDROID_HOME=~/android/sdk \
JAVA_HOME=~/android/jdk scripts/build_android.sh work/setup_red_faction2_2.0.0.6.exe
```

Install (arm64 only, Android 7+):

```sh
adb install -r rered-faction2-0.2-arm64-debug.apk
adb push data /sdcard/Android/data/com.rered.faction2/files/
```

Tutorial: [`docs/android-build.html`](../../docs/android-build.html).
