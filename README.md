# ReRed Faction II

**Beta.** Red Faction II (PC, 2003) running natively on ARM64 Linux handhelds
through PortMaster. The game's executable is statically recompiled to ARM64;
Direct3D 8 runs on OpenGL ES 3.2, Miles Sound System and Bink are
reimplemented (audio and movies via a small built-in FFmpeg).

Tested on the Anbernic RG40XX H (muOS). Other PortMaster devices with
OpenGL ES 3.2 may work.

**This repository contains no game files.** You need your own copy of
Red Faction II - you can buy it DRM-free on GOG.com:
<https://www.gog.com/en/game/red_faction_2>

## Install (prebuilt)

1. Download `rered_faction2.zip` from
   [Releases](https://github.com/rzrbld/ReRED_Faction_Duo/releases) and unpack it:
   `ReRed Faction II.sh` goes into your Ports launcher folder (on muOS
   `ROMS/Ports`), the `rered_faction2` folder into your ports folder (on muOS
   `ports` on the SD card).
2. Put the game's GOG.com installer, `setup_red_faction2_2.0.0.6.exe`, into
   `rered_faction2/source/`. You need your own copy of Red Faction II from
   [GOG.com](https://www.gog.com/en/game/red_faction_2) (DRM-free); the port is built for that
   release (`rf2.exe` SHA-256
   `7f0d187a246c9c8bcc1693b6c0dce3e87dd1585c9bb6fa691b85cee2b2159bef`).
3. Start **ReRed Faction II** from the Ports menu. The first run unpacks the
   installer with PortMaster's innoextract (about 1.4 GB, a few minutes); the
   installer can be deleted afterwards. Later runs open the launcher: FPS
   counter, frame limit, look speed, controls mode and button mapping.

Controls default to the pad acting as keyboard and mouse through gptokeyb
(left stick move, right stick look, RT fire, LT alt fire, A jump, B use,
X reload, Y next weapon, RB grenade, Start menu). The game's own Xbox-pad
support can be chosen in the launcher instead.

Saves and settings live in `rered_faction2/conf/`.

## Android

The same recompiled game as a native arm64 app (`android/`): SDL2's SDLActivity
loads `libmain.so` and the port maps the pad itself, since Android has no
gptokeyb. Android 7.0+ (API 24), arm64 only, OpenGL ES 3.0+.

**The game files still have to come from your own copy, and Android cannot
unpack the GOG installer** (there is no innoextract there). Make the `data`
folder on a computer - with the PortMaster package's first run, which imports
the installer, or with a build as below - and copy it to the device:

```sh
adb push data /sdcard/Android/data/com.rered.faction2/files/
```

or over USB/MTP into `Android/data/com.rered.faction2/files/`. That folder must
have `rf2.exe` at its top (plus the maps, assets and `.bik` movies the GOG
release installs). The app itself ships no game data and says so on first
start.

Build (Linux x86-64 host):

```sh
# NDK deps: SDL2, SDL2_ttf (with FreeType), a static FFmpeg for arm64; SDL's
# Java classes and the Gradle wrapper; needs cmake
ANDROID_NDK=~/android/ndk scripts/setup_android.sh

# translate rf2.exe as usual, then the game library + the APK's jniLibs
PCRECOMP=/path/to/pcrecomp python3 tools/translate.py work/gog/app
make ARCH=android android-jni          # build/android/libmain.so

# Android SDK (platform 34, build-tools 34.0.0) and JDK 17
cd android && ANDROID_HOME=~/android/sdk ./gradlew assembleDebug
# android/app/build/outputs/apk/debug/app-debug.apk  (adb install -r)
```

Or one command, with the game's own files as the only input - it unpacks the
installer, translates, builds the Android dependencies once, links the library
and packages the APK into `dist/`:

```sh
PCRECOMP=~/pcrecomp ANDROID_NDK=~/android/ndk ANDROID_HOME=~/android/sdk \
JAVA_HOME=~/android/jdk scripts/build_android.sh work/setup_red_faction2_2.0.0.6.exe
```

Prefer a window to a command? The launcher app runs the same steps with an
interface - it finds the toolchain, takes the game's installer or folder, shows
the build log live, and installs to a USB phone and copies the game data with
adb:

```sh
python3 tools/android_launcher.py        # http://127.0.0.1:8765
```

The tutorial - every requirement, the on-screen controls, the run report and
what to do when a step fails - is `docs/android-build.html` (open it in a
browser).

Settings, pad bindings, saves and the log live under
`Android/data/com.rered.faction2/files/`: `conf/rered.cfg` (the RERED_* names
the PortMaster script exports, and the launcher's `# bind <key> <button>`
lines), `userdata/` (saves, the game's config), `log.txt` (this run's output,
rewritten at each start - Android apps have no console).

When a run does not end cleanly the app says so instead of closing silently:
the exit code (`2` rf2.exe unreadable, `3` imports unbound, `4` a DLL refused to
attach) or, for a crash, that the run never finished, with the last lines of
`log.txt` and a **Share log.txt** button. Two lines make that possible:
`last-run.txt` holds what the run was doing when it stopped (`runtime/android.c`
writes `start`, then `exit N` from `main()` or from the game's `ExitProcess`),
and the app serves `log.txt` to the share sheet through a read-only content
provider. Closing the app from the switcher is not reported as a failure.

Controls are the PortMaster layout, applied by the port: left stick move, right
stick look, RT fire, LT alt fire, A jump, B use, X reload, Y next weapon, RB
grenade, LB `'`, L3 run, R3 crouch, Start menu, Back objectives (the Android
back button also sends Esc). Edit the `# bind` lines in `conf/rered.cfg` to
change them. For the game's own Xbox pad support instead, set `RERED_PAD=0` and
`RERED_JOY=1` there and choose it in the game's Options > Controls.

The app's own screens — finding the game, ready to play, and a run that stopped:

<img src="docs/screens/setup.png" width="540" alt="Game files needed">
<img src="docs/screens/ready.png" width="540" alt="Ready to play">
<img src="docs/screens/report.png" width="540" alt="Run report">

A phone with no pad gets on-screen controls: two floating sticks (touch
anywhere in the lower left to move, lower right to look) and buttons for fire,
alt fire, run, jump, use, crouch, reload, weapon and grenade, with menu and
objectives in the top left. They are pad buttons, not keys, so the same `# bind`
lines apply - fire is RT, which is also the menus' left click, and the right
stick moves the menus' pointer. `RERED_TOUCH=0` in `conf/rered.cfg` hides them
when you play with a Bluetooth pad.

## Build

Requirements: Linux x86-64, Docker, Python 3 with `capstone` and `pefile`,
`innoextract`, a checkout of [PCRecomp](https://github.com/sp00nznet/pcrecomp),
and your GOG installer.

```sh
# toolchain image (Debian 12 + aarch64 cross compiler)
docker build -t rered-cross:bookworm -f docker/Dockerfile.cross docker

# minimal static FFmpeg (Bink + MP3 decoders)
scripts/build_ffmpeg.sh

# unpack the game from your GOG installer
innoextract -I app -d work/gog setup_red_faction2_2.0.0.6.exe

# translate rf2.exe to C (build/gen/)
PCRECOMP=/path/to/pcrecomp python3 tools/translate.py work/gog/app

# compile
docker run --rm -u $(id -u):$(id -g) -v $PWD:/src -w /src rered-cross:bookworm \
    make -j$(nproc) ARCH=aarch64 OPT=-O2

# PortMaster package: dist/rered_faction2.zip
tools/package.sh
```

Optional, faster (~4% less CPU): a profile-guided build trained by one scripted
session on a handheld with the game imported -
`RERED_DEV=root@HANDHELD tools/pgo.sh`, then `PGO=1 tools/package.sh`.

The generated code is derived from your copy of the game and is not part of
this repository.

## Credits and licences

- This project: MIT (see `LICENSE`).
- PCRecomp runtime (`third_party/pcrecomp`, MIT) - changes listed in
  `third_party/pcrecomp/LOCAL_CHANGES.md`.
- FFmpeg (LGPL-2.1+, statically linked, built by `scripts/build_ffmpeg.sh`),
  zlib, gptokeyb - licence texts are shipped in the package's `licenses/`.
- SDL2 and SDL2_ttf (zlib licence) for Android: downloaded and built by
  `scripts/setup_android.sh`; SDL's Java classes are fetched with them, not
  copied into this repository.
- Default button layout adapted from the community "RF2 Controller Support
  (Xpadder)" profile.

Red Faction II is a trademark of its respective owners. This project is not
affiliated with or endorsed by them.
