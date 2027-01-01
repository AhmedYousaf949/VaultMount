/* SQLite access. Values are always bound, never pasted into the SQL text. */
#pragma once
#include "util.h"
#include <sqlite3.h>
#include <stdarg.h>

int db_open(void); /* creates the file (mode 0600) and the tables */
void db_close(void);
void db_path(char *out, size_t n);
sqlite3 *db_connect(void); /* a second connection, for the log thread */

/* fmt has one letter per bound value: i = int64_t, s = text (NULL allowed).
 * Integers MUST be passed as int64_t; use the I() macro. */
#define I(x) ((int64_t)(x))
json_object *db_rows(const char *sql, const char *fmt, ...); /* array of objects */
json_object *db_row(const char *sql, const char *fmt, ...);  /* first row or NULL */
int64_t db_int(const char *sql, const char *fmt, ...);       /* first value, 0 if none */
int db_run(const char *sql, const char *fmt, ...);           /* SQLITE_OK or an error */
int64_t db_insert(const char *sql, const char *fmt, ...);    /* new id, or -1 */
