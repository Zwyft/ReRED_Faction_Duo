package com.rered.faction2;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;

import java.io.File;

/**
 * The front door: start the game when its files are in place, otherwise say
 * where they go - and when a run ended badly, say how and offer the log.
 *
 * The game is started with startActivityForResult() so that its end comes back
 * here: a boot failure (main() returning an exit code) is otherwise invisible,
 * the activity just closing.
 */
public class MainActivity extends Activity {
    private static final int PLAY = 1;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (GamePaths.find(this) == null) askForData();
        else if (!report()) play();          // a crash from the last run comes first
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != PLAY) return;
        if (!report()) finish();             // it ended cleanly: nothing to say
    }

    private void play() {
        startActivityForResult(new Intent(this, GameActivity.class), PLAY);
    }

    /** Why the last run ended badly, if it did. True when a report was shown. */
    private boolean report() {
        File status = GamePaths.status(this);
        RunReport r = RunReport.read(status, GamePaths.log(this));
        if (r == null) return false;
        status.delete();                     // once per run
        String message = r.body + "\n\nFull log: " + GamePaths.log(this).getAbsolutePath();
        new AlertDialog.Builder(this)
                .setTitle(r.title)
                .setMessage(message)
                .setPositiveButton("Share log.txt", (d, w) -> { share(r); finish(); })
                .setNeutralButton("Play again", (d, w) -> play())
                .setNegativeButton("Close", (d, w) -> finish())
                .setCancelable(false)
                .show();
        return true;
    }

    private void share(RunReport r) {
        Uri uri = LogProvider.uri();
        Intent send = new Intent(Intent.ACTION_SEND);
        send.setType("text/plain");
        send.putExtra(Intent.EXTRA_SUBJECT, r.title);
        send.putExtra(Intent.EXTRA_TEXT, r.title + "\n\n" + r.tail);
        send.putExtra(Intent.EXTRA_STREAM, uri);
        send.setClipData(ClipData.newRawUri("log.txt", uri));
        send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        startActivity(Intent.createChooser(send, "Share log.txt"));
    }

    private void askForData() {
        String where = new File(GamePaths.base(this), "data").getAbsolutePath();
        String msg =
                "Red Faction II needs its own game files, which this port cannot ship.\n\n"
              + "Copy the game's data folder - the one containing rf2.exe, from your own "
              + "GOG.com copy - to:\n\n" + where + "\n\n"
              + "Over USB:  adb push data /sdcard/Android/data/com.rered.faction2/files/\n"
              + "Files app: Android/data/com.rered.faction2/files (Android 11+ needs a "
              + "manager that can write there, or use USB/MTP).\n\n"
              + "Settings and saves live next to it, in conf/ and userdata/.";

        new AlertDialog.Builder(this)
                .setTitle("Game files not found")
                .setMessage(msg)
                .setPositiveButton("Scan again", (d, w) -> {
                    if (GamePaths.find(MainActivity.this) != null) play();
                    else askForData();
                })
                .setNegativeButton("Quit", (d, w) -> finish())
                .setCancelable(false)
                .show();
    }
}
