package com.rered.faction2;

import android.content.Context;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Where the port keeps things on Android.
 *
 * Everything lives under the app's external files directory
 * (/sdcard/Android/data/com.rered.faction2/files), which survives the app being
 * reinstalled, can be reached over USB, and needs no storage permission:
 *
 *   data/        the game, supplied by the user (rf2.exe and its files)
 *   conf/        rered.cfg: settings and pad bindings
 *   userdata/    saves, the game's own config, screenshots
 *   log.txt      the port's diagnostics (Android apps have no console)
 *   last-run.txt what the last run was doing when it stopped, for the report
 */
final class GamePaths {
    private GamePaths() { }

    /** The app's directory: external storage when it is there, else internal. */
    static File base(Context c) {
        File ext = c.getExternalFilesDir(null);
        return ext != null ? ext : c.getFilesDir();
    }

    /**
     * The folder holding rf2.exe - normally files/data - or null when the game
     * has not been put there yet. One level of subdirectories is searched, so
     * "data", "game" or the unpacked GOG folder all work.
     */
    static File find(Context c) {
        File base = base(c);
        if (new File(base, "rf2.exe").isFile()) return base;
        File[] kids = base.listFiles();
        if (kids != null) {
            for (File k : kids) {
                if (k.isDirectory() && new File(k, "rf2.exe").isFile()) return k;
            }
        }
        return null;
    }

    static File log(Context c) { return new File(base(c), "log.txt"); }

    static File status(Context c) { return new File(base(c), "last-run.txt"); }

    static File userData(Context c) {
        File dir = new File(base(c), "userdata");
        //noinspection ResultOfMethodCallIgnored
        dir.mkdirs();
        return dir;
    }

    /** conf/rered.cfg, written from assets on first run so it can be edited. */
    static File config(Context c) {
        File conf = new File(base(c), "conf");
        //noinspection ResultOfMethodCallIgnored
        conf.mkdirs();
        File cfg = new File(conf, "rered.cfg");
        if (!cfg.isFile()) copyAsset(c, "rered.cfg", cfg);
        return cfg;
    }

    /** RERED_TOUCH: the on-screen controls, on unless conf/rered.cfg says 0. */
    static boolean touchEnabled(Context c) {
        try (BufferedReader in = new BufferedReader(new FileReader(config(c)))) {
            for (String line; (line = in.readLine()) != null; ) {
                line = line.trim();
                if (line.startsWith("RERED_TOUCH="))
                    return !line.substring("RERED_TOUCH=".length()).trim().startsWith("0");
            }
        } catch (IOException ignored) {
            // no readable config: the defaults, which include the controls
        }
        return true;
    }

    private static void copyAsset(Context c, String name, File dest) {
        try (InputStream in = c.getAssets().open(name);
             OutputStream out = new FileOutputStream(dest)) {
            byte[] buf = new byte[4096];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
        } catch (Exception e) {
            // no defaults: the built-in ones apply
        }
    }
}
