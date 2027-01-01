#include "ui.h"
#include <string.h>
#include <time.h>

/* ------------------------------------------------------- small widgets */

void ui_set_text(GtkWidget *l, const char *text) {
    char *s = g_utf8_make_valid(text ? text : "", -1); /* file names may hold any bytes */
    gtk_label_set_text(GTK_LABEL(l), s);
    g_free(s);
}
GtkWidget *ui_label(const char *text, const char *css) {
    GtkWidget *l = gtk_label_new(NULL);
    ui_set_text(l, text);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    if (css) {
        char **c = g_strsplit(css, " ", -1);
        for (int i = 0; c[i]; i++) gtk_widget_add_css_class(l, c[i]);
        g_strfreev(c);
    }
    return l;
}
GtkWidget *ui_box(bool vertical, int gap) {
    return gtk_box_new(vertical ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL, gap);
}
GtkWidget *ui_button(const char *text, const char *css, GCallback cb, gpointer data) {
    GtkWidget *b = gtk_button_new_with_label(text);
    if (css) gtk_widget_add_css_class(b, css);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    if (cb) g_signal_connect(b, "clicked", cb, data);
    return b;
}
GtkWidget *ui_badge(const char *text, const char *css) {
    GtkWidget *l = ui_label(text, "badge");
    gtk_widget_add_css_class(l, css);
    gtk_widget_set_halign(l, GTK_ALIGN_START);
    gtk_widget_set_valign(l, GTK_ALIGN_CENTER);
    return l;
}
GtkWidget *ui_heading(const char *title, const char *sub) {
    GtkWidget *b = ui_box(true, 2), *s = ui_label(sub, "dim");
    gtk_label_set_wrap(GTK_LABEL(s), true);
    ui_add(b, ui_label(title, "title"), s, NULL);
    gtk_widget_set_hexpand(b, true);
    return b;
}
void ui_add(GtkWidget *box, ...) {
    va_list ap;
    va_start(ap, box);
    for (GtkWidget *w; (w = va_arg(ap, GtkWidget *));) gtk_box_append(GTK_BOX(box), w);
    va_end(ap);
}
void ui_clear(GtkWidget *box) {
    for (GtkWidget *c; (c = gtk_widget_get_first_child(box));) gtk_box_remove(GTK_BOX(box), c);
}
GtkWidget *ui_page(GtkWidget **body) {
    GtkWidget *s = gtk_scrolled_window_new();
    *body = ui_box(true, 14);
    gtk_widget_add_css_class(*body, "page");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(s), *body);
    return s;
}
char *ui_time(int64_t ns) {
    time_t t = ns / NS, now = time(NULL);
    struct tm a, b;
    char out[40];
    localtime_r(&t, &a);
    localtime_r(&now, &b);
    bool today = a.tm_yday == b.tm_yday && a.tm_year == b.tm_year;
    strftime(out, sizeof out, today ? "%H:%M:%S" : "%d %b %H:%M", &a);
    return g_strdup(out);
}
char *ui_size(int64_t n) {
    if (n < 1024) return g_strdup_printf("%d B", (int)n);
    if (n < 1024 * 1024) return g_strdup_printf("%.1f KB", n / 1024.0);
    if (n < 1024LL * 1024 * 1024) return g_strdup_printf("%.1f MB", n / 1048576.0);
    return g_strdup_printf("%.1f GB", n / 1073741824.0);
}

/* ---------------------------------------------------------- drop-downs */

GtkWidget *drop_new(const char *const *pairs, GCallback changed, gpointer data) {
    GtkStringList *labels = gtk_string_list_new(NULL);
    GPtrArray *values = g_ptr_array_new_with_free_func(g_free);
    for (; *pairs; pairs += 2) {
        gtk_string_list_append(labels, pairs[0]);
        g_ptr_array_add(values, g_strdup(pairs[1]));
    }
    GtkWidget *d = gtk_drop_down_new(G_LIST_MODEL(labels), NULL);
    g_object_set_data_full(G_OBJECT(d), "values", values, (GDestroyNotify)g_ptr_array_unref);
    gtk_widget_set_valign(d, GTK_ALIGN_CENTER);
    if (changed) g_signal_connect(d, "notify::selected", changed, data);
    return d;
}
const char *drop_value(GtkWidget *d) {
    GPtrArray *v = g_object_get_data(G_OBJECT(d), "values");
    guint i = gtk_drop_down_get_selected(GTK_DROP_DOWN(d));
    return i < v->len ? g_ptr_array_index(v, i) : "";
}
void drop_select(GtkWidget *d, const char *value) {
    GPtrArray *v = g_object_get_data(G_OBJECT(d), "values");
    for (guint i = 0; i < v->len; i++)
        if (!g_strcmp0(g_ptr_array_index(v, i), value) &&
            gtk_drop_down_get_selected(GTK_DROP_DOWN(d)) != i)
            gtk_drop_down_set_selected(GTK_DROP_DOWN(d), i);
}
void drop_fill_vaults(GtkWidget *d, const char *all, bool mine) {
    char *keep = g_strdup(drop_value(d));
    GtkStringList *m = gtk_string_list_new(NULL);
    GPtrArray *v = g_ptr_array_new_with_free_func(g_free);
    GString *sign = g_string_new(NULL);
    if (all) {
        gtk_string_list_append(m, all);
        g_ptr_array_add(v, g_strdup("0"));
    }
    json_object *l = app_vaults();
    for (size_t i = 0; l && i < json_object_array_length(l); i++) {
        json_object *o = json_object_array_get_idx(l, i);
        if (mine && !jint(o, "mine", 0)) continue;
        gtk_string_list_append(m, jstr(o, "name"));
        g_ptr_array_add(v, g_strdup_printf("%d", (int)jint(o, "id", 0)));
        g_string_append_printf(sign, "%d:%s|", (int)jint(o, "id", 0), jstr(o, "name"));
    }
    /* Only touch the widget when the list really changed, or an open menu closes. */
    if (g_strcmp0(sign->str, g_object_get_data(G_OBJECT(d), "sign")) ||
        !g_object_get_data(G_OBJECT(d), "sign")) {
        g_object_set_data_full(G_OBJECT(d), "sign", g_strdup(sign->str), g_free);
        g_object_set_data_full(G_OBJECT(d), "values", v, (GDestroyNotify)g_ptr_array_unref);
        gtk_drop_down_set_model(GTK_DROP_DOWN(d), G_LIST_MODEL(m));
        drop_select(d, keep);
    } else g_ptr_array_unref(v);
    g_object_unref(m);
    g_string_free(sign, true);
    g_free(keep);
}
GtkWidget *search_new(const char *hint, GCallback changed) {
    GtkWidget *s = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(s), hint);
    gtk_widget_set_hexpand(s, true);
    gtk_widget_set_valign(s, GTK_ALIGN_CENTER);
    g_signal_connect(s, "search-changed", changed, NULL);
    return s;
}
const char *const SINCE[] = {"Any time", "", "Today", "today", "Last 7 days", "7", "Last 30 days", "30", NULL};
int64_t since_value(const char *v) {
    if (!*v) return 0;
    if (strcmp(v, "today")) return now_ns() - atoi(v) * 86400 * NS;
    time_t t = time(NULL);
    struct tm d;
    localtime_r(&t, &d);
    d.tm_hour = d.tm_min = d.tm_sec = 0;
    return mktime(&d) * NS;
}

/* -------------------------------------------------------------- tables */

static void unref_json(gpointer p) { json_object_put(p); }

static GtkWidget *cell_box(Table *t, int i) {
    GtkWidget *b = ui_box(false, 6);
    gtk_size_group_add_widget(t->col[i], b);
    gtk_widget_set_hexpand(b, i == t->wide);
    return b;
}
Table *table_new(const char *const *titles, int wide, const char *empty_text) {
    Table *t = g_new0(Table, 1);
    GtkWidget *head = ui_box(false, 16), *stack = ui_box(true, 0);
    t->wide = wide;
    gtk_widget_add_css_class(head, "thead");
    for (; titles[t->n]; t->n++) {
        t->col[t->n] = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
        GtkWidget *c = cell_box(t, t->n);
        ui_add(c, ui_label(titles[t->n], "dim small"), NULL);
        ui_add(head, c, NULL);
    }
    t->list = gtk_list_box_new();
    gtk_widget_add_css_class(t->list, "table");
    t->empty = ui_label(empty_text, "dim empty");
    gtk_label_set_xalign(GTK_LABEL(t->empty), 0.5);
    ui_add(stack, head, t->list, t->empty, NULL);
    gtk_widget_add_css_class(stack, "card");
    g_object_set_data_full(G_OBJECT(stack), "empty", g_strdup(empty_text), g_free);
    ui_set_text(t->empty, "Loading…");
    t->root = stack;
    return t;
}
void table_clear(Table *t) {
    for (GtkWidget *c; (c = gtk_widget_get_first_child(t->list));) gtk_list_box_remove(GTK_LIST_BOX(t->list), c);
}
GtkWidget *table_row(Table *t, json_object *item) {
    GtkWidget *row = gtk_list_box_row_new(), *b = ui_box(false, 16);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), b);
    g_object_set_data_full(G_OBJECT(row), "item", json_object_get(item), unref_json);
    gtk_list_box_append(GTK_LIST_BOX(t->list), row);
    return row;
}
void table_cell(Table *t, GtkWidget *row, GtkWidget *w) {
    GtkWidget *b = gtk_list_box_row_get_child(GTK_LIST_BOX_ROW(row));
    int i = 0;
    for (GtkWidget *c = gtk_widget_get_first_child(b); c; c = gtk_widget_get_next_sibling(c)) i++;
    GtkWidget *c = cell_box(t, i);
    if (w) ui_add(c, w, NULL);
    ui_add(b, c, NULL);
}
void table_text(Table *t, GtkWidget *row, const char *text, const char *css) {
    GtkWidget *l = ui_label(text, css);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 28);
    gtk_widget_set_tooltip_text(l, gtk_label_get_text(GTK_LABEL(l)));
    table_cell(t, row, l);
}
void table_done(Table *t, bool filtered) {
    bool none = !gtk_widget_get_first_child(t->list);
    gtk_widget_set_visible(t->empty, none);
    gtk_widget_set_visible(t->list, !none);
    ui_set_text(t->empty, filtered ? "Nothing matches these filters."
                                   : g_object_get_data(G_OBJECT(t->root), "empty"));
}
json_object *table_item(GtkWidget *row) { return row ? g_object_get_data(G_OBJECT(row), "item") : NULL; }

static void item_closure_free(gpointer p, GClosure *c) { json_object_put(p); }
GtkWidget *item_button(const char *text, const char *css, json_object *item, void (*cb)(GtkButton *, json_object *)) {
    GtkWidget *b = ui_button(text, css, NULL, NULL);
    gtk_widget_add_css_class(b, "slim");
    g_signal_connect_data(b, "clicked", G_CALLBACK(cb), json_object_get(item), item_closure_free, 0);
    return b;
}

/* --------------------------------------------------------------- forms */

typedef enum { TEXT, SECRET, CHOICE, TOGGLE, NUMBER, MULTI, HIDDEN } Kind;
typedef struct {
    Kind kind;
    char *key;
    GtkWidget *w;
    int64_t value;
} Field;
struct Form {
    GtkWidget *win, *body, *error, *submit, *cancel, *spin;
    char *cmd, *success, *label;
    void (*after)(void);
    GArray *fields;
    bool busy;
};

static void form_free(gpointer p, GObject *was) {
    Form *f = p;
    for (guint i = 0; i < f->fields->len; i++) g_free(g_array_index(f->fields, Field, i).key);
    g_array_unref(f->fields);
    g_free(f->cmd);
    g_free(f->success);
    g_free(f);
}
static void form_problem(Form *f, const char *text) {
    ui_set_text(f->error, text);
    gtk_widget_set_visible(f->error, *text);
}
static void form_busy(Form *f, bool busy) {
    f->busy = busy;
    gtk_widget_set_sensitive(f->submit, !busy);
    gtk_widget_set_sensitive(f->cancel, !busy);
    gtk_widget_set_visible(f->spin, busy);
}
static void form_reply(json_object *r, gpointer data) {
    Form *f = data;
    form_busy(f, false);
    if (!r) form_problem(f, "The background service is not running.");
    else if (!jbool(r, "ok", false)) form_problem(f, jstr(r, "error"));
    else {
        void (*after)(void) = f->after;
        if (*jstr(r, "warning")) toast(false, "%s", jstr(r, "warning"));
        else if (f->success) toast(true, "%s", f->success);
        gtk_window_destroy(GTK_WINDOW(f->win));
        app_poll_now();
        if (after) after();
    }
}
static void form_submit(GtkWidget *w, Form *f) {
    if (f->busy) return;
    json_object *q = req_new(f->cmd);
    for (guint i = 0; i < f->fields->len; i++) {
        Field *x = &g_array_index(f->fields, Field, i);
        switch (x->kind) {
        case TEXT: case SECRET: jset_str(q, x->key, gtk_editable_get_text(GTK_EDITABLE(x->w))); break;
        case CHOICE: {
            const char *v = drop_value(x->w);
            if (g_str_has_suffix(x->key, "_id")) jset_int(q, x->key, atoll(v));
            else jset_str(q, x->key, v);
            break;
        }
        case TOGGLE: jset_bool(q, x->key, gtk_switch_get_active(GTK_SWITCH(x->w))); break;
        case NUMBER: jset_int(q, x->key, gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(x->w))); break;
        case HIDDEN: jset_int(q, x->key, x->value); break;
        case MULTI: {
            GtkTextIter a, b;
            GtkTextBuffer *t = gtk_text_view_get_buffer(GTK_TEXT_VIEW(x->w));
            gtk_text_buffer_get_bounds(t, &a, &b);
            char *s = gtk_text_buffer_get_text(t, &a, &b, true);
            jset_str(q, x->key, s);
            g_free(s);
        }
        }
    }
    json_object *rep;
    if (json_object_object_get_ex(q, "repeat", &rep) && strcmp(jstr(q, "repeat"), jstr(q, "password"))) {
        form_problem(f, "The two passwords are not the same.");
        json_object_put(q);
        return;
    }
    form_problem(f, "");
    form_busy(f, true);
    api_raw(q, true, form_reply, f);
}
static gboolean form_close(GtkWindow *w, Form *f) { return f->busy; } /* wait for the answer first */
static void form_cancel(GtkButton *b, Form *f) { gtk_window_destroy(GTK_WINDOW(f->win)); }
static gboolean form_key(GtkEventControllerKey *c, guint key, guint code, GdkModifierType m, Form *f) {
    if (key != GDK_KEY_Escape || f->busy) return false;
    gtk_window_destroy(GTK_WINDOW(f->win));
    return true;
}

Form *form_new(const char *title, const char *cmd, const char *submit, const char *success, void (*after)(void)) {
    Form *f = g_new0(Form, 1);
    f->cmd = g_strdup(cmd);
    f->success = g_strdup(success);
    f->after = after;
    f->fields = g_array_new(false, true, sizeof(Field));
    f->win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(f->win), title);
    gtk_window_set_transient_for(GTK_WINDOW(f->win), app_window());
    gtk_window_set_modal(GTK_WINDOW(f->win), true);
    gtk_window_set_default_size(GTK_WINDOW(f->win), 460, -1);
    gtk_window_set_resizable(GTK_WINDOW(f->win), false);
    f->body = ui_box(true, 10);
    gtk_widget_add_css_class(f->body, "form");
    ui_add(f->body, ui_label(title, "title"), NULL);
    f->error = ui_label("", "problem");
    gtk_label_set_wrap(GTK_LABEL(f->error), true);
    gtk_label_set_max_width_chars(GTK_LABEL(f->error), 50);
    gtk_widget_set_visible(f->error, false);
    f->submit = ui_button(submit, "primary", G_CALLBACK(form_submit), f);
    f->cancel = ui_button("Cancel", NULL, G_CALLBACK(form_cancel), f);
    f->spin = gtk_spinner_new();
    gtk_spinner_start(GTK_SPINNER(f->spin));
    gtk_widget_set_visible(f->spin, false);
    g_signal_connect(f->win, "close-request", G_CALLBACK(form_close), f);
    GtkEventController *k = gtk_event_controller_key_new();
    g_signal_connect(k, "key-pressed", G_CALLBACK(form_key), f);
    gtk_widget_add_controller(f->win, k);
    g_object_weak_ref(G_OBJECT(f->win), form_free, f);
    return f;
}
static void add_field(Form *f, Kind k, const char *key, const char *label, GtkWidget *w, bool beside) {
    Field x = {.kind = k, .key = g_strdup(key), .w = w};
    g_array_append_val(f->fields, x);
    if (!w) return;
    GtkWidget *b = ui_box(!beside, beside ? 12 : 4), *l = ui_label(label, beside ? NULL : "small");
    gtk_widget_set_hexpand(l, beside);
    ui_add(b, l, w, NULL);
    gtk_accessible_update_property(GTK_ACCESSIBLE(w), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    ui_add(f->body, b, NULL);
}
void form_note(Form *f, const char *text, const char *css) {
    GtkWidget *l = ui_label(text, css);
    gtk_label_set_wrap(GTK_LABEL(l), true);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 50);
    ui_add(f->body, l, NULL);
}
GtkWidget *form_text(Form *f, const char *key, const char *label, const char *value, const char *hint) {
    GtkWidget *e = gtk_entry_new();
    if (value) gtk_editable_set_text(GTK_EDITABLE(e), value);
    if (hint) gtk_entry_set_placeholder_text(GTK_ENTRY(e), hint);
    gtk_widget_set_hexpand(e, true);
    g_signal_connect(e, "activate", G_CALLBACK(form_submit), f);
    add_field(f, TEXT, key, label, e, false);
    return e;
}
GtkWidget *form_secret(Form *f, const char *key, const char *label) {
    GtkWidget *e = gtk_password_entry_new();
    gtk_password_entry_set_show_peek_icon(GTK_PASSWORD_ENTRY(e), true);
    g_signal_connect(e, "activate", G_CALLBACK(form_submit), f);
    add_field(f, SECRET, key, label, e, false);
    return e;
}
GtkWidget *form_choice(Form *f, const char *key, const char *label, const char *const *pairs, const char *value) {
    GtkWidget *d = drop_new(pairs, NULL, NULL);
    if (value) drop_select(d, value);
    add_field(f, CHOICE, key, label, d, false);
    return d;
}
GtkWidget *form_toggle(Form *f, const char *key, const char *label, bool on) {
    GtkWidget *s = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(s), on);
    add_field(f, TOGGLE, key, label, s, true);
    return s;
}
GtkWidget *form_number(Form *f, const char *key, const char *label, int value, int min, int max) {
    GtkWidget *s = gtk_spin_button_new_with_range(min, max, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), value);
    add_field(f, NUMBER, key, label, s, true);
    return s;
}
GtkWidget *form_multiline(Form *f, const char *key, const char *label, const char *value) {
    GtkWidget *t = gtk_text_view_new(), *s = gtk_scrolled_window_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(t), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(t), true);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(t), 8);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(t), 6);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(t)), value ? value : "", -1);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(s), t);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(s), 220);
    gtk_widget_add_css_class(s, "textbox");
    add_field(f, MULTI, key, label, s, false);
    g_array_index(f->fields, Field, f->fields->len - 1).w = t;
    return t;
}
void form_hidden(Form *f, const char *key, int64_t value) {
    add_field(f, HIDDEN, key, NULL, NULL, false);
    g_array_index(f->fields, Field, f->fields->len - 1).value = value;
}
void form_wide(Form *f) { gtk_window_set_default_size(GTK_WINDOW(f->win), 640, -1); }

static void path_chosen(GObject *d, GAsyncResult *res, gpointer entry) {
    bool folder = g_object_get_data(d, "folder") != NULL;
    GFile *g = folder ? gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(d), res, NULL)
                      : gtk_file_dialog_open_finish(GTK_FILE_DIALOG(d), res, NULL);
    if (g) {
        char *p = g_file_get_path(g);
        if (p && GTK_IS_EDITABLE(entry)) gtk_editable_set_text(GTK_EDITABLE(entry), p);
        g_free(p);
        g_object_unref(g);
    }
    g_object_unref(entry);
}
static void browse(GtkButton *b, GtkWidget *entry) {
    GtkFileDialog *d = gtk_file_dialog_new();
    GtkWindow *w = GTK_WINDOW(gtk_widget_get_root(entry));
    if (g_object_get_data(G_OBJECT(b), "folder")) {
        g_object_set_data(G_OBJECT(d), "folder", GINT_TO_POINTER(1));
        gtk_file_dialog_select_folder(d, w, NULL, path_chosen, g_object_ref(entry));
    } else gtk_file_dialog_open(d, w, NULL, path_chosen, g_object_ref(entry));
    g_object_unref(d);
}
void form_path(Form *f, GtkWidget *entry, bool folder) {
    GtkWidget *outer = gtk_widget_get_parent(entry), *line = ui_box(false, 8);
    GtkWidget *b = ui_button("Browse…", NULL, G_CALLBACK(browse), entry);
    if (folder) g_object_set_data(G_OBJECT(b), "folder", GINT_TO_POINTER(1));
    g_object_ref(entry);
    gtk_box_remove(GTK_BOX(outer), entry);
    ui_add(line, entry, b, NULL);
    g_object_unref(entry);
    ui_add(outer, line, NULL);
}
void form_show(Form *f) {
    GtkWidget *line = ui_box(false, 8);
    gtk_widget_set_margin_top(line, 8);
    ui_add(line, f->submit, f->cancel, f->spin, NULL);
    ui_add(f->body, f->error, line, NULL);
    gtk_window_set_child(GTK_WINDOW(f->win), f->body);
    gtk_window_present(GTK_WINDOW(f->win));
}
