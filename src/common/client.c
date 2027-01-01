#include "client.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

char *read_line_fd(int fd, size_t max) {
    size_t cap = 4096, len = 0;
    char *b = malloc(cap);
    while (b) {
        ssize_t n = read(fd, b + len, cap - len - 1);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        char *nl = memchr(b + len, '\n', n);
        len += n;
        if (nl) {
            *nl = 0;
            return b;
        }
        if (cap - len < 2) {
            if (cap >= max) break;
            char *bigger = realloc(b, cap *= 2);
            if (!bigger) break;
            b = bigger;
        }
    }
    free(b);
    return NULL;
}

int write_all_fd(int fd, const void *buf, size_t n) {
    const char *p = buf;
    while (n) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        p += w;
        n -= w;
    }
    return 0;
}

json_object *client_call(json_object *req) {
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    char path[PATH_MAX];
    socket_path(path, sizeof path);
    if (strlen(path) >= sizeof a.sun_path) return NULL;
    strcpy(a.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return NULL;
    json_object *reply = NULL;
    if (!connect(fd, (struct sockaddr *)&a, sizeof a)) {
        const char *s = json_object_to_json_string_ext(req, JSON_C_TO_STRING_PLAIN);
        if (!write_all_fd(fd, s, strlen(s)) && !write_all_fd(fd, "\n", 1)) {
            char *line = read_line_fd(fd, 4 * MAX_MESSAGE);
            if (line) reply = json_tokener_parse(line);
            free(line);
        }
    }
    close(fd);
    return reply;
}

void session_load(char *token, size_t n) {
    char p[PATH_MAX];
    session_file(p, sizeof p);
    token[0] = 0;
    FILE *f = fopen(p, "re");
    if (!f) return;
    if (!fgets(token, n, f)) token[0] = 0;
    token[strcspn(token, "\n")] = 0;
    fclose(f);
}

int session_save(const char *token) {
    char p[PATH_MAX];
    session_file(p, sizeof p);
    if (!*token) return unlink(p) && errno != ENOENT ? -1 : 0;
    char *slash = strrchr(p, '/');
    if (slash && slash != p) {
        *slash = 0;
        mkdirs(p, 0700);
        *slash = '/';
    }
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int bad = write(fd, token, strlen(token)) != (ssize_t)strlen(token);
    return close(fd) || bad ? -1 : 0;
}
