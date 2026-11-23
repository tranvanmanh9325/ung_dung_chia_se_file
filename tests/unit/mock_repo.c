#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../../src/server/db/repository/group_repo.h"
#include "../../src/server/db/repository/user_repo.h"

typedef struct {
    long id;
    char name[65];
    char password[128];
    char created_at[65];
    char last_login_at[65];
} mock_user_t;

typedef struct {
    long id;
    long owner_id;
    long members[32];
    size_t member_count;
} mock_group_t;

static mock_user_t g_users[64];
static size_t g_user_count = 0;
static long g_next_user_id = 1;

static mock_group_t g_groups[16];
static size_t g_group_count = 0;

void mock_repo_reset(void)
{
    memset(g_users, 0, sizeof(g_users));
    g_user_count = 0;
    g_next_user_id = 1;
    memset(g_groups, 0, sizeof(g_groups));
    g_group_count = 0;
}

void mock_repo_set_group(long group_id, long owner_id, const long *member_ids, size_t count)
{
    if (g_group_count >= 16) {
        return;
    }
    mock_group_t *g = &g_groups[g_group_count++];
    g->id = group_id;
    g->owner_id = owner_id;
    g->member_count = count < 32 ? count : 32;
    for (size_t i = 0; i < g->member_count; ++i) {
        g->members[i] = member_ids[i];
    }
}

int user_repo_init(void)
{
    return 0;
}

int check_username_exist(PGconn *conn, const char *name, bool *res)
{
    (void)conn;
    if (name == NULL || res == NULL) {
        return -1;
    }
    *res = false;
    for (size_t i = 0; i < g_user_count; ++i) {
        if (strcmp(g_users[i].name, name) == 0) {
            *res = true;
            break;
        }
    }
    return 0;
}

int register_account(PGconn *conn, const char *name, const char *password_plain, User *user)
{
    (void)conn;
    if (name == NULL || password_plain == NULL || g_user_count >= 64) {
        return -1;
    }
    for (size_t i = 0; i < g_user_count; ++i) {
        if (strcmp(g_users[i].name, name) == 0) {
            return -1;
        }
    }

    mock_user_t *u = &g_users[g_user_count++];
    u->id = g_next_user_id++;
    snprintf(u->name, sizeof(u->name), "%s", name);
    snprintf(u->password, sizeof(u->password), "%s", password_plain);
    snprintf(u->created_at, sizeof(u->created_at), "2026-11-23T12:00:00Z");
    u->last_login_at[0] = '\0';

    if (user != NULL) {
        memset(user, 0, sizeof(*user));
        user->id = u->id;
        snprintf(user->name, sizeof(user->name), "%s", u->name);
        snprintf(user->created_at, sizeof(user->created_at), "%s", u->created_at);
    }
    return 0;
}

int check_credentials(PGconn *conn,
                      const char *name,
                      const char *password_plain,
                      bool *check,
                      User *out_user)
{
    (void)conn;
    if (name == NULL || password_plain == NULL || check == NULL) {
        return -1;
    }
    *check = false;

    for (size_t i = 0; i < g_user_count; ++i) {
        if (strcmp(g_users[i].name, name) == 0 &&
            strcmp(g_users[i].password, password_plain) == 0) {
            snprintf(g_users[i].last_login_at, sizeof(g_users[i].last_login_at),
                     "2026-11-23T12:01:00Z");
            *check = true;
            if (out_user != NULL) {
                memset(out_user, 0, sizeof(*out_user));
                out_user->id = g_users[i].id;
                snprintf(out_user->name, sizeof(out_user->name), "%s", g_users[i].name);
                snprintf(out_user->created_at, sizeof(out_user->created_at), "%s", g_users[i].created_at);
                snprintf(out_user->last_login_at, sizeof(out_user->last_login_at), "%s", g_users[i].last_login_at);
            }
            return 0;
        }
    }
    return 0;
}

int get_user_by_id(PGconn *conn, long user_id, User *out_user, bool *found)
{
    (void)conn;
    if (out_user == NULL || found == NULL) {
        return -1;
    }
    *found = false;
    for (size_t i = 0; i < g_user_count; ++i) {
        if (g_users[i].id == user_id) {
            memset(out_user, 0, sizeof(*out_user));
            out_user->id = g_users[i].id;
            snprintf(out_user->name, sizeof(out_user->name), "%s", g_users[i].name);
            snprintf(out_user->created_at, sizeof(out_user->created_at), "%s", g_users[i].created_at);
            snprintf(out_user->last_login_at, sizeof(out_user->last_login_at), "%s", g_users[i].last_login_at);
            *found = true;
            return 0;
        }
    }
    return 0;
}

int update_user_password(PGconn *conn,
                         long user_id,
                         const char *old_password_plain,
                         const char *new_password_plain,
                         bool *old_matched)
{
    (void)conn;
    if (old_password_plain == NULL || new_password_plain == NULL || old_matched == NULL) {
        return -1;
    }
    *old_matched = false;
    for (size_t i = 0; i < g_user_count; ++i) {
        if (g_users[i].id == user_id) {
            if (strcmp(g_users[i].password, old_password_plain) != 0) {
                return 0;
            }
            snprintf(g_users[i].password, sizeof(g_users[i].password), "%s", new_password_plain);
            *old_matched = true;
            return 0;
        }
    }
    return -1;
}

int check_group_exists(PGconn *conn, long group_id, bool *exists)
{
    (void)conn;
    if (exists == NULL) {
        return -1;
    }
    *exists = false;
    for (size_t i = 0; i < g_group_count; ++i) {
        if (g_groups[i].id == group_id) {
            *exists = true;
            return 0;
        }
    }
    return 0;
}

int check_group_member(PGconn *conn, long group_id, long user_id, bool *is_member)
{
    (void)conn;
    if (is_member == NULL) {
        return -1;
    }
    *is_member = false;
    for (size_t i = 0; i < g_group_count; ++i) {
        if (g_groups[i].id == group_id) {
            for (size_t j = 0; j < g_groups[i].member_count; ++j) {
                if (g_groups[i].members[j] == user_id) {
                    *is_member = true;
                    return 0;
                }
            }
            return 0;
        }
    }
    return 0;
}

int check_group_owner(PGconn *conn, long group_id, long user_id, bool *is_owner)
{
    (void)conn;
    if (is_owner == NULL) {
        return -1;
    }
    *is_owner = false;
    for (size_t i = 0; i < g_group_count; ++i) {
        if (g_groups[i].id == group_id) {
            *is_owner = (g_groups[i].owner_id == user_id);
            return 0;
        }
    }
    return 0;
}
