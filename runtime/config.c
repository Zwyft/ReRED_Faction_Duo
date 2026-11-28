/*
 * config.c - port settings.
 *
 * A value comes from the RERED_<KEY> environment variable, and, when that is
 * not set, from the file named by RERED_CONFIG: conf/rered.cfg, the file the
 * launcher writes (its lines are "RERED_KEY=value", the same names a launch
 * script exports). Android has no launch script to export anything, so the
 * game reads that file itself there.
 *
 * The pad bindings live in the same file as "# bind <key> <button>" lines
 * (rr_config_bind); input.c applies them, since Android has no gptokeyb.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "d3d8_internal.h"

static char g_file[16384];
static int g_loaded;

static const char *cfg_file(void) {
    if (!g_loaded) {
        g_loaded = 1;
        const char *path = getenv("RERED_CONFIG");
        if (path && *path) {
            FILE *f = fopen(path, "rb");
            if (f) {
                size_t n = fread(g_file, 1, sizeof g_file - 1, f);
                g_file[n] = 0;
                fclose(f);
            }
        }
    }
    return g_file;
}

/* next line of the config, NULL at the end */
static const char *next_line(const char *p) {
    if (!p || !*p) return NULL;
    const char *nl = strchr(p, '\n');
    return nl ? nl + 1 : p + strlen(p);
}

static void env_name(const char *key, char *out, size_t n) {
    size_t i = (size_t)snprintf(out, n, "RERED_");
    for (const char *k = key; *k && i + 1 < n; k++) out[i++] = (char)toupper((unsigned char)*k);
    out[i < n ? i : n - 1] = 0;
}

/* RERED_<KEY>=value from the config file: 1 when the line is there */
static int file_value(const char *name, char *out, size_t n) {
    size_t nl = strlen(name);
    for (const char *line = cfg_file(); line; line = next_line(line)) {
        if (strncmp(line, name, nl) || line[nl] != '=') continue;
        const char *v = line + nl + 1;
        size_t len = strcspn(v, "\r\n");
        if (len >= n) len = n - 1;
        memcpy(out, v, len);
        out[len] = 0;
        return 1;
    }
    return 0;
}

int rr_config_int(const char *key, int def) {
    char name[96];
    env_name(key, name, sizeof name);
    const char *v = getenv(name);
    if (v && *v) return atoi(v);
    char b[64];
    if (file_value(name, b, sizeof b) && *b) return atoi(b);
    return def;
}

int rr_config_bind(const char *key, char *out, size_t n) {
    for (const char *line = cfg_file(); line; line = next_line(line)) {
        if (strncmp(line, "# bind ", 7)) continue;
        char k[64], b[24];
        if (sscanf(line + 7, "%63s %23s", k, b) == 2 && !strcmp(k, key)) {
            snprintf(out, n, "%s", b);
            return 1;
        }
    }
    return 0;
}
