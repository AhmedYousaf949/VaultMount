/* The window: login, side bar, page switching, messages and requests. */
#include "ui.h"
#include <libgen.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *CSS =
    "window{background:#eef1f0;color:#17211f;}"
    ".side{background:#e0e5e2;padding:14px 10px;}"
    ".nav{background:none;border:none;box-shadow:none;padding:8px 12px;font-weight:normal;color:#17211f;}"
    ".nav:hover{background:#d3dad6;}.nav.on{background:#fff;font-weight:bold;}"
    ".page{padding:22px 26px;}.title{font-size:20px;font-weight:bold;}.small{font-size:12px;}"
    ".section{font-weight:bold;}.dim{color:#54625e;}.mono{font-family:monospace;font-size:13px;}"
    ".card{background:#fff;border:1px solid #d6ddd9;border-radius:8px;}.pad{padding:14px 16px;}"
    ".thead{padding:9px 14px;border-bottom:1px solid #d6ddd9;}"
    ".table{background:none;}.table>row{padding:8px 14px;border-bottom:1px solid #edf0ef;color:#17211f;}"
    ".table>row:hover{background:#f5f8f7;}.table>row:selected{background:#deede7;color:#17211f;}"
    ".empty{padding:28px;}.num{font-size:26px;font-weight:bold;}"
    ".locked{background:#deede7;border-radius:8px;}.unlocked{background:#fce8cb;border-radius:8px;}"
    ".green{color:#0b5d4b;}.amber{color:#844700;}.red{color:#a3201a;}.state{font-size:22px;font-weight:bold;}"
    ".badge{border-radius:5px;padding:1px 8px;font-size:12px;font-weight:bold;}"
    ".b-green{background:#deede7;color:#0b5d4b;}.b-amber{background:#fce8cb;color:#844700;}"
    ".b-red{background:#fbdad7;color:#a3201a;}.b-grey{background:#e6eae8;color:#54625e;}"
    "button,dropdown>button{background:#fff;color:#17211f;border:1px solid #b9c3be;border-radius:6px;"
    "box-shadow:none;text-shadow:none;padding:5px 12px;}button:hover{background:#f1f5f3;}"
    "button:disabled{color:#8b9692;}button.slim{padding:2px 10px;min-height:22px;font-size:12px;}"
    "button.primary{background:#0b5d4b;color:#fff;border-color:#0b5d4b;}button.primary:hover{background:#094c3d;}"
    "button.primary:disabled{background:#a9b8b2;border-color:#a9b8b2;color:#fff;}"
    "button.danger{color:#a3201a;border-color:#d9a19d;}button.danger:hover{background:#fbdad7;}"
    "entry,password,spinbutton,.textbox{background:#fff;color:#17211f;border:1px solid #b9c3be;border-radius:6px;}"
    ".textbox textview,.textbox textview text{background:#fff;color:#17211f;}"
    ".form{padding:22px;}.problem{background:#fbdad7;color:#a3201a;border-radius:6px;padding:8px 12px;}"
    ".note{background:#fce8cb;color:#6b3a00;border-radius:6px;padding:8px 12px;}"
    ".toast{border-radius:8px;padding:10px 16px;color:#fff;font-weight:bold;margin-bottom:18px;}"
    ".toast.good{background:#0b5d4b;}.toast.bad{background:#a3201a;}"
    ".vaultrow{border-radius:8px;}progressbar>trough,progressbar>trough>progress{min-height:7px;border-radius:4px;}"
    ".unlocked progressbar>trough>progress{background:#a85c00;}.unlocked progressbar>trough{background:#efd2a6;}";

static GtkWidget *win, *root, *stack, *toast_label, *busy_spin, *footer;
static const Page *pages[16], *current;
static GtkWidget *nav_button[16];
static int npages;
static json_object *user, *vaults;
static char token[128];
static unsigned generation; /* changes at login and logout, so late answers are dropped */
static int busy;
static bool polling;

void page_add(const Page *p) {
    int i = npages++;
    for (; i > 0 && pages[i - 1]->order > p->order; i--) pages[i] = pages[i - 1];
    pages[i] = p;
}
json_object *app_user(void) { return user; }
json_object *app_vaults(void) { return vaults; }
GtkWindow *app_window(void) { return GTK_WINDOW(win); }

/* ------------------------------------------------------------ messages */

static guint toast_timer;
static gboolean toast_hide(gpointer p) {
    gtk_widget_set_visible(toast_label, false);
    toast_timer = 0;
    return false;
}
void toast(bool good, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char *s = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    ui_set_text(toast_label, s);
    g_free(s);
    gtk_widget_remove_css_class(toast_label, good ? "bad" : "good");
    gtk_widget_add_css_class(toast_label, good ? "good" : "bad");
    gtk_widget_set_visible(toast_label, true);
    if (toast_timer) g_source_remove(toast_timer);
    toast_timer = g_timeout_add_seconds(good ? 4 : 8, toast_hide, NULL);
}

typedef struct {
    void (*yes)(gpointer);
    gpointer data;
} Question;
static void answered(GObject *d, GAsyncResult *r, gpointer p) {
    Question *q = p;
    if (gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(d), r, NULL) == 1) q->yes(q->data);
    g_free(q);
}
void confirm(const char *title, const char *detail, const char *action, void (*yes)(gpointer), gpointer data) {
    Question *q = g_new(Question, 1);
    *q = (Question){yes, data};
    GtkAlertDialog *d = gtk_alert_dialog_new("%s", title);
    gtk_alert_dialog_set_detail(d, detail);
    gtk_alert_dialog_set_buttons(d, (const char *[]){"Cancel", action, NULL});
    gtk_alert_dialog_set_cancel_button(d, 0);
    gtk_alert_dialog_set_default_button(d, 0);
    gtk_alert_dialog_choose(d, GTK_WINDOW(win), NULL, answered, q);
    g_object_unref(d);
}

/* ------------------------------------------------------------ requests */

typedef struct {
    json_object *req;
    Reply cb;
    gpointer data;
    unsigned gen, serial;
    bool quiet, latest_only, action;
    char *success;
} Call;
static GHashTable *serials; /* callback -> number of its newest request */

json_object *req_new(const char *cmd) {
    json_object *o = json_object_new_object();
    jset_str(o, "cmd", cmd);
    jset_str(o, "token", token);
    return o;
}
static void free_reply(gpointer p) { json_object_put(p); }
static void run_call(GTask *t, gpointer src, gpointer data, GCancellable *c) {
    g_task_return_pointer(t, client_call(((Call *)data)->req), free_reply);
}
static void call_done(GObject *src, GAsyncResult *res, gpointer p) {
    Call *c = p;
    json_object *r = g_task_propagate_pointer(G_TASK(res), NULL);
    bool good = r && jbool(r, "ok", false);
    if (!c->quiet && --busy == 0) gtk_widget_set_visible(busy_spin, false);
    bool expired = r && !good && user && !strcmp(jstr(r, "code"), "login");
    if (c->gen != generation) { /* the user has logged out meanwhile */
    } else if (c->latest_only && c->serial != GPOINTER_TO_UINT(g_hash_table_lookup(serials, c->cb))) {
    } else if (c->latest_only || c->action) {
        if (!good && !expired) toast(false, "%s", r ? jstr(r, "error") : "The background service is not running.");
        if (good && c->success) toast(true, "%s", c->success);
        if (c->cb && (good || c->latest_only)) c->cb(good ? r : NULL, c->data);
    } else c->cb(r, c->data);
    if (expired && c->gen == generation) app_show_login("Your login has ended. Please log in again.");
    json_object_put(r);
    json_object_put(c->req);
    g_free(c->success);
    g_free(c);
}
static void send_call(Call *c) {
    c->gen = generation;
    if (!c->quiet && busy++ == 0) gtk_widget_set_visible(busy_spin, true);
    GTask *t = g_task_new(NULL, NULL, call_done, c);
    g_task_set_task_data(t, c, NULL);
    g_task_run_in_thread(t, run_call);
    g_object_unref(t);
}
void api_raw(json_object *req, bool quiet, Reply cb, gpointer data) {
    Call *c = g_new0(Call, 1);
    c->req = req, c->cb = cb, c->data = data, c->quiet = quiet;
    send_call(c);
}
void api_load(json_object *req, Reply cb, gpointer data) {
    Call *c = g_new0(Call, 1);
    c->req = req, c->cb = cb, c->data = data, c->latest_only = true;
    c->serial = GPOINTER_TO_UINT(g_hash_table_lookup(serials, cb)) + 1;
    g_hash_table_insert(serials, cb, GUINT_TO_POINTER(c->serial));
    send_call(c);
}
void api_do(json_object *req, const char *success, Reply cb, gpointer data) {
    Call *c = g_new0(Call, 1);
    c->req = req, c->cb = cb, c->data = data, c->action = true, c->success = g_strdup(success);
    send_call(c);
}

/* --------------------------------------------------------------- shell */

static void draw_footer(void) {
    if (!footer) return;
    int open = 0, mine = 0;
    for (size_t i = 0; vaults && i < json_object_array_length(vaults); i++) {
        json_object *v = json_object_array_get_idx(vaults, i);
        if (!jint(v, "mine", 0)) continue;
        mine++;
        open += !strcmp(jstr(v, "state"), "unlocked");
    }
    char *s = !mine ? g_strdup("No vaults") : open ? g_strdup_printf("%d of %d unlocked", open, mine)
                                                    : g_strdup("All locked");
    ui_set_text(footer, s);
    g_free(s);
    gtk_widget_remove_css_class(footer, open ? "green" : "amber");
    gtk_widget_add_css_class(footer, open ? "amber" : "green");
}
static void got_vaults(json_object *r, gpointer p) {
    json_object *l;
    static bool was_down;
    polling = false;
    if (!r) {
        if (!was_down) toast(false, "The background service is not running.");
        was_down = true;
        return;
    }
    was_down = false;
    if (!json_object_object_get_ex(r, "vaults", &l)) return;
    json_object_put(vaults);
    vaults = json_object_get(l);
    draw_footer();
    if (current && current->tick) current->tick();
}
void app_poll_now(void) {
    if (!user) return;
    polling = true;
    api_raw(req_new("vault_list"), true, got_vaults, NULL);
}
static gboolean every_second(gpointer p) {
    if (user && !polling) app_poll_now();
    return true;
}

void app_show_page(const char *id) {
    for (int i = 0; i < npages; i++) {
        if (!nav_button[i]) continue;
        if (strcmp(pages[i]->id, id)) {
            gtk_widget_remove_css_class(nav_button[i], "on");
            continue;
        }
        gtk_widget_add_css_class(nav_button[i], "on");
        gtk_stack_set_visible_child_name(GTK_STACK(stack), id);
        current = pages[i];
        if (current->refresh) current->refresh();
    }
}
static void nav_clicked(GtkButton *b, const Page *p) { app_show_page(p->id); }

static void logged_out(json_object *r, gpointer p) { app_show_login("You are logged out. Your vaults are locked."); }
static void then_logout(json_object *r, gpointer p) { api_raw(req_new("logout"), false, logged_out, NULL); }
static void do_logout(GtkButton *b, gpointer p) { api_raw(req_new("vault_lock_all"), false, then_logout, NULL); }

static void clear_state(void) {
    generation++;
    polling = false;
    current = NULL;
    footer = NULL;
    memset(nav_button, 0, sizeof nav_button);
    json_object_put(user);
    json_object_put(vaults);
    user = vaults = NULL;
    ui_clear(root);
}
void app_show_login(const char *message) {
    clear_state();
    token[0] = 0;
    session_save("");
    ui_add(root, login_page_new(message), NULL);
}
void app_set_user(json_object *u) {
    json_object_put(user);
    user = u;
}
static GtkWidget *who_label;
void app_logged_in(json_object *u) {
    clear_state();
    user = u;
    session_load(token, sizeof token);
    bool admin = !strcmp(jstr(user, "role"), "admin");
    GtkWidget *side = ui_box(true, 4), *space = ui_box(true, 0);
    gtk_widget_add_css_class(side, "side");
    gtk_widget_set_size_request(side, 190, -1);
    stack = gtk_stack_new();
    gtk_widget_set_hexpand(stack, true);
    gtk_widget_set_vexpand(space, true);
    for (int i = 0; i < npages; i++) {
        if (pages[i]->admin_only && !admin) continue; /* the service refuses it as well */
        GtkWidget *b = gtk_button_new(), *line = ui_box(false, 10);
        ui_add(line, gtk_image_new_from_icon_name(pages[i]->icon), ui_label(pages[i]->title, NULL), NULL);
        gtk_button_set_child(GTK_BUTTON(b), line);
        gtk_widget_add_css_class(b, "nav");
        g_signal_connect(b, "clicked", G_CALLBACK(nav_clicked), (gpointer)pages[i]);
        ui_add(side, b, NULL);
        nav_button[i] = b;
        gtk_stack_add_named(GTK_STACK(stack), pages[i]->build(), pages[i]->id);
    }
    char *who = g_strdup_printf("%s (%s)", jstr(user, "username"), jstr(user, "role"));
    footer = ui_label("", "section");
    who_label = ui_label(who, "dim small");
    g_free(who);
    ui_add(side, space, footer, who_label, ui_button("Log out", NULL, G_CALLBACK(do_logout), NULL), NULL);
    ui_add(root, side, stack, NULL);
    app_poll_now();
    for (int i = 0; i < npages; i++)
        if (nav_button[i]) {
            app_show_page(pages[i]->id);
            break;
        }
}

/* ------------------------------------------------------------ start-up */

static void start_service(void) {
    char exe[4096], *beside = NULL;
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
        exe[n] = 0;
        beside = g_build_filename(dirname(exe), "vaultmountd", NULL);
    }
    bool here = beside && g_file_test(beside, G_FILE_TEST_IS_EXECUTABLE);
    char *argv[] = {here ? beside : "vaultmountd", NULL};
    g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, (GSpawnChildSetupFunc)(void (*)(void))setsid, NULL,
                  NULL, NULL);
    g_free(beside);
}
static void check_session(json_object *r, gpointer tries);
static gboolean check_again(gpointer tries) {
    api_raw(req_new("me"), false, check_session, tries);
    return false;
}
static void check_session(json_object *r, gpointer p) {
    int tries = GPOINTER_TO_INT(p);
    json_object *u;
    if (!r && tries < 20) {
        if (!tries) start_service();
        g_timeout_add(250, check_again, GINT_TO_POINTER(tries + 1));
    } else if (!r) {
        ui_clear(root);
        ui_add(root, login_page_new("The background service could not be started. Run vaultmountd in a "
                                    "terminal to see why."), NULL);
    } else if (jbool(r, "ok", false) && json_object_object_get_ex(r, "user", &u))
        app_logged_in(json_object_get(u)); /* still logged in from last time */
    else app_show_login(NULL);
}

static void activate(GtkApplication *app, gpointer p) {
    if (win) {
        gtk_window_present(GTK_WINDOW(win));
        return;
    }
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, CSS);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    /* The colours above are for a light window. */
    g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", FALSE, NULL);
    serials = g_hash_table_new(NULL, NULL);
    win = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(win), "VaultMount");
    gtk_window_set_default_size(GTK_WINDOW(win), 1180, 760);
    GtkWidget *over = gtk_overlay_new();
    root = ui_box(false, 0);
    ui_add(root, ui_label("Loading…", "page dim"), NULL);
    gtk_overlay_set_child(GTK_OVERLAY(over), root);
    toast_label = ui_label("", "toast");
    gtk_label_set_wrap(GTK_LABEL(toast_label), true);
    gtk_widget_set_halign(toast_label, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(toast_label, GTK_ALIGN_END);
    gtk_widget_set_visible(toast_label, false);
    gtk_overlay_add_overlay(GTK_OVERLAY(over), toast_label);
    busy_spin = ui_box(false, 8);
    GtkWidget *spin = gtk_spinner_new();
    gtk_spinner_start(GTK_SPINNER(spin));
    ui_add(busy_spin, spin, ui_label("Loading…", "small"), NULL);
    gtk_widget_add_css_class(busy_spin, "card");
    gtk_widget_add_css_class(busy_spin, "pad");
    gtk_widget_set_halign(busy_spin, GTK_ALIGN_END);
    gtk_widget_set_valign(busy_spin, GTK_ALIGN_END);
    gtk_widget_set_can_target(busy_spin, false);
    gtk_widget_set_visible(busy_spin, false);
    gtk_overlay_add_overlay(GTK_OVERLAY(over), busy_spin);
    gtk_window_set_child(GTK_WINDOW(win), over);
    session_load(token, sizeof token);
    api_raw(req_new("me"), false, check_session, NULL);
    g_timeout_add_seconds(1, every_second, NULL);
    gtk_window_present(GTK_WINDOW(win));
}

int main(int argc, char **argv) {
    GtkApplication *app = gtk_application_new("org.vaultmount.VaultMount", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    return g_application_run(G_APPLICATION(app), argc, argv);
}
