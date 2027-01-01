/* User management. Administrators only: the page is not built for owners, and
 * the service refuses its commands from them as well. */
#include "ui.h"
#include <string.h>

static GtkWidget *search, *f_role, *f_status;
static Table *table;
static const char *ROLES[] = {"Owner", "owner", "Administrator", "admin", NULL};
static void loaded(json_object *r, gpointer p);

static void refresh(void) {
    json_object *q = req_new("users_list");
    jset_str(q, "q", gtk_editable_get_text(GTK_EDITABLE(search)));
    jset_str(q, "role", drop_value(f_role));
    jset_str(q, "status", drop_value(f_status));
    api_load(q, loaded, NULL);
}
static void after(json_object *r, gpointer p) { refresh(); }
static void add(GtkButton *b, gpointer p) {
    Form *f = form_new("Add user", "user_create", "Add user", "User added.", refresh);
    form_text(f, "full_name", "Full name", NULL, NULL);
    form_text(f, "username", "Username", NULL, NULL);
    form_text(f, "email", "Email", NULL, NULL);
    form_choice(f, "role", "Role", ROLES, "owner");
    form_secret(f, "password", "Password (at least 8 characters)");
    form_secret(f, "repeat", "Repeat password");
    form_show(f);
}
static void edit(GtkButton *b, json_object *u) {
    char *t = g_strdup_printf("Edit %s", jstr(u, "username"));
    Form *f = form_new(t, "user_update", "Save", "User saved.", refresh);
    g_free(t);
    form_hidden(f, "id", jint(u, "id", 0));
    form_choice(f, "role", "Role", ROLES, jstr(u, "role"));
    form_toggle(f, "active", "Account is switched on", jint(u, "active", 1));
    form_show(f);
}
static void delete_yes(gpointer p) {
    json_object *q = req_new("user_delete");
    jset_int(q, "id", GPOINTER_TO_INT(p));
    api_do(q, "User deleted.", after, NULL);
}
static void delete_user(GtkButton *b, json_object *u) {
    char *t = g_strdup_printf("Delete the user “%s”?", jstr(u, "username"));
    confirm(t, "This cannot be undone. A user who owns vaults can only be switched off.", "Delete user", delete_yes,
            GINT_TO_POINTER((int)jint(u, "id", 0)));
    g_free(t);
}
static void loaded(json_object *r, gpointer p) {
    json_object *l;
    if (!r || !json_object_object_get_ex(r, "users", &l)) return;
    table_clear(table);
    for (size_t i = 0; i < json_object_array_length(l); i++) {
        json_object *o = json_object_array_get_idx(l, i);
        GtkWidget *row = table_row(table, o), *acts = ui_box(false, 6);
        bool admin = !strcmp(jstr(o, "role"), "admin");
        char *n = g_strdup_printf("%d", (int)jint(o, "vaults", 0));
        table_text(table, row, jstr(o, "username"), "section");
        table_text(table, row, jstr(o, "full_name"), NULL);
        table_text(table, row, jstr(o, "email"), "dim");
        table_cell(table, row, ui_badge(admin ? "Admin" : "Owner", admin ? "b-amber" : "b-grey"));
        table_text(table, row, n, NULL);
        table_cell(table, row, ui_badge(jint(o, "active", 0) ? "On" : "Off", jint(o, "active", 0) ? "b-green" : "b-red"));
        ui_add(acts, item_button("Edit", NULL, o, edit), item_button("Delete", "danger", o, delete_user), NULL);
        table_cell(table, row, acts);
        g_free(n);
    }
    table_done(table, *gtk_editable_get_text(GTK_EDITABLE(search)) || *drop_value(f_role) || *drop_value(f_status));
}
static void changed(void) {
    if (table) refresh();
}
static GtkWidget *build(void) {
    static const char *ANY[] = {"All roles", "", "Owners", "owner", "Administrators", "admin", NULL};
    static const char *STATUS[] = {"On and off", "", "On", "active", "Off", "off", NULL};
    static const char *COLS[] = {"Username", "Full name", "Email", "Role", "Vaults", "Account", "", NULL};
    GtkWidget *body, *page = ui_page(&body), *top = ui_box(false, 8), *filters = ui_box(false, 8);
    table = NULL;
    ui_add(top, ui_heading("Users", "Add accounts, set roles and switch accounts on or off."),
           ui_button("Add user", "primary", G_CALLBACK(add), NULL), NULL);
    search = search_new("Search name or email", G_CALLBACK(changed));
    f_role = drop_new(ANY, G_CALLBACK(changed), NULL);
    f_status = drop_new(STATUS, G_CALLBACK(changed), NULL);
    ui_add(filters, search, f_role, f_status, NULL);
    table = table_new(COLS, 2, "No users.");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(table->list), GTK_SELECTION_NONE);
    ui_add(body, top, filters, table->root, NULL);
    return page;
}
static const Page page = {"users", "Users", "system-users-symbolic", 70, true, build, refresh, NULL};
ON_LOAD load(void) { page_add(&page); }
