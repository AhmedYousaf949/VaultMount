/* vaultmountd: the one background service that does all the work. */
#include "crypto.h"
#include "service.h"
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

int main(void) {
    /* Keys must not reach a core dump, and other programs of the same user must
     * not be able to attach a debugger to this process. */
    setrlimit(RLIMIT_CORE, &(struct rlimit){0, 0});
    prctl(PR_SET_DUMPABLE, 0);
    signal(SIGPIPE, SIG_IGN);

    /* Blocked before any thread starts; server_run() reads them from a signalfd. */
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGINT);
    pthread_sigmask(SIG_BLOCK, &set, NULL);

    if (crypto_start()) return 1;
    char dir[PATH_MAX - 16], lock[PATH_MAX];
    data_dir(dir, sizeof dir);
    mkdirs(dir, 0700);
    snprintf(lock, sizeof lock, "%s/service.lock", dir);
    int fd = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB)) {
        fprintf(stderr, "vaultmountd: already running, or %s cannot be written\n", dir);
        return 1;
    }
    if (db_open()) return 1;
    modules_start();
    int rc = server_run();
    modules_stop();
    /* Request threads may still be finishing, so leave without tearing down. */
    fflush(stderr);
    _exit(rc);
}
