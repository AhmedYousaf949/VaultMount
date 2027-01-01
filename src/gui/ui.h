/* Shared parts of the window: requests, messages, forms, tables, pages. */
#pragma once
#include "client.h"
#include <gtk/gtk.h>

/* ---- pages ---- */
typedef struct {
    const char *id, *title, *icon;
    int order;
    bool admin_only;
    GtkWidget *(*build)(void); /* called once after login */
    void (*refresh)(void);     /* called when the page is opened */
    void (*tick)(void);        /* called every second while it is open; may be NULL */
} Page;
void page_add(const Page *p);
#define ON_LOAD __attribute__((constructor)) static void

void app_show_page(const char *id);
void app_show_login(const char *message);
void app_logged_in(json_object *user); /* takes ownership */
void app_set_user(json_object *user);
json_object *app_user(void);
json_object *app_vaults(void); /* newest vault list, refreshed every second */
void app_poll_now(void);
GtkWindow *app_window(void);
GtkWidget *login_page_new(const char *message);

/* ---- requests; the window never waits, the reply comes to a callback ---- */
typedef void (*Reply)(json_object *reply, gpointer data);
json_object *req_new(const char *cmd);
/* Loads a list. On failure shows the error and calls back with NULL. If the same
 * callback was asked again meanwhile, the older answer is dropped. */
void api_load(json_object *req, Reply cb, gpointer data);
/* Performs an action. Failure is shown as a message; cb runs only on success. */
void api_do(json_object *req, const char *success, Reply cb, gpointer data);
/* Gives cb every answer, good or bad. quiet = no spinner. NULL = service is off. */
void api_raw(json_object *req, bool quiet, Reply cb, gpointer data);

void toast(bool good, const char *fmt, ...) G_GNUC_PRINTF(2, 3);
void confirm(const char *title, const char *detail, const char *action, void (*yes)(gpointer), gpointer data);

/* ---- small widgets ---- */
GtkWidget *ui_label(const char *text, const char *css);
GtkWidget *ui_box(bool vertical, int gap);
GtkWidget *ui_button(const char *text, const char *css, GCallback cb, gpointer data);
GtkWidget *ui_badge(const char *text, const char *css);
GtkWidget *ui_heading(const char *title, const char *sub);
void ui_add(GtkWidget *box, ...) G_GNUC_NULL_TERMINATED;
void ui_clear(GtkWidget *box);
GtkWidget *ui_page(GtkWidget **body); /* padded, scrolling page */
void ui_set_text(GtkWidget *label, const char *text); /* makes odd bytes safe */
char *ui_time(int64_t ns);
char *ui_size(int64_t bytes);

/* Drop-down with a value behind each label: {"All","", "Read","read", NULL} */
GtkWidget *drop_new(const char *const *pairs, GCallback changed, gpointer data);
const char *drop_value(GtkWidget *drop);
void drop_select(GtkWidget *drop, const char *value);
void drop_fill_vaults(GtkWidget *drop, const char *all_label, bool mine_only); /* keeps the choice */
GtkWidget *search_new(const char *hint, GCallback changed);
extern const char *const SINCE[]; /* any time, today, 7 days, 30 days */
int64_t since_value(const char *v);

/* ---- tables ---- */
typedef struct {
    GtkWidget *root, *list, *empty;
    GtkSizeGroup *col[12];
    int n, wide;
} Table;
Table *table_new(const char *const *titles, int wide, const char *empty_text); /* wide = column that grows */
void table_clear(Table *t);
/* item is attached to the row (a reference is taken); see table_item */
GtkWidget *table_row(Table *t, json_object *item);
void table_text(Table *t, GtkWidget *row, const char *text, const char *css);
void table_cell(Table *t, GtkWidget *row, GtkWidget *w);
void table_done(Table *t, bool filtered);
json_object *table_item(GtkWidget *row);
/* A button that carries a table item. */
GtkWidget *item_button(const char *text, const char *css, json_object *item, void (*cb)(GtkButton *, json_object *));

/* ---- forms: collect fields, send a command, show errors in place ---- */
typedef struct Form Form;
Form *form_new(const char *title, const char *cmd, const char *submit, const char *success, void (*after)(void));
void form_note(Form *f, const char *text, const char *css);
GtkWidget *form_text(Form *f, const char *key, const char *label, const char *value, const char *hint);
GtkWidget *form_secret(Form *f, const char *key, const char *label); /* key "repeat" must equal "password" */
GtkWidget *form_choice(Form *f, const char *key, const char *label, const char *const *pairs, const char *value);
GtkWidget *form_toggle(Form *f, const char *key, const char *label, bool on);
GtkWidget *form_number(Form *f, const char *key, const char *label, int value, int min, int max);
GtkWidget *form_multiline(Form *f, const char *key, const char *label, const char *value);
void form_path(Form *f, GtkWidget *entry, bool folder); /* adds a Browse button */
void form_hidden(Form *f, const char *key, int64_t value);
void form_wide(Form *f);
void form_show(Form *f);
