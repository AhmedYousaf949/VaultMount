/* Control socket: checks who is calling, finds the session, runs the command. */
#include "client.h"
#include "service.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static struct { const char *name; Access who; Handler h; } commands[64];
static int ncommands;
static struct { int order; int (*start)(void); void (*stop)(void); } modules[16];
static int nmodules;

void command_add(const char *name, Access who, Handler h) {
    if (ncommands == 64) abort();
    commands[ncommands].name = name;
    commands[ncommands].who = who;
    commands[ncommands++].h = h;
}
void module_add(int order, int (*start)(void), void (*stop)(void)) {
    if (nmodules == 16) abort();
    int i = nmodules++;
    for (; i > 0 && modules[i - 1].order > order; i--) modules[i] = modules[i - 1];
    modules[i].order = order;
    modules[i].start = start;
    modules[i].stop = stop;
}
void modules_start(void) {
    for (int i = 0; i < nmodules; i++)
        if (modules[i].start && modules[i].start()) {
            fprintf(stderr, "vaultmountd: start-up failed\n");
            exit(1);
        }
}
void modules_stop(void) {
    for (int i = nmodules - 1; i >= 0; i--)
        if (modules[i].stop) modules[i].stop();
}

json_object *ok(void) {
    json_object *o = json_object_new_object();
    jset_bool(o, "ok", true);
    return o;
}
json_object *fail(const char *code, const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    json_object *o = json_object_new_object();
    jset_bool(o, "ok", false);
    jset_str(o, "code", code);
    jset_str(o, "error", msg);
    return o;
}

json_object *need_text(Request *r, const char *key, const char *label, size_t min, size_t max,
                       char *out, size_t outsz) {
    const char *s = jstr(r->in, key);
    while (isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) n--;
    if (!n && min) return fail("invalid", "%s is required.", label);
    if (n < min) return fail("invalid", "%s must have at least %zu characters.", label, min);
    if (n > max || n >= outsz) return fail("invalid", "%s can have at most %zu characters.", label, max);
    memcpy(out, s, n);
    out[n] = 0;
    return NULL;
}

static void find_session(Request *r) {
    const char *token = jstr(r->in, "token");
    unsigned char h[32];
    if (!*token) return;
    /* Only a hash is stored, so the database alone does not give a login. */
    crypto_generichash(h, sizeof h, (const unsigned char *)token, strlen(token), NULL, 0);
    sodium_bin2hex(r->token_hash, sizeof r->token_hash, h, sizeof h);
    json_object *u = db_row("SELECT u.id,u.role,u.username FROM sessions s JOIN users u"
                            " ON u.id=s.user_id WHERE s.token_hash=? AND s.expires_at>? AND u.active",
                            "si", r->token_hash, now_ns());
    if (!u) return;
    r->user = jint(u, "id", 0);
    r->admin = !strcmp(jstr(u, "role"), "admin");
    snprintf(r->username, sizeof r->username, "%s", jstr(u, "username"));
    json_object_put(u);
}

static json_object *dispatch(Request *r) {
    const char *cmd = jstr(r->in, "cmd");
    for (int i = 0; i < ncommands; i++) {
        if (strcmp(commands[i].name, cmd)) continue;
        find_session(r);
        if (commands[i].who != PUBLIC && !r->user)
            return fail("login", "Please log in first.");
        if (commands[i].who == ADMIN && !r->admin)
            return fail("forbidden", "Only an administrator can do this.");
        return commands[i].h(r);
    }
    return fail("invalid", "Unknown command.");
}

static void *serve(void *arg) {
    int fd = (int)(intptr_t)arg;
    struct ucred peer;
    socklen_t len = sizeof peer;
    /* The socket is mode 0600; this checks the caller's user ID a second time. */
    if (!getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &len) && peer.uid == geteuid()) {
        char *line = read_line_fd(fd, MAX_MESSAGE);
        if (line) {
            Request r = {.in = json_tokener_parse(line), .pid = peer.pid};
            json_object *out = json_object_is_type(r.in, json_type_object)
                                   ? dispatch(&r) : fail("invalid", "Malformed request.");
            const char *s = json_object_to_json_string_ext(out, JSON_C_TO_STRING_PLAIN);
            if (!write_all_fd(fd, s, strlen(s))) write_all_fd(fd, "\n", 1);
            json_object_put(out);
            json_object_put(r.in);
            sodium_memzero(line, strlen(line)); /* it may have held a password */
            free(line);
        }
    }
    close(fd);
    return NULL;
}

int server_run(void) {
    char path[PATH_MAX];
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    socket_path(path, sizeof path);
    if (strlen(path) >= sizeof a.sun_path) {
        fprintf(stderr, "vaultmountd: socket path is too long: %s\n", path);
        return 1;
    }
    strcpy(a.sun_path, path);
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    unlink(path); /* main() already made sure no other service is using it */
    mode_t old = umask(0177);
    int bad = bind(s, (struct sockaddr *)&a, sizeof a);
    umask(old);
    if (bad || listen(s, 32)) {
        perror("vaultmountd: control socket");
        return 1;
    }
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGINT);
    int sig = signalfd(-1, &set, SFD_CLOEXEC); /* the signals are blocked in main() */
    fprintf(stderr, "vaultmountd: ready on %s\n", path);
    pthread_attr_t det;
    pthread_attr_init(&det);
    pthread_attr_setdetachstate(&det, PTHREAD_CREATE_DETACHED);
    struct pollfd p[2] = {{s, POLLIN, 0}, {sig, POLLIN, 0}};
    for (;;) {
        if (poll(p, 2, -1) < 0 && errno != EINTR) break;
        if (p[1].revents) break;
        if (!p[0].revents) continue;
        int c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) continue;
        struct timeval t = {.tv_sec = 30};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
        pthread_t th;
        if (pthread_create(&th, &det, serve, (void *)(intptr_t)c)) close(c);
    }
    close(s);
    unlink(path);
    return 0;
}
