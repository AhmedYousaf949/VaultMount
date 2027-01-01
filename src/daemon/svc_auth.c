/* Accounts: sign up, log in, profile, roles. */
#include "service.h"
#include <ctype.h>
#include <sodium.h>
#include <stdio.h>
#include <string.h>

#define SESSION_DAYS 7
#define MAX_FAILS 5
#define WAIT_SECONDS 30

#define PROFILE "id,username,full_name,email,role,active,created_at"

static bool email_ok(const char *e) {
    const char *at = strchr(e, '@');
    if (!at || at == e || strchr(at + 1, '@') || strpbrk(e, " \t,;<>")) return false;
    const char *dot = strrchr(at, '.');
    return dot && dot > at + 1 && strlen(dot) >= 3;
}

static bool username_ok(const char *u) {
    for (; *u; u++)
        if (!isalnum((unsigned char)*u) && !strchr("._-", *u)) return false;
    return true;
}

static json_object *password_rule(const char *pw, const char *label) {
    if (!*pw) return fail("invalid", "%s is required.", label);
    if (strlen(pw) < 8) return fail("invalid", "%s must have at least 8 characters.", label);
    if (strlen(pw) > 256) return fail("invalid", "%s can have at most 256 characters.", label);
    return NULL;
}

static int hash_password(const char *pw, char out[crypto_pwhash_STRBYTES]) {
    return crypto_pwhash_str(out, pw, strlen(pw), crypto_pwhash_OPSLIMIT_INTERACTIVE,
                             crypto_pwhash_MEMLIMIT_INTERACTIVE);
}

static json_object *start_session(int64_t user) {
    unsigned char raw[32], h[32];
    char token[65], hash[65];
    randombytes_buf(raw, sizeof raw);
    sodium_bin2hex(token, sizeof token, raw, sizeof raw);
    crypto_generichash(h, sizeof h, (unsigned char *)token, strlen(token), NULL, 0);
    sodium_bin2hex(hash, sizeof hash, h, sizeof h);
    db_run("DELETE FROM sessions WHERE expires_at<?", "i", now_ns());
    if (db_run("INSERT INTO sessions VALUES(?,?,?,?)", "siii", hash, user, now_ns(),
               now_ns() + SESSION_DAYS * 86400 * NS))
        return fail("db", "The session could not be saved.");
    json_object *o = ok();
    jset_str(o, "token", token);
    json_object_object_add(o, "user", db_row("SELECT " PROFILE " FROM users WHERE id=?", "i", user));
    return o;
}

/* Shared by sign-up and "add user". Returns an error, or NULL and the new id. */
static json_object *create_user(Request *r, const char *role, int64_t *id) {
    char username[64], name[128], email[160], hash[crypto_pwhash_STRBYTES];
    json_object *e;
    if ((e = need_text(r, "full_name", "Full name", 2, 80, name, sizeof name))) return e;
    if ((e = need_text(r, "username", "Username", 3, 32, username, sizeof username))) return e;
    if (!username_ok(username))
        return fail("invalid", "Username can use letters, digits, dot, dash and underscore only.");
    if ((e = need_text(r, "email", "Email", 1, 120, email, sizeof email))) return e;
    if (!email_ok(email)) return fail("invalid", "Email must look like name@example.com.");
    if ((e = password_rule(jstr(r->in, "password"), "Password"))) return e;
    if (db_int("SELECT 1 FROM users WHERE username=?", "s", username))
        return fail("invalid", "That username is already taken.");
    if (db_int("SELECT 1 FROM users WHERE email=?", "s", email))
        return fail("invalid", "That email already has an account.");
    if (hash_password(jstr(r->in, "password"), hash)) return fail("memory", "Not enough memory.");
    /* The very first account becomes the administrator, in the same statement,
     * so two sign-ups at once cannot both get the role. */
    *id = db_insert("INSERT INTO users(username,full_name,email,role,pass_hash,created_at)"
                    " SELECT ?,?,?,CASE WHEN EXISTS(SELECT 1 FROM users) THEN ? ELSE 'admin' END,?,?",
                    "sssssi", username, name, email, role, hash, now_ns());
    return *id < 0 ? fail("db", "The account could not be saved.") : NULL;
}

static json_object *do_register(Request *r) {
    int64_t id;
    json_object *e = create_user(r, "owner", &id);
    return e ? e : start_session(id);
}

static json_object *do_login(Request *r) {
    char user[160];
    json_object *e;
    if ((e = need_text(r, "username", "Username", 1, 120, user, sizeof user))) return e;
    const char *pw = jstr(r->in, "password");
    if (!*pw) return fail("invalid", "Password is required.");
    json_object *u = db_row("SELECT id,pass_hash,active,failed,retry_at FROM users"
                            " WHERE username=?1 OR email=?1", "s", user);
    if (!u) {
        char dummy[crypto_pwhash_STRBYTES]; /* same delay as a real account */
        if (hash_password(pw, dummy)) return fail("memory", "Not enough memory.");
        return fail("password", "Wrong username or password.");
    }
    int64_t id = jint(u, "id", 0), wait = jint(u, "retry_at", 0) - now_ns();
    int64_t failed = jint(u, "failed", 0) + 1;
    bool active = jint(u, "active", 0);
    if (wait > 0) {
        json_object_put(u);
        return fail("wait", "Too many wrong passwords. Try again in %d seconds.", (int)(wait / NS) + 1);
    }
    bool good = !crypto_pwhash_str_verify(jstr(u, "pass_hash"), pw, strlen(pw));
    json_object_put(u);
    if (!good) {
        bool stop = failed >= MAX_FAILS;
        db_run("UPDATE users SET failed=?,retry_at=? WHERE id=?", "iii", stop ? I(0) : failed,
               stop ? now_ns() + WAIT_SECONDS * NS : I(0), id);
        return fail("password", "Wrong username or password.");
    }
    if (!active) return fail("forbidden", "This account is switched off. Ask an administrator.");
    db_run("UPDATE users SET failed=0,retry_at=0 WHERE id=?", "i", id);
    return start_session(id);
}

static json_object *do_logout(Request *r) {
    db_run("DELETE FROM sessions WHERE token_hash=?", "s", r->token_hash);
    return ok();
}

static json_object *do_me(Request *r) {
    json_object *o = ok();
    json_object_object_add(o, "user", db_row("SELECT " PROFILE " FROM users WHERE id=?", "i", r->user));
    return o;
}

static json_object *do_profile_update(Request *r) {
    char name[128], email[160];
    json_object *e;
    if ((e = need_text(r, "full_name", "Full name", 2, 80, name, sizeof name))) return e;
    if ((e = need_text(r, "email", "Email", 1, 120, email, sizeof email))) return e;
    if (!email_ok(email)) return fail("invalid", "Email must look like name@example.com.");
    if (db_int("SELECT 1 FROM users WHERE email=? AND id<>?", "si", email, r->user))
        return fail("invalid", "That email already has an account.");
    if (db_run("UPDATE users SET full_name=?,email=? WHERE id=?", "ssi", name, email, r->user))
        return fail("db", "The profile could not be saved.");
    return do_me(r);
}

static json_object *do_password_change(Request *r) {
    char hash[crypto_pwhash_STRBYTES];
    const char *old = jstr(r->in, "old_password"), *pw = jstr(r->in, "password");
    json_object *e = password_rule(pw, "New password");
    if (e) return e;
    json_object *u = db_row("SELECT pass_hash FROM users WHERE id=?", "i", r->user);
    bool good = u && !crypto_pwhash_str_verify(jstr(u, "pass_hash"), old, strlen(old));
    json_object_put(u);
    if (!good) return fail("password", "The current password is wrong.");
    if (hash_password(pw, hash)) return fail("memory", "Not enough memory.");
    if (db_run("UPDATE users SET pass_hash=? WHERE id=?", "si", hash, r->user))
        return fail("db", "The password could not be saved.");
    /* Any other open login of this account ends. */
    db_run("DELETE FROM sessions WHERE user_id=? AND token_hash<>?", "is", r->user, r->token_hash);
    return ok();
}

static json_object *do_users_list(Request *r) {
    json_object *o = ok();
    json_object_object_add(o, "users", db_rows(
        "SELECT " PROFILE ",(SELECT count(*) FROM vaults v WHERE v.owner_id=users.id"
        " AND v.deleted_at IS NULL) AS vaults FROM users"
        " WHERE (?1='' OR instr(lower(username||' '||full_name||' '||email),lower(?1)))"
        " AND (?2='' OR role=?2) AND (?3='' OR active=(?3='active')) ORDER BY username",
        "sss", jstr(r->in, "q"), jstr(r->in, "role"), jstr(r->in, "status")));
    return o;
}

static json_object *do_user_create(Request *r) {
    const char *role = jstr(r->in, "role");
    int64_t id;
    if (strcmp(role, "owner") && strcmp(role, "admin")) return fail("invalid", "Choose a role.");
    json_object *e = create_user(r, role, &id);
    return e ? e : ok();
}

static json_object *do_user_update(Request *r) {
    int64_t id = jint(r->in, "id", 0);
    const char *role = jstr(r->in, "role");
    bool active = jbool(r->in, "active", true);
    if (strcmp(role, "owner") && strcmp(role, "admin")) return fail("invalid", "Choose a role.");
    if (!db_int("SELECT 1 FROM users WHERE id=?", "i", id)) return fail("missing", "User not found.");
    if ((strcmp(role, "admin") || !active) &&
        !db_int("SELECT count(*) FROM users WHERE role='admin' AND active AND id<>?", "i", id))
        return fail("invalid", "At least one active administrator must remain.");
    if (db_run("UPDATE users SET role=?,active=? WHERE id=?", "sii", role, I(active), id))
        return fail("db", "The user could not be saved.");
    if (!active) db_run("DELETE FROM sessions WHERE user_id=?", "i", id);
    return ok();
}

static json_object *do_user_delete(Request *r) {
    int64_t id = jint(r->in, "id", 0);
    if (id == r->user) return fail("invalid", "You cannot delete your own account.");
    if (!db_int("SELECT 1 FROM users WHERE id=?", "i", id)) return fail("missing", "User not found.");
    if (db_int("SELECT 1 FROM vaults WHERE owner_id=?", "i", id))
        return fail("invalid", "This user owns vaults or has log history. Switch the account off instead.");
    if (db_run("DELETE FROM users WHERE id=?", "i", id))
        return fail("db", "The user could not be deleted.");
    return ok();
}

ON_LOAD auth_load(void) {
    command_add("register", PUBLIC, do_register);
    command_add("login", PUBLIC, do_login);
    command_add("logout", LOGGED_IN, do_logout);
    command_add("me", LOGGED_IN, do_me);
    command_add("profile_update", LOGGED_IN, do_profile_update);
    command_add("password_change", LOGGED_IN, do_password_change);
    command_add("users_list", ADMIN, do_users_list);
    command_add("user_create", ADMIN, do_user_create);
    command_add("user_update", ADMIN, do_user_update);
    command_add("user_delete", ADMIN, do_user_delete);
}
