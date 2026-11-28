#!/usr/bin/env python3
"""android_launcher.py - the desktop launcher for the Android port.

A small local app (standard library only) with the interface in tools/launcher_ui:
point it at your GOG copy, it translates rf2.exe, links libmain.so, packages the
APK and can install it and push the game data to the phone over adb. Every step
is the same documented command, so the wrapper and the launcher cannot drift.

  python3 tools/android_launcher.py               # http://127.0.0.1:8765
  python3 tools/android_launcher.py --port 9000 --no-browser
  python3 tools/android_launcher.py --host 0.0.0.0     # reachable from another machine

It listens on 127.0.0.1 only by default: it runs builds and adb, so it is a
local tool, not a web service.
"""
import argparse
import glob
import json
import os
import shutil
import subprocess
import sys
import threading
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
UI = os.path.join(ROOT, "tools", "launcher_ui")
TUTORIAL = os.path.join(ROOT, "docs", "android-build.html")
SCRIPT = os.path.join(ROOT, "scripts", "build_android.sh")
PHONE_DATA = "/sdcard/Android/data/com.rered.faction2/files/"

JOB_LOCK = threading.Lock()
JOB = {"status": "idle", "kind": "", "code": None, "lines": [], "apk": ""}


# ---------------------------------------------------------------- environment
def _first(*paths):
    for p in paths:
        if p and (os.path.isfile(p) or os.path.isdir(p)):
            return p
    return ""


def detect():
    home = os.path.expanduser("~")
    ndk = os.environ.get("ANDROID_NDK") or _first(os.path.join(home, "android/ndk"))
    sdk = (os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT")
           or _first(os.path.join(home, "android/sdk")))
    jdk = os.environ.get("JAVA_HOME") or _first(os.path.join(home, "android/jdk"))
    cmake = (os.environ.get("CMAKE") or shutil.which("cmake")
             or _first(os.path.join(home, "android/cmake/bin/cmake")))
    adb = shutil.which("adb") or _first(os.path.join(sdk, "platform-tools/adb"))
    return {
        "ndk": ndk,
        "sdk": sdk,
        "jdk": jdk,
        "cmake": cmake,
        "pcrecomp": os.environ.get("PCRECOMP") or _first(
            os.path.join(home, "pcrecomp"), os.path.join(ROOT, "work/pcrecomp")),
        "adb": adb,
        "ready": {
            "ndk": os.path.isdir(os.path.join(ndk, "toolchains")),
            "sdk": (os.path.isdir(os.path.join(sdk, "platforms/android-34"))
                    and os.path.isdir(os.path.join(sdk, "build-tools/34.0.0"))),
            "jdk": os.path.isfile(os.path.join(jdk, "bin/javac")),
            "cmake": bool(cmake) and (os.path.isfile(cmake) or bool(shutil.which(cmake))),
        },
        "gen": os.path.isdir(os.path.join(ROOT, "build", "gen")),
        "deps": os.path.exists(os.path.join(ROOT, "build/android-deps/arm64-v8a/lib/libSDL2.so")),
        "gradlew": os.path.exists(os.path.join(ROOT, "android", "gradlew")),
        "innoextract": bool(shutil.which("innoextract")),
        "python": sys.version.split()[0],
        "apk": newest_apk(),
    }


def newest_apk():
    apks = glob.glob(os.path.join(ROOT, "dist", "*.apk")) + \
           glob.glob(os.path.join(ROOT, "android/app/build/outputs/apk/debug/*.apk"))
    return max(apks, key=os.path.getmtime) if apks else ""


def devices():
    adb = detect()["adb"]
    if not adb:
        return []
    try:
        out = subprocess.run([adb, "devices"], capture_output=True, text=True, timeout=15).stdout
    except (OSError, subprocess.SubprocessError):
        return []
    found = []
    for line in out.splitlines()[1:]:
        parts = line.split()
        if len(parts) == 2 and parts[1] == "device":
            found.append(parts[0])
    return found


# --------------------------------------------------------------------- jobs
def _emit(text):
    with JOB_LOCK:
        JOB["lines"].append(text)


def _run(kind, cmd, env=None, shell_script=False):
    """Run one step, streaming its output into the job."""
    with JOB_LOCK:
        JOB.update(status="running", kind=kind, code=None, lines=[], apk="")
    _emit("$ " + " ".join(cmd))

    run = (["bash"] + cmd) if shell_script else cmd
    try:
        proc = subprocess.Popen(run, cwd=ROOT, env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, bufsize=1,
                                errors="replace")
    except OSError as e:
        _emit("launcher: " + str(e))
        with JOB_LOCK:
            JOB.update(status="error", code=-1)
        return

    for line in proc.stdout:
        _emit(line.rstrip("\n"))
    code = proc.wait()

    apk = ""
    if kind == "build" and code == 0:
        apk = newest_apk()
        if apk:
            _emit("")
            _emit("APK: " + apk)
    with JOB_LOCK:
        JOB.update(status="done" if code == 0 else "error", code=code, apk=apk)


def start_build(data):
    if JOB["status"] == "running":
        raise RuntimeError("a step is already running")

    env = os.environ.copy()
    for key, var in (("ndk", "ANDROID_NDK"), ("sdk", "ANDROID_HOME"),
                     ("jdk", "JAVA_HOME"), ("cmake", "CMAKE"), ("pcrecomp", "PCRECOMP")):
        value = (data.get("env") or {}).get(key, "").strip()
        if value:
            env[var] = os.path.expanduser(value)
    env.setdefault("ANDROID_SDK_ROOT", env.get("ANDROID_HOME", ""))

    app = (data.get("app") or "").strip()
    gen = (data.get("gen") or "").strip()
    if not app and not gen and not data.get("skipTranslate"):
        raise RuntimeError("choose your GOG installer or the game folder first")

    cmd = [SCRIPT]
    if app:
        cmd.append(os.path.expanduser(app))
    if gen:
        cmd += ["--gen", os.path.expanduser(gen)]
    if data.get("skipDeps"):
        cmd.append("--no-deps")
    threading.Thread(target=_run, args=("build", cmd, env, True), daemon=True).start()
    return {"ok": True}


def start_install(data):
    adb = detect()["adb"]
    if not adb:
        raise RuntimeError("adb not found: install platform-tools or set ANDROID_HOME")
    apk = (data.get("apk") or "").strip() or newest_apk()
    if not apk or not os.path.isfile(apk):
        raise RuntimeError("no APK to install - build one first")
    devs = devices()
    if not devs:
        raise RuntimeError("no phone connected (adb devices is empty)")
    cmd = [adb]
    if len(devs) > 1 and data.get("serial"):
        cmd += ["-s", data["serial"]]
    cmd += ["install", "-r", apk]
    threading.Thread(target=_run, args=("install", cmd), daemon=True).start()
    return {"ok": True}


def start_push(data):
    adb = detect()["adb"]
    if not adb:
        raise RuntimeError("adb not found: install platform-tools or set ANDROID_HOME")
    folder = os.path.expanduser((data.get("data") or "").strip())
    if not folder or not os.path.isdir(folder):
        raise RuntimeError("choose the game's data folder (it holds rf2.exe)")
    if not os.path.isfile(os.path.join(folder, "rf2.exe")):
        raise RuntimeError("that folder has no rf2.exe - pick the folder that holds the game")
    devs = devices()
    if not devs:
        raise RuntimeError("no phone connected (adb devices is empty)")
    cmd = [adb]
    if len(devs) > 1 and data.get("serial"):
        cmd += ["-s", data["serial"]]
    cmd += ["push", folder, PHONE_DATA]
    threading.Thread(target=_run, args=("push", cmd), daemon=True).start()
    return {"ok": True}


# ------------------------------------------------------------------- listing
def listing(path):
    path = os.path.abspath(os.path.expanduser(path or ROOT))
    if not os.path.isdir(path):
        path = os.path.dirname(path)
    entries, dirs, files = [], [], []
    try:
        entries = sorted(os.scandir(path), key=lambda e: e.name.lower())
    except OSError as e:
        return {"path": path, "parent": os.path.dirname(path), "dirs": [], "files": [],
                "error": str(e)}
    for e in entries:
        if e.name.startswith("."):
            continue
        try:
            if e.is_dir():
                dirs.append({"name": e.name, "path": e.path})
            elif e.name.lower().endswith((".exe", ".apk")):
                files.append({"name": e.name, "path": e.path, "size": e.stat().st_size})
        except OSError:
            continue
    return {"path": path, "parent": os.path.dirname(path),
            "dirs": dirs[:500], "files": files[:200],
            "home": os.path.expanduser("~"), "root": ROOT}


# ------------------------------------------------------------------- server
class Handler(BaseHTTPRequestHandler):
    server_version = "rered-launcher"

    def log_message(self, *args):
        pass                                   # the page is the log

    def _send(self, code, body, ctype="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def _file(self, path, ctype):
        try:
            with open(path, "rb") as f:
                self._send(200, f.read(), ctype)
        except OSError:
            self._send(404, {"error": "not found"})

    def do_GET(self):
        url = urlparse(self.path)
        query = parse_qs(url.query)
        if url.path in ("/", "/index.html"):
            return self._file(os.path.join(UI, "index.html"), "text/html; charset=utf-8")
        if url.path == "/app.css":
            return self._file(os.path.join(UI, "app.css"), "text/css; charset=utf-8")
        if url.path == "/app.js":
            return self._file(os.path.join(UI, "app.js"), "text/javascript; charset=utf-8")
        if url.path == "/tutorial":
            return self._file(TUTORIAL, "text/html; charset=utf-8")
        if url.path == "/api/env":
            env = detect()
            env["devices"] = devices()
            return self._send(200, env)
        if url.path == "/api/browse":
            return self._send(200, listing((query.get("path") or [""])[0]))
        if url.path == "/api/log":
            since = int((query.get("since") or ["0"])[0] or 0)
            with JOB_LOCK:
                return self._send(200, {"status": JOB["status"], "kind": JOB["kind"],
                                        "code": JOB["code"], "apk": JOB["apk"],
                                        "lines": JOB["lines"][since:],
                                        "total": len(JOB["lines"])})
        return self._send(404, {"error": "not found"})

    def do_POST(self):
        url = urlparse(self.path)
        length = int(self.headers.get("Content-Length") or 0)
        try:
            data = json.loads(self.rfile.read(length) or b"{}")
        except ValueError:
            return self._send(400, {"error": "bad json"})
        try:
            if url.path == "/api/build":
                return self._send(200, start_build(data))
            if url.path == "/api/install":
                return self._send(200, start_install(data))
            if url.path == "/api/push":
                return self._send(200, start_push(data))
        except RuntimeError as e:
            return self._send(409, {"error": str(e)})
        return self._send(404, {"error": "not found"})


def main():
    ap = argparse.ArgumentParser(description="Desktop launcher for the Android port.")
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--no-browser", action="store_true")
    args = ap.parse_args()

    server = ThreadingHTTPServer((args.host, args.port), Handler)
    url = "http://%s:%d/" % ("127.0.0.1" if args.host == "0.0.0.0" else args.host, args.port)
    print("ReRed Faction II launcher: " + url)
    print("builds in " + ROOT)
    if not args.no_browser:
        threading.Timer(0.4, lambda: webbrowser.open(url)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nbye")


if __name__ == "__main__":
    main()
