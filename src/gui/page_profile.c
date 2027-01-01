/* The user's own profile. */
#include "ui.h"
#include <string.h>
#include <time.h>

static GtkWidget *facts;

static void draw(void) {
    json_object *u = app_user();
    ui_clear(facts);
    if (!u) return;
    char since[40];
    time_t t = jint(u, "created_at", 0) / NS;
    strftime(since, sizeof since, "%d %B %Y", localtime(&t));
    const char *rows[][2] = {{"Full name", jstr(u, "full_name")}, {"Username", jstr(u, "username")},
                             {"Email", jstr(u, "email")}, {"Role", jstr(u, "role")}, {"Member since", since}};
    for (int i = 0; i < 5; i++) {
        GtkWidget *l = ui_box(false, 10), *k = ui_label(rows[i][0], "dim");
        gtk_widget_set_size_request(k, 130, -1);
        ui_add(l, k, ui_label(rows[i][1], NULL), NULL);
        ui_add(facts, l, NULL);
    }
    ui_add(facts, ui_label(strcmp(jstr(u, "role"), "admin")
                               ? "Owners see and change only their own vaults, files, rules and log."
                               : "Administrators manage users and see every vault's log. They cannot open other people's files.",
                           "dim small"), NULL);
}
static void loaded(json_object *r, gpointer p) {
    json_object *u;
    if (r && json_object_object_get_ex(r, "user", &u)) app_set_user(json_object_get(u));
    draw();
}
static void refresh(void) { api_load(req_new("me"), loaded, NULL); }

static void edit(GtkButton *b, gpointer p) {
    Form *f = form_new("Edit profile", "profile_update", "Save", "Profile saved.", refresh);
    form_text(f, "full_name", "Full name", jstr(app_user(), "full_name"), NULL);
    form_text(f, "email", "Email", jstr(app_user(), "email"), NULL);
    form_show(f);
}
static void password(GtkButton *b, gpointer p) {
    Form *f = form_new("Change login password", "password_change", "Change password", "Password changed.", NULL);
    form_secret(f, "old_password", "Current password");
    form_secret(f, "password", "New password (at least 8 characters)");
    form_secret(f, "repeat", "Repeat new password");
    form_note(f, "This is the password of your account. Each vault has its own.", "dim small");
    form_show(f);
}
static GtkWidget *build(void) {
    GtkWidget *body, *page = ui_page(&body), *line = ui_box(false, 8);
    facts = ui_box(true, 10);
    gtk_widget_add_css_class(facts, "card");
    gtk_widget_add_css_class(facts, "pad");
    ui_add(line, ui_button("Edit profile", "primary", G_CALLBACK(edit), NULL),
           ui_button("Change password", NULL, G_CALLBACK(password), NULL), NULL);
    ui_add(body, ui_heading("Profile", "Your account in VaultMount."), facts, line, NULL);
    draw();
    return page;
}
static const Page page = {"profile", "Profile", "avatar-default-symbolic", 60, false, build, refresh, NULL};
ON_LOAD load(void) { page_add(&page); }
