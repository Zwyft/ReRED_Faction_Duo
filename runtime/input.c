/*
 * input.c - the port's single SDL event pump and input state.
 *
 * State the guest reads through DirectInput (dinput8.c):
 *   - a 256-byte DIK key array, the OR of real keyboard keys and keys the
 *     controller mapping holds;
 *   - accumulated mouse deltas and buttons (real mouse + right stick/triggers);
 *   - a queue of key transitions for buffered reads.
 * Window messages for the guest (WM_KEYDOWN/UP, WM_CHAR, WM_CLOSE) are posted
 * to the device window, since menus and text entry read those.
 *
 * Controller: on PortMaster, gptokeyb turns the pad into keyboard + mouse
 * events (packaging/rered.gptk), so the game never opens the controller
 * itself (no duplicate input). RERED_PAD=1 enables the built-in table below
 * instead - for desktop testing without gptokeyb, and on Android, where
 * nothing else turns the pad into keys: SDL controller inputs to DIK keys /
 * mouse actions, bound from conf/rered.cfg. Sticks use a dead zone; the right
 * stick drives mouse motion with an acceleration curve, scaled by
 * RERED_LOOK_SPEED.
 *
 * On Android the app's on-screen controls (runtime/touch.c) are a second
 * controller in the same table: touch.c keeps their buttons and sticks in the
 * same tokens, and pad_axis/token_down below read whichever source is pushed
 * further. That is how a phone with no gamepad is playable.
 */
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <SDL2/SDL.h>
#include "win32hle.h"
#include "input.h"
#include "d3d8_internal.h"

#define WM_CLOSE 0x0010
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102

static uint8_t g_kb_real[256], g_kb_pad[256];
static rr_mouse g_mouse;
static rr_key_event g_q[256];
static unsigned g_qh, g_qt;
static SDL_GameController *g_pad;
static uint32_t g_seq;
static int g_quit_posted;

/* ---- SDL scancode -> DIK (set-1 scan codes) and Win32 VK ---- */
static uint8_t dik_of(SDL_Scancode s) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) {
        static const uint8_t L[26] = { 0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,
                                       0x31,0x18,0x19,0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,0x15,0x2C };
        return L[s - SDL_SCANCODE_A];
    }
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_0) return (uint8_t)(0x02 + (s - SDL_SCANCODE_1));
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F10) return (uint8_t)(0x3B + (s - SDL_SCANCODE_F1));
    switch (s) {
    case SDL_SCANCODE_ESCAPE: return 0x01; case SDL_SCANCODE_MINUS: return 0x0C; case SDL_SCANCODE_EQUALS: return 0x0D;
    /* Android's back button reaches the game's own menu (Esc), like Start */
    case SDL_SCANCODE_AC_BACK: return 0x01;
    case SDL_SCANCODE_BACKSPACE: return 0x0E; case SDL_SCANCODE_TAB: return 0x0F; case SDL_SCANCODE_LEFTBRACKET: return 0x1A;
    case SDL_SCANCODE_RIGHTBRACKET: return 0x1B; case SDL_SCANCODE_RETURN: return 0x1C; case SDL_SCANCODE_LCTRL: return 0x1D;
    case SDL_SCANCODE_SEMICOLON: return 0x27; case SDL_SCANCODE_APOSTROPHE: return 0x28; case SDL_SCANCODE_GRAVE: return 0x29;
    case SDL_SCANCODE_LSHIFT: return 0x2A; case SDL_SCANCODE_BACKSLASH: return 0x2B; case SDL_SCANCODE_COMMA: return 0x33;
    case SDL_SCANCODE_PERIOD: return 0x34; case SDL_SCANCODE_SLASH: return 0x35; case SDL_SCANCODE_RSHIFT: return 0x36;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x37; case SDL_SCANCODE_LALT: return 0x38; case SDL_SCANCODE_SPACE: return 0x39;
    case SDL_SCANCODE_CAPSLOCK: return 0x3A; case SDL_SCANCODE_KP_7: return 0x47; case SDL_SCANCODE_KP_8: return 0x48;
    case SDL_SCANCODE_KP_9: return 0x49; case SDL_SCANCODE_KP_MINUS: return 0x4A; case SDL_SCANCODE_KP_4: return 0x4B;
    case SDL_SCANCODE_KP_5: return 0x4C; case SDL_SCANCODE_KP_6: return 0x4D; case SDL_SCANCODE_KP_PLUS: return 0x4E;
    case SDL_SCANCODE_KP_1: return 0x4F; case SDL_SCANCODE_KP_2: return 0x50; case SDL_SCANCODE_KP_3: return 0x51;
    case SDL_SCANCODE_KP_0: return 0x52; case SDL_SCANCODE_KP_PERIOD: return 0x53; case SDL_SCANCODE_F11: return 0x57;
    case SDL_SCANCODE_F12: return 0x58; case SDL_SCANCODE_KP_ENTER: return 0x9C; case SDL_SCANCODE_RCTRL: return 0x9D;
    case SDL_SCANCODE_KP_DIVIDE: return 0xB5; case SDL_SCANCODE_RALT: return 0xB8; case SDL_SCANCODE_HOME: return 0xC7;
    case SDL_SCANCODE_UP: return 0xC8; case SDL_SCANCODE_PAGEUP: return 0xC9; case SDL_SCANCODE_LEFT: return 0xCB;
    case SDL_SCANCODE_RIGHT: return 0xCD; case SDL_SCANCODE_END: return 0xCF; case SDL_SCANCODE_DOWN: return 0xD0;
    case SDL_SCANCODE_PAGEDOWN: return 0xD1; case SDL_SCANCODE_INSERT: return 0xD2; case SDL_SCANCODE_DELETE: return 0xD3;
    default: return 0;
    }
}
/* DIK -> Win32 virtual key, for the WM_KEY* messages a synthesized key posts */
static uint32_t vk_of_dik(uint8_t d) {
    static const char row1[] = "1234567890", rowq[] = "QWERTYUIOP", rowa[] = "ASDFGHJKL", rowz[] = "ZXCVBNM";
    if (d >= 0x02 && d <= 0x0B) return (uint32_t)row1[d - 0x02];
    if (d >= 0x10 && d <= 0x19) return (uint32_t)rowq[d - 0x10];
    if (d >= 0x1E && d <= 0x26) return (uint32_t)rowa[d - 0x1E];
    if (d >= 0x2C && d <= 0x32) return (uint32_t)rowz[d - 0x2C];
    if (d >= 0x3B && d <= 0x44) return 0x70u + (d - 0x3Bu);
    switch (d) {
    case 0x01: return 0x1B; case 0x0E: return 0x08; case 0x0F: return 0x09; case 0x1C: case 0x9C: return 0x0D;
    case 0x1D: case 0x9D: return 0x11; case 0x2A: case 0x36: return 0x10; case 0x38: case 0xB8: return 0x12;
    case 0x39: return 0x20; case 0xC8: return 0x26; case 0xD0: return 0x28; case 0xCB: return 0x25; case 0xCD: return 0x27;
    case 0xC9: return 0x21; case 0xD1: return 0x22; case 0xC7: return 0x24; case 0xCF: return 0x23;
    case 0xD2: return 0x2D; case 0xD3: return 0x2E; case 0x57: return 0x7A; case 0x58: return 0x7B;
    }
    return 0;
}

static void key_event(uint8_t dik, int down) {
    unsigned n = (g_qt - g_qh) & 255;
    if (n == 255) g_qh++;                        /* overload: drop the oldest */
    g_q[g_qt & 255] = (rr_key_event){ dik, (uint8_t)down, SDL_GetTicks(), g_seq++ };
    g_qt++;
    uint32_t vk = vk_of_dik(dik);
    if (g_dev.hwnd && vk) {
        uint32_t lp = 1u | ((uint32_t)dik << 16) | (down ? 0 : 0xC0000000u);
        hle_post_message(g_dev.hwnd, down ? WM_KEYDOWN : WM_KEYUP, vk, lp);
    }
}
static void set_key(uint8_t *arr, uint8_t dik, int down) {
    uint8_t before = g_kb_real[dik] | g_kb_pad[dik];
    arr[dik] = down ? 0x80 : 0;
    uint8_t after = g_kb_real[dik] | g_kb_pad[dik];
    if (before != after) key_event(dik, after != 0);
}

/* ---- controller mapping ----
 * The pad is a keyboard and a mouse: on handheld Linux gptokeyb does that
 * (packaging/rered.gptk), so the game itself never opens the controller;
 * Android has no gptokeyb, so the same table is applied here, in-process,
 * with the same defaults and the same "# bind <key> <button>" overrides the
 * launcher writes to conf/rered.cfg (rr_config_bind). Kinds: hold a DIK key,
 * a mouse button, or one wheel step per press (next weapon). The sticks are
 * fixed: left = WASD, right = mouse. */
enum { BK_KEY, BK_MOUSE, BK_WHEEL };
typedef struct { const char *key, *def; int kind; uint8_t dik; int mb; int src, was; } pad_action;

/* src: a SDL_CONTROLLER_BUTTON_*, 100 + a SDL_CONTROLLER_AXIS_* trigger, or
 * -1 unbound */
static pad_action g_act[] = {
    { "mouse_left",  "r2",    BK_MOUSE, 0,    0, -1, 0 },   /* fire */
    { "mouse_right", "l2",    BK_MOUSE, 0,    1, -1, 0 },   /* alt fire / zoom */
    { "space",       "a",     BK_KEY,   0x39, 0, -1, 0 },   /* jump */
    { "e",           "b",     BK_KEY,   0x12, 0, -1, 0 },   /* use */
    { "r",           "x",     BK_KEY,   0x13, 0, -1, 0 },   /* reload */
    { "pause",       "y",     BK_WHEEL, 0,    0, -1, 0 },   /* next weapon */
    { "'",           "l1",    BK_KEY,   0x28, 0, -1, 0 },
    { "g",           "r1",    BK_KEY,   0x22, 0, -1, 0 },   /* grenade */
    { "leftshift",   "l3",    BK_KEY,   0x2A, 0, -1, 0 },
    { "c",           "r3",    BK_KEY,   0x2E, 0, -1, 0 },   /* crouch */
    { "n",           "up",    BK_KEY,   0x31, 0, -1, 0 },
    { "n",           "right", BK_KEY,   0x31, 0, -1, 0 },   /* rered.gptk sends N for both */
    { "esc",         "start", BK_KEY,   0x01, 0, -1, 0 },   /* menu */
    { "tab",         "back",  BK_KEY,   0x0F, 0, -1, 0 },   /* objectives */
};
#define NACT (int)(sizeof g_act / sizeof *g_act)

static int token_of(const char *name) {
    static const struct { const char *name; int token; } k_names[] = {
        { "a", SDL_CONTROLLER_BUTTON_A }, { "b", SDL_CONTROLLER_BUTTON_B },
        { "x", SDL_CONTROLLER_BUTTON_X }, { "y", SDL_CONTROLLER_BUTTON_Y },
        { "back", SDL_CONTROLLER_BUTTON_BACK }, { "guide", SDL_CONTROLLER_BUTTON_GUIDE },
        { "start", SDL_CONTROLLER_BUTTON_START },
        { "l3", SDL_CONTROLLER_BUTTON_LEFTSTICK }, { "r3", SDL_CONTROLLER_BUTTON_RIGHTSTICK },
        { "l1", SDL_CONTROLLER_BUTTON_LEFTSHOULDER }, { "r1", SDL_CONTROLLER_BUTTON_RIGHTSHOULDER },
        { "up", SDL_CONTROLLER_BUTTON_DPAD_UP }, { "down", SDL_CONTROLLER_BUTTON_DPAD_DOWN },
        { "left", SDL_CONTROLLER_BUTTON_DPAD_LEFT }, { "right", SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
        { "l2", 100 + SDL_CONTROLLER_AXIS_TRIGGERLEFT }, { "r2", 100 + SDL_CONTROLLER_AXIS_TRIGGERRIGHT },
    };
    if (!name || !*name) return -1;
    for (size_t i = 0; i < sizeof k_names / sizeof *k_names; i++)
        if (!strcmp(name, k_names[i].name)) return k_names[i].token;
    return -1;
}
static void pad_bind_load(void) {
    for (int i = 0; i < NACT; i++) {
        char b[24];
        const char *name = rr_config_bind(g_act[i].key, b, sizeof b) ? b : g_act[i].def;
        g_act[i].src = token_of(name);
    }
}
#ifdef __ANDROID__
/* runtime/touch.c: the on-screen controls as a virtual controller */
int rr_touch_button(int token);
int rr_touch_axis(int axis);
int rr_touch_on(void);
#endif

/* An axis from the gamepad, or from the on-screen stick where that is pushed
 * further; 0 when neither is there. */
static int pad_axis(int a) {
    int v = g_pad ? SDL_GameControllerGetAxis(g_pad, (SDL_GameControllerAxis)a) : 0;
#ifdef __ANDROID__
    int t = rr_touch_axis(a);
    if (abs(t) > abs(v)) v = t;
#endif
    return v;
}

static int token_down(int t) {
    if (t < 0) return 0;
#ifdef __ANDROID__
    if (rr_touch_button(t)) return 1;
#endif
    if (!g_pad) return 0;
    if (t >= 100) return pad_axis(t - 100) > 12000;
    return SDL_GameControllerGetButton(g_pad, (SDL_GameControllerButton)t);
}

static int g_pad_keys;   /* RERED_PAD: the pad drives keys and mouse through the table above */
static void pad_update(void) {
    if (!g_pad_keys) return;
    static int ran;                          /* the mapping ran on the last frame */
    int active = g_pad != NULL;
#ifdef __ANDROID__
    if (!active && rr_touch_on()) active = 1;   /* no pad: the screen is held */
#endif
    /* One more frame after everything is released, so the keys and mouse
     * buttons the mapping holds are cleared rather than stuck down. */
    if (!active && !ran) return;
    ran = active;
    static int loaded;
    if (!loaded) { loaded = 1; pad_bind_load(); }
    const int dz = 9000;
    uint8_t want[256] = {0}, mbtn = 0;
    int ly = pad_axis(SDL_CONTROLLER_AXIS_LEFTY);
    int lx = pad_axis(SDL_CONTROLLER_AXIS_LEFTX);
    if (ly < -dz) want[0x11] = 0x80;      /* W */
    if (ly >  dz) want[0x1F] = 0x80;      /* S */
    if (lx < -dz) want[0x1E] = 0x80;      /* A */
    if (lx >  dz) want[0x20] = 0x80;      /* D */
    for (int i = 0; i < NACT; i++) {
        pad_action *a = &g_act[i];
        int on = token_down(a->src);
        if (a->kind == BK_KEY) { if (on) want[a->dik] = 0x80; }
        else if (a->kind == BK_MOUSE) { if (on) mbtn |= (uint8_t)(1u << a->mb); }
        else if (on && !a->was) g_mouse.wheel += 120;    /* one step per press */
        a->was = on;
    }
    for (int k = 0; k < 256; k++) if (want[k] != g_kb_pad[k]) set_key(g_kb_pad, (uint8_t)k, want[k] != 0);
    g_mouse.pad_buttons = mbtn;
    /* right stick -> mouse motion, accelerated and scaled by RERED_LOOK_SPEED */
    static float speed = -1;
    if (speed < 0) speed = (float)rr_config_int("look_speed", 100) / 100.f;
    float rx = pad_axis(SDL_CONTROLLER_AXIS_RIGHTX) / 32767.f;
    float ry = pad_axis(SDL_CONTROLLER_AXIS_RIGHTY) / 32767.f;
    float mag = sqrtf(rx * rx + ry * ry);
    if (mag > 0.18f) {
        float t = (mag - 0.18f) / 0.82f, curve = t * t * 18.f * speed;   /* pixels per poll at full tilt */
        g_mouse.acc_x += rx / mag * curve;
        g_mouse.acc_y += ry / mag * curve;
    }
}

/* RERED_SCRIPT (tests): timed input, "T:CMD;T:CMD;..." with T in seconds
 * since the input layer started and CMD one of
 *   m DX DY   relative mouse move (accumulated like a real mouse)
 *   c         left click (press now, release 150 ms later)
 *   k DIK     tap a key (DirectInput scan code, decimal; press + release)
 *   K DIK MS  hold a key for MS milliseconds (one held key at a time)
 * Used to drive menus on the device for unattended profiling. */
static void script_step(void) {
    static const char *s; static uint32_t t0; static int init;
    static uint32_t release_click, release_key; static int key_down = -1;
    if (!init) { init = 1; s = getenv("RERED_SCRIPT"); t0 = SDL_GetTicks(); }
    uint32_t now = SDL_GetTicks();
    if (release_click && now >= release_click) { g_mouse.real_buttons &= (uint8_t)~1; release_click = 0; }
    if (key_down >= 0 && now >= release_key) { set_key(g_kb_real, (uint8_t)key_down, 0); key_down = -1; }
    while (s && *s) {
        double t = strtod(s, NULL);
        if (now - t0 < (uint32_t)(t * 1000)) return;
        const char *c = strchr(s, ':'); if (!c) { s = NULL; return; }
        c++;
        if (*c == 'm') { int dx = 0, dy = 0; sscanf(c + 1, "%d %d", &dx, &dy); g_mouse.acc_x += (float)dx; g_mouse.acc_y += (float)dy; }
        else if (*c == 'c') { g_mouse.real_buttons |= 1; release_click = now + 150; }
        else if (*c == 'k' || *c == 'K') {
            int k = 0, ms = 150; sscanf(c + 1, "%d %d", &k, &ms); if (*c == 'k') ms = 150;
            if (key_down >= 0) set_key(g_kb_real, (uint8_t)key_down, 0);
            if (k > 0 && k < 256) { set_key(g_kb_real, (uint8_t)k, 1); key_down = k; release_key = now + (uint32_t)ms; }
        }
        fprintf(stderr, "[script] %.1fs: %.*s\n", (now - t0) / 1000.0, (int)strcspn(c, ";"), c);
        s = strchr(s, ';'); if (s) s++;
    }
}

void rr_input_pump(void) {
    script_step();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_RESIZED) rr_update_output_rect();
            break;
        case SDL_QUIT:
            if (!g_quit_posted && g_dev.hwnd) { hle_post_message(g_dev.hwnd, WM_CLOSE, 0, 0); g_quit_posted = 1; }
            break;
        case SDL_KEYDOWN: case SDL_KEYUP: {
            if (e.key.repeat) break;
            /* gptokeyb cannot send mouse-wheel events; rered.gptk sends Pause
             * for "next weapon" and it becomes one wheel-up step here. */
            if (e.key.keysym.scancode == SDL_SCANCODE_PAUSE && rr_config_int("pause_wheel", 1)) {
                if (e.type == SDL_KEYDOWN) g_mouse.wheel += 120;
                break;
            }
            uint8_t d = dik_of(e.key.keysym.scancode);
            if (d) set_key(g_kb_real, d, e.type == SDL_KEYDOWN);
            break;
        }
        case SDL_TEXTINPUT:
            if (g_dev.hwnd) for (const char *c = e.text.text; *c; c++) if ((unsigned char)*c < 0x80) hle_post_message(g_dev.hwnd, WM_CHAR, (uint8_t)*c, 1);
            break;
        case SDL_MOUSEMOTION: g_mouse.acc_x += (float)e.motion.xrel; g_mouse.acc_y += (float)e.motion.yrel; break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: {
            int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
            if (b >= 0) { if (e.type == SDL_MOUSEBUTTONDOWN) g_mouse.real_buttons |= (uint8_t)(1 << b); else g_mouse.real_buttons &= (uint8_t)~(1 << b); }
            break;
        }
        case SDL_MOUSEWHEEL: g_mouse.wheel += e.wheel.y * 120; break;
        case SDL_CONTROLLERDEVICEADDED:
            if (!g_pad) { g_pad = SDL_GameControllerOpen(e.cdevice.which); if (g_pad) fprintf(stderr, "[input] controller: %s\n", SDL_GameControllerName(g_pad)); }
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (g_pad && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad))) {
                SDL_GameControllerClose(g_pad); g_pad = NULL;
                memset(g_kb_pad, 0, sizeof g_kb_pad); g_mouse.pad_buttons = 0;
            }
            break;
        }
    }
    pad_update();
}

void rr_input_init(void) {
    static int done;
    if (done) return;
    done = 1;
    SDL_InitSubSystem(SDL_INIT_EVENTS);
#ifdef __ANDROID__
    /* no gptokeyb: the port's own table is how a pad works at all */
    g_pad_keys = rr_config_int("pad", 1);
#else
    g_pad_keys = rr_config_int("pad", 0);
#endif
    /* RERED_JOY=1 (opt-in): the controller goes to the game as a DirectInput
     * joystick (dinput8.c, Xbox 360 layout), with PortMaster's SDL mapping.
     * Both off: gptokeyb supplies keys and mouse only. */
    if (!g_pad_keys && !rr_config_int("joy", 0)) return;
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    const char *db = getenv("SDL_GAMECONTROLLERCONFIG_FILE");
    if (db) SDL_GameControllerAddMappingsFromFile(db);
    for (int i = 0; i < SDL_NumJoysticks() && !g_pad; i++)
        if (SDL_IsGameController(i)) { g_pad = SDL_GameControllerOpen(i); if (g_pad) fprintf(stderr, "[input] controller: %s\n", SDL_GameControllerName(g_pad)); }
}

/* Raw controller state for the DirectInput joystick (dinput8.c). 0: none. */
int rr_input_joy(rr_joy *j) {
    if (!g_pad) return 0;
    SDL_GameController *c = g_pad;
    j->lx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX);  j->ly = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
    j->rx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX); j->ry = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY);
    j->lt = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT); j->rt = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    static const SDL_GameControllerButton order[10] = {   /* XInput-through-DirectInput button order */
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_BACK,
        SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK };
    j->buttons = 0;
    for (int i = 0; i < 10; i++) if (SDL_GameControllerGetButton(c, order[i])) j->buttons |= 1u << i;
    j->up = SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_UP);   j->down = SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    j->left = SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_LEFT); j->right = SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    return 1;
}
int rr_input_has_joy(void) { rr_input_init(); rr_input_pump(); return g_pad != NULL; }

void rr_input_keys(uint8_t out[256]) { for (int i = 0; i < 256; i++) out[i] = g_kb_real[i] | g_kb_pad[i]; }
void rr_input_mouse(int32_t *dx, int32_t *dy, int32_t *dz, uint8_t *buttons) {
    int32_t x = (int32_t)g_mouse.acc_x, y = (int32_t)g_mouse.acc_y;
    g_mouse.acc_x -= (float)x; g_mouse.acc_y -= (float)y;     /* keep the fraction */
    *dx = x; *dy = y; *dz = g_mouse.wheel; g_mouse.wheel = 0;
    *buttons = g_mouse.real_buttons | g_mouse.pad_buttons;
}
int rr_input_next_key(rr_key_event *ev) {
    if (g_qh == g_qt) return 0;
    *ev = g_q[g_qh++ & 255];
    return 1;
}
void rr_input_flush(void) { g_qh = g_qt; }
