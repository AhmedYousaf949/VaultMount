/* How a feature plugs into the service.
 * Each svc_*.c file registers its commands from a constructor function, which
 * runs before main(). server.c then checks the login before calling them. */
#pragma once
#include "db.h"
#include <sys/types.h>

typedef struct {
    json_object *in; /* the request */
    int64_t user;    /* logged-in user, 0 if none */
    bool admin;
    char username[64];
    char token_hash[65];
    pid_t pid; /* the client process, from SO_PEERCRED */
} Request;

typedef enum { PUBLIC, LOGGED_IN, ADMIN } Access;
typedef json_object *(*Handler)(Request *);

void command_add(const char *name, Access who, Handler h);
void module_add(int order, int (*start)(void), void (*stop)(void));

#define ON_LOAD __attribute__((constructor)) static void

json_object *ok(void); /* {"ok":true} */
json_object *fail(const char *code, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* Copies a trimmed text field; returns an error object if it breaks a rule. */
json_object *need_text(Request *r, const char *key, const char *label, size_t min, size_t max,
                       char *out, size_t outsz);

int server_run(void); /* returns after SIGTERM or SIGINT */
void modules_start(void);
void modules_stop(void);
