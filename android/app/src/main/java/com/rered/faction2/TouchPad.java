package com.rered.faction2;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;

/**
 * The on-screen controls, for a phone or tablet with no gamepad: a floating
 * left stick for movement, a floating right stick for looking and the mouse,
 * and the action buttons.
 *
 * The buttons are pad buttons, not keys: they go to runtime/touch.c as
 * SDL_GameControllerButton values (the triggers as 100 + their axis), which is
 * exactly what runtime/input.c's mapping table expects. So the touch layout
 * follows conf/rered.cfg like a real pad - the PortMaster bindings by default -
 * and nothing here needs to know which key "fire" is.
 *
 * Sticks float: a touch anywhere in a stick's zone anchors it there, which is
 * easier to hit than a fixed circle, and the base is drawn at the anchor. A
 * button is checked first, so the two never fight over a touch.
 */
public class TouchPad extends View {
    private static final int FIRE = 105, ALT = 104;            /* R2, L2 */
    private static final int JUMP = 0, USE = 1, RELOAD = 2, WEAPON = 3,       /* A B X Y */
            OBJECTIVES = 4, MENU = 6, RUN = 7, CROUCH = 8, GRENADE = 10;      /* back start L3 R3 RB */

    private static final int[] TOKEN = {
            FIRE, ALT, RUN, JUMP, USE, CROUCH, RELOAD, WEAPON, GRENADE, MENU, OBJECTIVES };
    private static final String[] LABEL = {
            "FIRE", "ALT", "RUN", "JUMP", "USE", "CROUCH", "RELOAD", "WEAPON", "GRENADE", "MENU", "OBJ" };
    /* x and y as fractions of the view, then the size relative to a normal button */
    private static final float[][] SPOT = {
            { .93f, .15f, 1.25f }, { .93f, .38f, 1f }, { .93f, .60f, 1f },
            { .78f, .15f, 1f },    { .78f, .38f, 1f }, { .78f, .60f, 1f },
            { .63f, .15f, 1f },    { .63f, .38f, 1f }, { .63f, .60f, 1f },
            { .09f, .13f, .95f },  { .21f, .13f, .95f },
    };

    static {
        System.loadLibrary("main");        /* nativePress/nativeAxes, runtime/touch.c */
    }

    private static native void nativePress(int token, boolean down);

    private static native void nativeAxes(int lx, int ly, int rx, int ry);

    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint label = new Paint(Paint.ANTI_ALIAS_FLAG);

    private final float[] btnX = new float[TOKEN.length];
    private final float[] btnY = new float[TOKEN.length];
    private final float[] btnR = new float[TOKEN.length];
    private final boolean[] held = new boolean[TOKEN.length];
    private final Map<Integer, Integer> buttonOf = new HashMap<>();   /* pointer -> button */

    private float stickR;
    private final float[] lHome = new float[2], rHome = new float[2];      /* where the bases sit idle */
    private final float[] lBase = new float[2], rBase = new float[2];
    private final float[] lKnob = new float[2], rKnob = new float[2];
    private int leftId = -1, rightId = -1;
    private int lx, ly, rx, ry;

    public TouchPad(Context c) {
        super(c);
        setFocusable(false);                    /* the keys stay with SDL */
        ring.setStyle(Paint.Style.STROKE);
        fill.setStyle(Paint.Style.FILL);
        label.setTextAlign(Paint.Align.CENTER);
    }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        for (int i = 0; i < TOKEN.length; i++) {
            btnX[i] = SPOT[i][0] * w;
            btnY[i] = SPOT[i][1] * h;
            btnR[i] = .072f * h * SPOT[i][2];
        }
        stickR = .11f * Math.min(w, h);
        lHome[0] = .13f * w; lHome[1] = .78f * h;
        rHome[0] = .87f * w; rHome[1] = .78f * h;
        restSticks();
    }

    private void restSticks() {
        System.arraycopy(lHome, 0, lBase, 0, 2);
        System.arraycopy(rHome, 0, rBase, 0, 2);
        System.arraycopy(lHome, 0, lKnob, 0, 2);
        System.arraycopy(rHome, 0, rKnob, 0, 2);
    }

    @Override
    protected void onDraw(Canvas c) {
        ring.setStrokeWidth(stickR * .09f);
        ring.setColor(0x66FFFFFF);
        fill.setColor(0x33FFFFFF);
        c.drawCircle(lBase[0], lBase[1], stickR, ring);
        c.drawCircle(rBase[0], rBase[1], stickR, ring);
        c.drawCircle(lKnob[0], lKnob[1], stickR * .45f, fill);
        c.drawCircle(rKnob[0], rKnob[1], stickR * .45f, fill);

        for (int i = 0; i < TOKEN.length; i++) {
            fill.setColor(held[i] ? 0x99FFFFFF : 0x33FFFFFF);
            ring.setColor(held[i] ? 0xCCFFFFFF : 0x66FFFFFF);
            c.drawCircle(btnX[i], btnY[i], btnR[i], fill);
            c.drawCircle(btnX[i], btnY[i], btnR[i], ring);
            label.setTextSize(btnR[i] * .40f);
            label.setColor(held[i] ? 0xFF101010 : 0xCCFFFFFF);
            c.drawText(LABEL[i], btnX[i], btnY[i] + label.getTextSize() * .36f, label);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int i = e.getActionIndex();
                grab(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++)
                    drag(e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                drop(e.getPointerId(e.getActionIndex()));
                break;
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                break;
        }
        invalidate();
        return true;
    }

    /** A new touch: a button if it landed on one, else a stick whose zone it is in. */
    private void grab(int id, float x, float y) {
        int b = buttonAt(x, y);
        if (b >= 0) {
            buttonOf.put(id, b);
            held[b] = true;
            nativePress(TOKEN[b], true);
        } else if (leftId < 0 && x < getWidth() * .45f && y > getHeight() * .42f) {
            leftId = id;
            lBase[0] = lKnob[0] = x;
            lBase[1] = lKnob[1] = y;
        } else if (rightId < 0 && x > getWidth() * .55f && y > getHeight() * .70f) {
            rightId = id;
            rBase[0] = rKnob[0] = x;
            rBase[1] = rKnob[1] = y;
        }
    }

    private void drag(int id, float x, float y) {
        Integer b = buttonOf.get(id);
        if (b != null) {
            if (buttonAt(x, y) != b) {           /* slid off: let go of it */
                held[b] = false;
                nativePress(TOKEN[b], false);
                buttonOf.remove(id);
            }
        } else if (id == leftId) {
            stick(lBase, lKnob, x, y, true);
        } else if (id == rightId) {
            stick(rBase, rKnob, x, y, false);
        }
    }

    private void stick(float[] base, float[] knob, float x, float y, boolean left) {
        float dx = x - base[0], dy = y - base[1];
        float d = (float) Math.hypot(dx, dy);
        if (d > stickR && d > 0) { dx *= stickR / d; dy *= stickR / d; }
        knob[0] = base[0] + dx;
        knob[1] = base[1] + dy;
        int ax = (int) (dx / stickR * 32767), ay = (int) (dy / stickR * 32767);
        if (left) { lx = ax; ly = ay; } else { rx = ax; ry = ay; }
        nativeAxes(lx, ly, rx, ry);
    }

    private void drop(int id) {
        Integer b = buttonOf.remove(id);
        if (b != null) {
            held[b] = false;
            nativePress(TOKEN[b], false);
        } else if (id == leftId) {
            leftId = -1;
            lx = ly = 0;
            System.arraycopy(lHome, 0, lKnob, 0, 2);
            nativeAxes(lx, ly, rx, ry);
        } else if (id == rightId) {
            rightId = -1;
            rx = ry = 0;
            System.arraycopy(rHome, 0, rKnob, 0, 2);
            nativeAxes(lx, ly, rx, ry);
        }
    }

    private void releaseAll() {
        for (int id : new ArrayList<>(buttonOf.keySet())) drop(id);
        drop(leftId);
        drop(rightId);
    }

    @Override
    protected void onDetachedFromWindow() {
        releaseAll();
        super.onDetachedFromWindow();
    }

    /** The button under a point - the nearest one within its radius - or -1. */
    private int buttonAt(float x, float y) {
        int best = -1;
        float bestD = Float.MAX_VALUE;
        for (int i = 0; i < TOKEN.length; i++) {
            float d = (float) Math.hypot(x - btnX[i], y - btnY[i]);
            if (d <= btnR[i] * 1.15f && d < bestD) { bestD = d; best = i; }
        }
        return best;
    }
}
