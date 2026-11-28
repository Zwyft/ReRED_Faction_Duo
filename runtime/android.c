/*
 * android.c - what the Android app shell (android/) needs from inside the port.
 *
 * An Android app has no console: stdout and stderr go to /dev/null, so the
 * port's diagnostics - the loader's, the GL caps, a crash report - are
 * redirected to the file the shell names in RERED_LOG_FILE (<files>/log.txt),
 * rewritten at each start so it describes this run and nothing older. logcat
 * gets the path, so "adb logcat -s rered" says where to look.
 *
 * The run's outcome goes to RERED_STATUS_FILE as one line, which the shell
 * reads when the game activity ends (and at the next start, for a crash):
 *
 *   start     written at start-up. Still there afterwards means the process
 *             never reported an exit: a crash, an abort, or the system killing
 *             it.
 *   exit N    main() returned N (a boot failure: 2 unreadable rf2.exe, 3
 *             unresolved imports, ...), or the game ended through ExitProcess
 *             with that code.
 *   exit      the process went through exit() before either could report - a
 *             failure in the port's own start-up (the log says which).
 *
 * The rest of the shell's information arrives as environment variables, set by
 * GameActivity before SDL starts: RERED_GAME_DIR, RERED_USER_DIR,
 * RERED_CONFIG, RERED_LOG_FILE, RERED_STATUS_FILE.
 */
#ifdef __ANDROID__
#include <android/log.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "win32hle.h"
#include "rered.h"

static char g_status[512];

/* Rewritten in place (truncate, write, fsync), so a crash leaves the old line
 * or the new one, never half of both. */
static void status_line(const char *text) {
    if (!g_status[0]) return;
    int fd = open(g_status, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    ssize_t n = write(fd, text, strlen(text));
    (void)n;
    fsync(fd);
    close(fd);
}

static int g_reported;          /* an exit line was written already */

static void status_exit(int code) {
    char b[32];
    snprintf(b, sizeof b, "exit %d\n", code);
    status_line(b);
    g_reported = 1;
}

/* ExitProcess: the game's own quit path, which never returns through main(). */
static void on_guest_exit(int code) { status_exit(code); }

/* Every other exit() in the port (a missing game dir, an SDL failure) skips
 * both of the above; without this the shell would see "start" and could not
 * tell it from a crash. */
static void on_atexit(void) { if (!g_reported) status_line("exit\n"); }

void rr_android_init(void) {
    const char *log = getenv("RERED_LOG_FILE");
    if (log && *log) {
        if (freopen(log, "w", stderr)) setvbuf(stderr, NULL, _IOLBF, 0);
        freopen(log, "w", stdout);
        __android_log_print(ANDROID_LOG_INFO, "rered", "log: %s", log);
    }
    const char *status = getenv("RERED_STATUS_FILE");
    if (status && *status) snprintf(g_status, sizeof g_status, "%s", status);
    status_line("start\n");
    atexit(on_atexit);
    hle_on_exit = on_guest_exit;
    const char *game = getenv("RERED_GAME_DIR");
    fprintf(stderr, "[android] game dir %s\n", game ? game : "(unset)");
}

void rr_android_exit(int code) { status_exit(code); }
#endif
