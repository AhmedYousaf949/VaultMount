/* Log in and sign up. Shown whenever nobody is logged in. */
#include "ui.h"
#include <string.h>

static GtkWidget *user, *password, *name, *email, *repeat, *problem, *button, *switcher, *title;
static GtkWidget *extra[3];
static bool signing_up;

static void say(const char *text) {
    ui_set_text(problem, text);
    gtk_widget_set_visible(problem, *text);
}
static void done(json_object *r, gpointer p) {
    json_object *u;
    gtk_widget_set_sensitive(button, true);
    if (!r) say("The background service is not running. Start it with: vaultmountd");
    else if (!jbool(r, "ok", false)) say(jstr(r, "error"));
    else if (session_save(jstr(r, "token"))) say("The login could not be saved in your home folder.");
    else if (json_object_object_get_ex(r, "user", &u)) app_logged_in(json_object_get(u));
}
static const char *text(GtkWidget *w) { return gtk_editable_get_text(GTK_EDITABLE(w)); }
static void submit(GtkWidget *w, gpointer p) {
    if (!gtk_widget_get_sensitive(button)) return;
    if (signing_up && strcmp(text(password), text(repeat))) {
        say("The two passwords are not the same.");
        return;
    }
    say("");
    json_object *q = req_new(signing_up ? "register" : "login");
    jset_str(q, "username", text(user));
    jset_str(q, "password", text(password));
    if (signing_up) {
        jset_str(q, "full_name", text(name));
        jset_str(q, "email", text(email));
    }
    gtk_widget_set_sensitive(button, false);
    api_raw(q, false, done, NULL);
}
static void set_mode(bool up) {
    signing_up = up;
    for (int i = 0; i < 3; i++) gtk_widget_set_visible(extra[i], up);
    ui_set_text(title, up ? "Create an account" : "Log in");
    gtk_button_set_label(GTK_BUTTON(button), up ? "Create account" : "Log in");
    gtk_button_set_label(GTK_BUTTON(switcher), up ? "I already have an account" : "Create an account");
    say("");
}
static void toggle(GtkButton *b, gpointer p) { set_mode(!signing_up); }

static GtkWidget *field(const char *label, GtkWidget *w) {
    GtkWidget *b = ui_box(true, 4);
    ui_add(b, ui_label(label, "small"), w, NULL);
    gtk_accessible_update_property(GTK_ACCESSIBLE(w), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    g_signal_connect(w, "activate", G_CALLBACK(submit), NULL);
    return b;
}
static GtkWidget *secret(void) {
    GtkWidget *e = gtk_password_entry_new();
    gtk_password_entry_set_show_peek_icon(GTK_PASSWORD_ENTRY(e), true);
    return e;
}
GtkWidget *login_page_new(const char *message) {
    GtkWidget *card = ui_box(true, 12);
    gtk_widget_add_css_class(card, "card");
    gtk_widget_add_css_class(card, "form");
    gtk_widget_set_size_request(card, 380, -1);
    gtk_widget_set_halign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(card, GTK_ALIGN_CENTER);
    gtk_widget_set_hexpand(card, true);
    title = ui_label("", "title");
    problem = ui_label("", "problem");
    gtk_label_set_wrap(GTK_LABEL(problem), true);
    gtk_label_set_max_width_chars(GTK_LABEL(problem), 40);
    button = ui_button("", "primary", G_CALLBACK(submit), NULL);
    switcher = ui_button("", NULL, G_CALLBACK(toggle), NULL);
    ui_add(card, ui_label("VaultMount", "green section"), title, NULL);
    if (message) {
        GtkWidget *m = ui_label(message, "note");
        gtk_label_set_wrap(GTK_LABEL(m), true);
        gtk_label_set_max_width_chars(GTK_LABEL(m), 40);
        ui_add(card, m, NULL);
    }
    extra[0] = field("Full name", name = gtk_entry_new());
    extra[1] = field("Email", email = gtk_entry_new());
    GtkWidget *u = field("Username", user = gtk_entry_new()), *p = field("Password", password = secret());
    extra[2] = field("Repeat password", repeat = secret());
    ui_add(card, extra[0], extra[1], u, p, extra[2], problem, button, switcher, NULL);
    set_mode(false);
    return card;
}
