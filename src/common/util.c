#include "util.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int64_t clock_ns(clockid_t c) {
    struct timespec t;
    clock_gettime(c, &t);
    return t.tv_sec * NS + t.tv_nsec;
}
int64_t now_ns(void) { return clock_ns(CLOCK_REALTIME); }
int64_t mono_ns(void) { return clock_ns(CLOCK_BOOTTIME); }

const char *jstr(json_object *o, const char *key) {
    json_object *v;
    if (!o || !json_object_object_get_ex(o, key, &v) || !json_object_is_type(v, json_type_string))
        return "";
    return json_object_get_string(v);
}
int64_t jint(json_object *o, const char *key, int64_t def) {
    json_object *v;
    if (!o || !json_object_object_get_ex(o, key, &v) || !json_object_is_type(v, json_type_int))
        return def;
    return json_object_get_int64(v);
}
bool jbool(json_object *o, const char *key, bool def) {
    json_object *v;
    if (!o || !json_object_object_get_ex(o, key, &v)) return def;
    return json_object_get_boolean(v);
}
void jset_str(json_object *o, const char *k, const char *v) {
    json_object_object_add(o, k, json_object_new_string(v ? v : ""));
}
void jset_int(json_object *o, const char *k, int64_t v) {
    json_object_object_add(o, k, json_object_new_int64(v));
}
void jset_bool(json_object *o, const char *k, bool v) {
    json_object_object_add(o, k, json_object_new_boolean(v));
}

int mkdirs(const char *path, int mode) {
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s", path) >= (int)sizeof p) return -1;
    for (char *s = p + 1; *s; s++)
        if (*s == '/') {
            *s = 0;
            if (mkdir(p, mode) && errno != EEXIST) return -1;
            *s = '/';
        }
    return mkdir(p, mode) && errno != EEXIST ? -1 : 0;
}

static const char *home(void) {
    const char *h = getenv("HOME");
    return h && *h ? h : "/tmp";
}
void data_dir(char *out, size_t n) {
    const char *own = getenv("VAULTMOUNT_DATA"), *xdg = getenv("XDG_DATA_HOME");
    if (own && *own) snprintf(out, n, "%s", own);
    else if (xdg && *xdg) snprintf(out, n, "%s/vaultmount", xdg);
    else snprintf(out, n, "%s/.local/share/vaultmount", home());
}
void socket_path(char *out, size_t n) {
    const char *own = getenv("VAULTMOUNT_SOCKET"), *run = getenv("XDG_RUNTIME_DIR");
    if (own && *own) snprintf(out, n, "%s", own);
    else if (run && *run) snprintf(out, n, "%s/vaultmount.sock", run);
    else {
        char d[PATH_MAX - 32];
        data_dir(d, sizeof d);
        snprintf(out, n, "%s/vaultmount.sock", d);
    }
}
void session_file(char *out, size_t n) {
    const char *own = getenv("VAULTMOUNT_SESSION"), *xdg = getenv("XDG_CONFIG_HOME");
    if (own && *own) snprintf(out, n, "%s", own);
    else if (xdg && *xdg) snprintf(out, n, "%s/vaultmount/session", xdg);
    else snprintf(out, n, "%s/.config/vaultmount/session", home());
}
