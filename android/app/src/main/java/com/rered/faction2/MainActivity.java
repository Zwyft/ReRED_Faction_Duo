package com.rered.faction2;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.View;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;

/**
 * The shell's one screen (res/layout/activity_main.xml), in three states:
 * the game is missing (where to put it), the game is there (play), or the last
 * run stopped (why, with the log and a share button).
 *
 * The game is started with startActivityForResult() so that its end comes back
 * here: a boot failure (main() returning an exit code) is otherwise invisible,
 * the activity just closing.
 */
public class MainActivity extends Activity {
    private static final int PLAY = 1;
    private static final String ADB =
            "adb push data /sdcard/Android/data/com.rered.faction2/files/";

    private TextView headline, bodyText, hint, pathText, readyPath;
    private TextView reportTitle, reportLog;
    private View cardSetup, cardReady, cardReport;
    private RunReport shown;                 // the report Share sends

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.activity_main);

        headline = findViewById(R.id.headline);
        bodyText = findViewById(R.id.bodyText);
        hint = findViewById(R.id.hint);
        pathText = findViewById(R.id.pathText);
        readyPath = findViewById(R.id.readyPath);
        reportTitle = findViewById(R.id.reportTitle);
        reportLog = findViewById(R.id.reportLog);
        cardSetup = findViewById(R.id.cardSetup);
        cardReady = findViewById(R.id.cardReady);
        cardReport = findViewById(R.id.cardReport);

        findViewById(R.id.scanBtn).setOnClickListener(v -> scan());
        findViewById(R.id.copyBtn).setOnClickListener(v -> copyAdb());
        findViewById(R.id.quitBtn).setOnClickListener(v -> finish());
        findViewById(R.id.playBtn).setOnClickListener(v -> play());
        findViewById(R.id.shareBtn).setOnClickListener(v -> share());
        findViewById(R.id.againBtn).setOnClickListener(v -> play());
        findViewById(R.id.closeBtn).setOnClickListener(v -> finish());

        if (GamePaths.find(this) == null) showSetup();
        else if (!report()) { showReady(); play(); }   // a crash from last time first
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != PLAY) return;
        if (!report()) finish();             // it ended cleanly: nothing to say
    }

    private void play() {
        startActivityForResult(new Intent(this, GameActivity.class), PLAY);
    }

    /* ------------------------------------------------------------- states */

    private void showSetup() {
        show(cardSetup);
        headline.setText("Game files needed");
        bodyText.setText("This port ships no game data. Copy the folder that holds rf2.exe "
                + "from your own GOG copy, then scan again.");
        hint.setVisibility(View.VISIBLE);
        hint.setText(ADB);
        pathText.setText(new File(GamePaths.base(this), "data").getAbsolutePath());
    }

    private void showReady() {
        show(cardReady);
        headline.setText("Ready to play");
        bodyText.setText("Your copy of the game is in place. Saves and settings live beside "
                + "it, in userdata/ and conf/.");
        hint.setVisibility(View.GONE);
        File game = GamePaths.find(this);
        readyPath.setText(game == null ? "" : new File(game, "rf2.exe").getAbsolutePath());
    }

    /** True when the last run ended badly, and the report is on screen. */
    private boolean report() {
        File status = GamePaths.status(this);
        RunReport r = RunReport.read(status, GamePaths.log(this));
        if (r == null) return false;
        status.delete();                     // once per run
        shown = r;

        show(cardReport);
        headline.setText(r.title);
        headline.setTextSize(TypedValue.COMPLEX_UNIT_SP, 25f);   // the title is a sentence here
        bodyText.setText(r.detail);
        hint.setText("Full log: " + GamePaths.log(this).getAbsolutePath());
        hint.setVisibility(View.VISIBLE);

        reportTitle.setText("Last lines of log.txt");
        String tail = r.tail;
        int nl = tail.indexOf('\n');
        if (tail.startsWith("Last lines") && nl > 0) tail = tail.substring(nl + 1);
        reportLog.setText(tail.trim());
        return true;
    }

    private void show(View card) {
        cardSetup.setVisibility(card == cardSetup ? View.VISIBLE : View.GONE);
        cardReady.setVisibility(card == cardReady ? View.VISIBLE : View.GONE);
        cardReport.setVisibility(card == cardReport ? View.VISIBLE : View.GONE);
    }

    /* ------------------------------------------------------------ actions */

    private void scan() {
        if (GamePaths.find(this) != null) {
            showReady();
            play();
        } else {
            Toast.makeText(this, "Still no rf2.exe there — check the folder",
                    Toast.LENGTH_SHORT).show();
        }
    }

    private void copyAdb() {
        ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        if (cm != null) cm.setPrimaryClip(ClipData.newPlainText("adb push", ADB));
        Toast.makeText(this, "adb command copied", Toast.LENGTH_SHORT).show();
    }

    private void share() {
        RunReport r = shown;
        if (r == null) return;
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
}
