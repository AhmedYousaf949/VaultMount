#include "db.h"
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <unistd.h>

static sqlite3 *db;
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;

static const char *SCHEMA =
    "CREATE TABLE IF NOT EXISTS users("
    " id INTEGER PRIMARY KEY, username TEXT NOT NULL UNIQUE COLLATE NOCASE,"
    " full_name TEXT NOT NULL, email TEXT NOT NULL UNIQUE COLLATE NOCASE,"
    " role TEXT NOT NULL CHECK(role IN('owner','admin')),"
    " pass_hash TEXT NOT NULL, active INTEGER NOT NULL DEFAULT 1,"
    " failed INTEGER NOT NULL DEFAULT 0, retry_at INTEGER NOT NULL DEFAULT 0,"
    " created_at INTEGER NOT NULL);"

    "CREATE TABLE IF NOT EXISTS sessions("
    " token_hash TEXT PRIMARY KEY,"
    " user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,"
    " created_at INTEGER NOT NULL, expires_at INTEGER NOT NULL);"

    /* Deleted vaults keep their row so that the access log stays complete. */
    "CREATE TABLE IF NOT EXISTS vaults("
    " id INTEGER PRIMARY KEY, owner_id INTEGER NOT NULL REFERENCES users(id),"
    " name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '',"
    " backing TEXT NOT NULL, mount TEXT NOT NULL,"
    " idle_minutes INTEGER NOT NULL DEFAULT 5 CHECK(idle_minutes BETWEEN 1 AND 60),"
    " on_idle INTEGER NOT NULL DEFAULT 1, on_screen INTEGER NOT NULL DEFAULT 1,"
    " on_suspend INTEGER NOT NULL DEFAULT 1, warn INTEGER NOT NULL DEFAULT 1,"
    " failed INTEGER NOT NULL DEFAULT 0, retry_at INTEGER NOT NULL DEFAULT 0,"
    " created_at INTEGER NOT NULL, deleted_at INTEGER,"
    " CHECK(on_idle OR on_screen OR on_suspend));"
    "CREATE UNIQUE INDEX IF NOT EXISTS vault_name ON vaults(owner_id,name COLLATE NOCASE)"
    " WHERE deleted_at IS NULL;"
    "CREATE UNIQUE INDEX IF NOT EXISTS vault_mount ON vaults(mount) WHERE deleted_at IS NULL;"
    "CREATE UNIQUE INDEX IF NOT EXISTS vault_backing ON vaults(backing) WHERE deleted_at IS NULL;"

    "CREATE TABLE IF NOT EXISTS vault_files("
    " id INTEGER PRIMARY KEY, vault_id INTEGER NOT NULL REFERENCES vaults(id) ON DELETE CASCADE,"
    " path TEXT NOT NULL, category TEXT NOT NULL DEFAULT 'Other',"
    " note TEXT NOT NULL DEFAULT '', size INTEGER NOT NULL DEFAULT 0,"
    " created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL, UNIQUE(vault_id,path));"

    "CREATE TABLE IF NOT EXISTS access_log("
    " id INTEGER PRIMARY KEY, vault_id INTEGER NOT NULL REFERENCES vaults(id),"
    " time INTEGER NOT NULL, pid INTEGER, tid INTEGER, uid INTEGER,"
    " process TEXT, exe TEXT, op TEXT NOT NULL, path TEXT NOT NULL,"
    " calls INTEGER NOT NULL, bytes INTEGER NOT NULL, result INTEGER NOT NULL,"
    " state TEXT NOT NULL, prev_hash BLOB NOT NULL, hash BLOB NOT NULL);"
    "CREATE INDEX IF NOT EXISTS log_time ON access_log(vault_id,time);"
    /* Last entry, so that removing rows from the end is noticed too. */
    "CREATE TABLE IF NOT EXISTS log_head("
    " one INTEGER PRIMARY KEY CHECK(one=1), last_id INTEGER NOT NULL, hash BLOB NOT NULL);"

    "CREATE TABLE IF NOT EXISTS lock_events("
    " id INTEGER PRIMARY KEY, vault_id INTEGER NOT NULL REFERENCES vaults(id),"
    " time INTEGER NOT NULL, event TEXT NOT NULL, reason TEXT NOT NULL);"

    "CREATE TABLE IF NOT EXISTS alert_rules("
    " id INTEGER PRIMARY KEY, user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,"
    " vault_id INTEGER REFERENCES vaults(id) ON DELETE CASCADE,"
    " name TEXT NOT NULL, process TEXT NOT NULL DEFAULT '', op TEXT NOT NULL DEFAULT 'any',"
    " result TEXT NOT NULL DEFAULT 'any',"
    " severity TEXT NOT NULL CHECK(severity IN('low','medium','high')),"
    " enabled INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL, UNIQUE(user_id,name));";

void db_path(char *out, size_t n) {
    char d[PATH_MAX - 32];
    data_dir(d, sizeof d);
    snprintf(out, n, "%s/vaultmount.db", d);
}

sqlite3 *db_connect(void) {
    char p[PATH_MAX];
    db_path(p, sizeof p);
    sqlite3 *c = NULL;
    if (sqlite3_open_v2(p, &c, SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX, NULL) ||
        sqlite3_busy_timeout(c, 5000) ||
        sqlite3_exec(c, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;"
                        "PRAGMA foreign_keys=ON;", NULL, NULL, NULL)) {
        fprintf(stderr, "database: %s\n", c ? sqlite3_errmsg(c) : "out of memory");
        sqlite3_close(c);
        return NULL;
    }
    return c;
}

int db_open(void) {
    char p[PATH_MAX];
    data_dir(p, sizeof p);
    if (mkdirs(p, 0700)) return -1;
    db_path(p, sizeof p);
    int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600); /* private from the first moment */
    if (fd < 0) return -1;
    fchmod(fd, 0600);
    close(fd);
    char *err = NULL;
    if (!(db = db_connect())) return -1;
    if (sqlite3_exec(db, SCHEMA, NULL, NULL, &err)) {
        fprintf(stderr, "database: %s\n", err);
        sqlite3_free(err);
        return -1;
    }
    return 0;
}
void db_close(void) {
    sqlite3_close(db);
    db = NULL;
}

static sqlite3_stmt *prepare(const char *sql, const char *fmt, va_list ap) {
    sqlite3_stmt *s = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &s, NULL)) {
        fprintf(stderr, "sql: %s\n  in: %s\n", sqlite3_errmsg(db), sql);
        return NULL;
    }
    for (int i = 1; *fmt; fmt++, i++) {
        if (*fmt == 'i') sqlite3_bind_int64(s, i, va_arg(ap, int64_t));
        else {
            const char *t = va_arg(ap, const char *);
            if (t) sqlite3_bind_text(s, i, t, -1, SQLITE_TRANSIENT);
        }
    }
    return s;
}

json_object *db_rows(const char *sql, const char *fmt, ...) {
    json_object *arr = json_object_new_array();
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&mx);
    sqlite3_stmt *s = prepare(sql, fmt, ap);
    while (s && sqlite3_step(s) == SQLITE_ROW) {
        json_object *o = json_object_new_object();
        for (int i = 0; i < sqlite3_column_count(s); i++) {
            const char *name = sqlite3_column_name(s, i);
            switch (sqlite3_column_type(s, i)) {
            case SQLITE_INTEGER: jset_int(o, name, sqlite3_column_int64(s, i)); break;
            case SQLITE_NULL: json_object_object_add(o, name, NULL); break;
            default: jset_str(o, name, (const char *)sqlite3_column_text(s, i));
            }
        }
        json_object_array_add(arr, o);
    }
    sqlite3_finalize(s);
    pthread_mutex_unlock(&mx);
    va_end(ap);
    return arr;
}

json_object *db_row(const char *sql, const char *fmt, ...) {
    json_object *o = NULL;
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&mx);
    sqlite3_stmt *s = prepare(sql, fmt, ap);
    if (s && sqlite3_step(s) == SQLITE_ROW) {
        o = json_object_new_object();
        for (int i = 0; i < sqlite3_column_count(s); i++) {
            if (sqlite3_column_type(s, i) == SQLITE_INTEGER)
                jset_int(o, sqlite3_column_name(s, i), sqlite3_column_int64(s, i));
            else
                jset_str(o, sqlite3_column_name(s, i), (const char *)sqlite3_column_text(s, i));
        }
    }
    sqlite3_finalize(s);
    pthread_mutex_unlock(&mx);
    va_end(ap);
    return o;
}

int64_t db_int(const char *sql, const char *fmt, ...) {
    int64_t v = 0;
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&mx);
    sqlite3_stmt *s = prepare(sql, fmt, ap);
    if (s && sqlite3_step(s) == SQLITE_ROW) v = sqlite3_column_int64(s, 0);
    sqlite3_finalize(s);
    pthread_mutex_unlock(&mx);
    va_end(ap);
    return v;
}

static int run(const char *sql, const char *fmt, va_list ap, int64_t *id) {
    pthread_mutex_lock(&mx);
    sqlite3_stmt *s = prepare(sql, fmt, ap);
    int rc = s ? sqlite3_step(s) : SQLITE_ERROR;
    if (s) rc = sqlite3_finalize(s);
    if (!rc && id) *id = sqlite3_last_insert_rowid(db);
    pthread_mutex_unlock(&mx);
    return rc;
}
int db_run(const char *sql, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int rc = run(sql, fmt, ap, NULL);
    va_end(ap);
    return rc;
}
int64_t db_insert(const char *sql, const char *fmt, ...) {
    int64_t id = -1;
    va_list ap;
    va_start(ap, fmt);
    if (run(sql, fmt, ap, &id)) id = -1;
    va_end(ap);
    return id;
}
