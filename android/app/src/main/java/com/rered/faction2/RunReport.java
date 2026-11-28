package com.rered.faction2;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;

/**
 * Why the last run of the game ended badly, if it did.
 *
 * The port (runtime/android.c) keeps one line in last-run.txt: "start" when it
 * starts, then "exit N" when main() returns or the game exits through
 * ExitProcess (0 is a quit from the game's own menu), or "exit" when some other
 * exit() in the port ended the process first. A line still saying "start" means
 * nothing reported an exit at all: a crash, an abort, or the system killing the
 * app - which only counts as a failure when the log says so, since closing the
 * app from the switcher looks exactly the same.
 *
 * Plain java.io: the decision can be exercised without a device.
 */
final class RunReport {
    /** What the port prints when it gives up, from runtime/main.c upwards. */
    private static final String[] FATAL = {
            "FATAL", "=== CRASH", "no translated function", "unresolved VA", "not a PE32",
            "cannot read"
    };

    final String title;
    final String detail;        // what it means, without the log
    final String body;          // detail + tail, for anything that shows one block
    final String tail;          // the log lines, also shared as text

    private RunReport(String title, String detail, String tail) {
        this.title = title;
        this.detail = detail;
        this.body = detail + "\n\n" + tail;
        this.tail = tail;
    }

    /** The report for the run the two files describe, or null when all is well. */
    static RunReport read(File statusFile, File logFile) {
        String status = firstLine(statusFile);
        if (status.isEmpty()) return null;                 // no run recorded
        String log = readText(logFile);
        String tail = tail(log);

        if (status.equals("exit"))                         // exit() before it could report
            return report("The game quit at start-up",
                    "The port ended without an exit code: the log has the reason.", tail);

        int code = status.startsWith("exit") ? number(status.substring(4)) : -1;
        if (code > 0) return report("The game stopped (exit code " + code + ")", meaning(code), tail);
        if (code == 0) return null;                        // a clean end
        if (!fatal(log)) return null;                      // closed, or killed idle
        return report("The game did not finish",
                "It stopped without an exit code - a crash, an abort, or the system "
                        + "killing it.", tail);
    }

    private static RunReport report(String title, String detail, String tail) {
        return new RunReport(title, detail, tail);
    }

    /** What an early return from runtime/main.c means. */
    private static String meaning(int code) {
        switch (code) {
            case 2:
                return "The port could not read rf2.exe: it is missing, or not the PE "
                        + "image of the GOG release.";
            case 3:
                return "The game's imports did not all bind (the unresolved lines below "
                        + "name them).";
            case 4:
                return "A DLL refused to attach (see the log).";
            default:
                return "The game returned early; the log has the last thing it did.";
        }
    }

    private static boolean fatal(String log) {
        for (String marker : FATAL) if (log.contains(marker)) return true;
        return false;
    }

    private static String tail(String log) {
        String[] lines = log.split("\n");
        int from = Math.max(0, lines.length - 24);
        StringBuilder b = new StringBuilder("Last lines of log.txt:\n");
        for (int i = from; i < lines.length; i++) {
            String line = lines[i].trim();
            if (!line.isEmpty()) b.append(line).append('\n');
        }
        return b.toString().trim();
    }

    private static int number(String text) {
        text = text.trim();
        if (text.isEmpty()) return 0;
        try { return Integer.parseInt(text); } catch (NumberFormatException e) { return 0; }
    }

    private static String firstLine(File f) {
        String text = readText(f);
        int nl = text.indexOf('\n');
        return (nl < 0 ? text : text.substring(0, nl)).trim();
    }

    /** The file's text (the status file is a line; the log is capped). */
    private static String readText(File f) {
        if (!f.isFile()) return "";
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[(int) Math.min(f.length(), 1 << 20)];
            int n = in.read(buf);
            return n <= 0 ? "" : new String(buf, 0, n);
        } catch (IOException e) {
            return "";
        }
    }
}
