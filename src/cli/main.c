/* vaultmount: the command-line tool. A thin client of the background service.
 * Exit codes: 0 done, 1 wrong usage or other error, 2 wrong password,
 * 3 service not running. */
#include "client.h"
#include <getopt.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static void usage(void) {
    fputs("usage: vaultmount COMMAND\n\n"
          "  register                     create an account\n"
          "  login | logout | whoami\n"
          "  init <backing> <mount>       create a vault and set its password\n"
          "  unlock <mount>               ask for the password and unlock\n"
          "  lock <mount>                 lock now\n"
          "  status                       show state, idle time left and triggers\n"
          "  log [--denied] [--process NAME] [--since TIME] [--csv FILE]\n"
          "                               TIME is 30m, 2h, 7d or YYYY-MM-DD\n"
          "  log --verify                 check the hash chain\n", stderr);
    exit(1);
}

static json_object *request(const char *cmd) {
    char token[128];
    json_object *o = json_object_new_object();
    session_load(token, sizeof token);
    jset_str(o, "cmd", cmd);
    jset_str(o, "token", token);
    return o;
}
/* Sends the request. Prints the error and exits when it fails. */
static json_object *call(json_object *req) {
    json_object *r = client_call(req);
    json_object_put(req);
    if (!r) {
        fprintf(stderr, "The service is not running. Start it with: vaultmountd\n");
        exit(3);
    }
    if (!jbool(r, "ok", false)) {
        fprintf(stderr, "%s\n", jstr(r, "error"));
        if (!strcmp(jstr(r, "code"), "login")) fprintf(stderr, "Run: vaultmount login\n");
        exit(!strcmp(jstr(r, "code"), "password") || !strcmp(jstr(r, "code"), "wait") ? 2 : 1);
    }
    return r;
}

static void ask(const char *label, char *out, size_t n, bool secret) {
    struct termios old, quiet;
    bool tty = isatty(0);
    if (tty) fprintf(stderr, "%s: ", label);
    if (tty && secret) {
        tcgetattr(0, &old);
        quiet = old;
        quiet.c_lflag &= ~ECHO;
        tcsetattr(0, TCSAFLUSH, &quiet);
    }
    if (!fgets(out, n, stdin)) out[0] = 0;
    out[strcspn(out, "\n")] = 0;
    if (tty && secret) {
        tcsetattr(0, TCSAFLUSH, &old);
        fputc('\n', stderr);
    }
}

static const char *when(int64_t ns, char b[32]) {
    time_t t = ns / NS;
    strftime(b, 32, "%Y-%m-%d %H:%M:%S", localtime(&t));
    return b;
}

static int64_t parse_since(const char *s) {
    char *end;
    long n = strtol(s, &end, 10);
    int64_t unit = !strcmp(end, "m") ? 60 : !strcmp(end, "h") ? 3600 : !strcmp(end, "d") ? 86400 : 0;
    if (n > 0 && unit) return now_ns() - n * unit * NS;
    struct tm t = {.tm_isdst = -1};
    end = strptime(s, "%Y-%m-%d", &t);
    if (end && *end) end = strptime(s, "%Y-%m-%d %H:%M", &t);
    if (!end || *end) {
        fprintf(stderr, "I do not understand the time \"%s\".\n", s);
        exit(1);
    }
    return mktime(&t) * NS;
}

static void log_in(const char *cmd) {
    char a[256];
    json_object *q = request(cmd);
    if (!strcmp(cmd, "register")) {
        ask("Full name", a, sizeof a, false);
        jset_str(q, "full_name", a);
        ask("Email", a, sizeof a, false);
        jset_str(q, "email", a);
    }
    ask("Username", a, sizeof a, false);
    jset_str(q, "username", a);
    ask("Password", a, sizeof a, true);
    jset_str(q, "password", a);
    json_object *r = call(q), *u;
    if (session_save(jstr(r, "token"))) {
        perror("The login could not be saved");
        exit(1);
    }
    json_object_object_get_ex(r, "user", &u);
    printf("Logged in as %s (%s).\n", jstr(u, "username"), jstr(u, "role"));
}

static json_object *vaults(json_object **reply) {
    json_object *list;
    *reply = call(request("vault_list"));
    json_object_object_get_ex(*reply, "vaults", &list);
    return list;
}
/* Finds a vault by mount folder or by name. */
static int64_t find_vault(const char *arg) {
    char real[PATH_MAX];
    json_object *reply, *l = vaults(&reply);
    if (!realpath(arg, real)) snprintf(real, sizeof real, "%s", arg);
    for (size_t i = 0; i < json_object_array_length(l); i++) {
        json_object *v = json_object_array_get_idx(l, i);
        if (jint(v, "mine", 0) && (!strcmp(jstr(v, "mount"), real) || !strcasecmp(jstr(v, "name"), arg)))
            return jint(v, "id", 0);
    }
    fprintf(stderr, "No vault opens at %s.\n", arg);
    exit(1);
}

static void cmd_status(void) {
    char b[32];
    json_object *reply, *l = vaults(&reply);
    if (!json_object_array_length(l)) puts("No vaults yet. Create one with: vaultmount init <backing> <mount>");
    for (size_t i = 0; i < json_object_array_length(l); i++) {
        json_object *v = json_object_array_get_idx(l, i);
        bool open = !strcmp(jstr(v, "state"), "unlocked");
        printf("%-10s %s (%s%s%s)\n", jstr(v, "name"), jstr(v, "state"), open ? "" : jstr(v, "reason"),
               open ? "since " : ", ", when(jint(v, "changed_at", 0), b));
        printf("  mount     %s\n  triggers ", jstr(v, "mount"));
        const char *sep = " ";
        if (jint(v, "on_idle", 0)) printf("%sidle %dm", sep, (int)jint(v, "idle_minutes", 0)), sep = ", ";
        if (jint(v, "on_screen", 0)) printf("%sscreen lock", sep), sep = ", ";
        if (jint(v, "on_suspend", 0)) printf("%ssuspend", sep);
        putchar('\n');
        int64_t left = jint(v, "idle_left", -1);
        if (left >= 0) printf("  locks in  %d:%02d if nothing uses it\n", (int)(left / 60), (int)(left % 60));
    }
}

static int cmd_log(int argc, char **argv) {
    static const struct option o[] = {{"denied", 0, 0, 'd'}, {"process", 1, 0, 'p'}, {"since", 1, 0, 's'},
                                      {"csv", 1, 0, 'c'}, {"verify", 0, 0, 'v'}, {0}};
    json_object *q = request("log_list"), *l;
    char file[PATH_MAX] = "";
    int c;
    while ((c = getopt_long(argc, argv, "", o, NULL)) != -1) {
        if (c == 'd') jset_str(q, "result", "denied");
        else if (c == 'p') jset_str(q, "process", optarg);
        else if (c == 's') jset_int(q, "since", parse_since(optarg));
        else if (c == 'c') {
            char cwd[PATH_MAX / 2] = "";
            if (*optarg != '/' && !getcwd(cwd, sizeof cwd)) usage();
            snprintf(file, sizeof file, "%s%s%s", cwd, *cwd ? "/" : "", optarg);
        } else if (c == 'v') {
            json_object *r = call(request("log_verify"));
            if (jbool(r, "intact", false)) {
                printf("%d entries checked, chain intact\n", (int)jint(r, "checked", 0));
                return 0;
            }
            printf("Chain broken. %s\n", jstr(r, "problem"));
            return 1;
        } else usage();
    }
    if (optind < argc) usage();
    if (*file) {
        jset_str(q, "cmd", "log_export");
        jset_str(q, "file", file);
        printf("%d entries saved to %s\n", (int)jint(call(q), "rows", 0), file);
        return 0;
    }
    jset_int(q, "limit", 1000);
    json_object *r = call(q);
    json_object_object_get_ex(r, "entries", &l);
    printf("%-19s  %-15s %7s  %-6s %5s %9s  %-8s %s\n", "TIME", "PROCESS", "PID", "OP", "CALLS", "BYTES",
           "RESULT", "FILE");
    for (size_t i = json_object_array_length(l); i-- > 0;) { /* oldest first */
        json_object *e = json_object_array_get_idx(l, i);
        char b[32];
        printf("%-19s  %-15s %7d  %-6s %5d %9lld  %-8s %s\n", when(jint(e, "time", 0), b), jstr(e, "process"),
               (int)jint(e, "pid", 0), jstr(e, "op"), (int)jint(e, "calls", 0),
               (long long)jint(e, "bytes", 0), jstr(e, "result_name"), jstr(e, "path"));
    }
    if (jint(r, "total", 0) > 1000) printf("Showing the newest 1000 of %d entries.\n", (int)jint(r, "total", 0));
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) usage();
    const char *c = argv[1];
    char pw[1100], again[1100];
    json_object *q, *r, *u;
    if (!strcmp(c, "login") || !strcmp(c, "register")) log_in(c);
    else if (!strcmp(c, "logout")) {
        json_object_put(client_call(q = request("vault_lock_all")));
        call(request("logout"));
        session_save("");
        puts("Logged out. Your vaults are locked.");
    } else if (!strcmp(c, "whoami")) {
        r = call(request("me"));
        json_object_object_get_ex(r, "user", &u);
        printf("%s (%s, %s)\n", jstr(u, "username"), jstr(u, "full_name"), jstr(u, "role"));
    } else if (!strcmp(c, "init") && argc == 4) {
        char b[PATH_MAX], m[PATH_MAX], cwd[PATH_MAX / 2];
        if (!getcwd(cwd, sizeof cwd)) return 1;
        bool rel1 = !strchr("/~", argv[2][0]), rel2 = !strchr("/~", argv[3][0]);
        snprintf(b, sizeof b, "%s%s%s", rel1 ? cwd : "", rel1 ? "/" : "", argv[2]);
        snprintf(m, sizeof m, "%s%s%s", rel2 ? cwd : "", rel2 ? "/" : "", argv[3]);
        ask("New vault password (at least 12 characters)", pw, sizeof pw, true);
        ask("Repeat password", again, sizeof again, true);
        if (strcmp(pw, again)) {
            fprintf(stderr, "The passwords are not the same.\n");
            return 1;
        }
        size_t n = strlen(m);
        while (n > 1 && m[n - 1] == '/') m[--n] = 0;
        q = request("vault_create");
        jset_str(q, "name", strrchr(m, '/') + 1);
        jset_str(q, "backing", b);
        jset_str(q, "mount", m);
        jset_str(q, "password", pw);
        r = call(q);
        if (*jstr(r, "warning")) fprintf(stderr, "%s\n", jstr(r, "warning"));
        puts("Vault created. A forgotten password cannot be recovered.");
    } else if (!strcmp(c, "unlock") && argc == 3) {
        int64_t id = find_vault(argv[2]);
        ask("Password", pw, sizeof pw, true);
        q = request("vault_unlock");
        jset_int(q, "id", id);
        jset_str(q, "password", pw);
        r = call(q);
        int min = jint(r, "idle_minutes", 0);
        if (min) printf("Unlocked. Locks after %dm without use.\n", min);
        else puts("Unlocked.");
    } else if (!strcmp(c, "lock") && argc == 3) {
        q = request("vault_lock");
        jset_int(q, "id", find_vault(argv[2]));
        call(q);
        puts("Locked.");
    } else if (!strcmp(c, "status") && argc == 2) cmd_status();
    else if (!strcmp(c, "log")) return cmd_log(argc - 1, argv + 1);
    else usage();
    return 0;
}
