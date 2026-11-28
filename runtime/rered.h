#pragma once
/* Port-specific services shared by the shims. */
void rr_paths_init(const char *game_dir);   /* drive mapping, writable dirs */
void rr_register_shims(void);               /* d3d8, dinput, vorbisfile, ... */
const char *rr_user_dir(void);              /* writable: saves, registry, config */
#ifdef __ANDROID__
/* android.c: the app shell's side - log file, and the run's outcome for the
 * report the shell shows when the game stops. */
void rr_android_init(void);
void rr_android_exit(int code);
#endif
