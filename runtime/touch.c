/*
 * touch.c - the on-screen controls (android/.../TouchPad.java) seen as a pad.
 *
 * A phone has no gamepad, so the app draws its own: two sticks and the action
 * buttons. Those arrive here over JNI and are kept as a virtual controller in
 * the same tokens runtime/input.c's mapping table uses - a
 * SDL_GameControllerButton value for a button, 100 + a SDL_GameControllerAxis
 * for a trigger - so the touch controls follow the same bindings as a real pad
 * (conf/rered.cfg, the PortMaster defaults) and the same look-speed curve.
 * input.c reads them where it reads the controller, and prefers whichever is
 * pushed further, so a phone with a pad attached uses both.
 */
#ifdef __ANDROID__
#include <jni.h>

#define NTOK 128

/* LEFTX, LEFTY, RIGHTX, RIGHTY, TRIGGERLEFT, TRIGGERRIGHT */
static volatile int g_axis[6];
static volatile int g_press[NTOK];

int rr_touch_button(int token) { return token >= 0 && token < NTOK && g_press[token]; }

int rr_touch_axis(int axis) { return axis >= 0 && axis < 6 ? g_axis[axis] : 0; }

/* Is any control held? Without a gamepad this is what tells input.c to keep
 * running the pad mapping at all. */
int rr_touch_on(void) {
    for (int i = 0; i < NTOK; i++) if (g_press[i]) return 1;
    for (int i = 0; i < 6; i++) if (g_axis[i]) return 1;
    return 0;
}

JNIEXPORT void JNICALL
Java_com_rered_faction2_TouchPad_nativePress(JNIEnv *env, jclass cls, jint token, jboolean down) {
    (void)env; (void)cls;
    if (token >= 0 && token < NTOK) g_press[token] = down ? 1 : 0;
}

JNIEXPORT void JNICALL
Java_com_rered_faction2_TouchPad_nativeAxes(JNIEnv *env, jclass cls, jint lx, jint ly, jint rx, jint ry) {
    (void)env; (void)cls;
    g_axis[0] = lx; g_axis[1] = ly; g_axis[2] = rx; g_axis[3] = ry;
}
#endif
