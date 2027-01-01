/* Small helpers shared by the service, the command-line tool and the window. */
#pragma once
#include <json-c/json.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NS 1000000000LL

int64_t now_ns(void);  /* wall clock, ns since 1970 */
int64_t mono_ns(void); /* never jumps back; keeps counting during suspend */

const char *jstr(json_object *o, const char *key); /* "" when missing */
int64_t jint(json_object *o, const char *key, int64_t def);
bool jbool(json_object *o, const char *key, bool def);
void jset_str(json_object *o, const char *key, const char *v);
void jset_int(json_object *o, const char *key, int64_t v);
void jset_bool(json_object *o, const char *key, bool v);

int mkdirs(const char *path, int mode); /* mkdir -p */
void data_dir(char *out, size_t n);     /* ~/.local/share/vaultmount */
void socket_path(char *out, size_t n);  /* $XDG_RUNTIME_DIR/vaultmount.sock */
void session_file(char *out, size_t n); /* ~/.config/vaultmount/session */
