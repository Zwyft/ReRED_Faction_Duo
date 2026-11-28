package com.rered.faction2;

import android.os.Bundle;
import android.system.Os;
import android.view.WindowManager;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLActivity;

import java.io.File;

/**
 * SDLActivity loads libmain.so and calls its SDL_main (runtime/main.c) on SDL's
 * thread. The port asks for its directories through the environment;
 * RERED_CONFIG gives it conf/rered.cfg, which it reads itself because Android
 * has no launch script to export settings (and no gptokeyb, so runtime/input.c
 * maps the pad). RERED_STATUS_FILE is where it leaves the run's outcome for
 * MainActivity's report. A phone has no pad, so the on-screen controls
 * (TouchPad) are laid over SDL's surface and feed the same pad mapping.
 */
public class GameActivity extends SDLActivity {
    @Override
    protected void onCreate(Bundle state) {
        File game = GamePaths.find(this);
        if (game == null) { finish(); return; }        // MainActivity checks first
        setenv("RERED_GAME_DIR", game.getAbsolutePath());
        setenv("RERED_USER_DIR", GamePaths.userData(this).getAbsolutePath());
        setenv("RERED_CONFIG", GamePaths.config(this).getAbsolutePath());
        setenv("RERED_LOG_FILE", GamePaths.log(this).getAbsolutePath());
        setenv("RERED_STATUS_FILE", GamePaths.status(this).getAbsolutePath());

        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (GamePaths.touchEnabled(this))
            mLayout.addView(new TouchPad(this), new RelativeLayout.LayoutParams(
                    RelativeLayout.LayoutParams.MATCH_PARENT, RelativeLayout.LayoutParams.MATCH_PARENT));
    }

    @Override
    protected String[] getLibraries() {
        // SDL_ttf before main: the game draws its menus through GDI text
        return new String[] { "SDL2", "SDL2_ttf", "main" };
    }

    private static void setenv(String key, String value) {
        try {
            Os.setenv(key, value, true);
        } catch (Exception e) {
            android.util.Log.w("rered", "setenv " + key, e);
        }
    }
}
