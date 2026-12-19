#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/server/db/repository/entry_repo.h"
#include "../../src/server/db/repository/group_repo.h"
#include "../../src/server/db/repository/invite_repo.h"
#include "../../src/server/db/repository/request_repo.h"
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
    char name[65];
    char dir_path[256];
    long owner_id;
    long members[32];
    size_t member_count;
} mock_group_t;

typedef struct {
    long id;
    long group_id;
    long requester_id;
    char message[256];
    char status[16];
} mock_request_t;

typedef struct {
    long id;
    long group_id;
    long owner_id;
    long invitee_id;
    char status[16];
} mock_invite_t;

typedef struct {
    bool active;
    Entry e;
} mock_entry_t;

static mock_user_t g_users[64];
static size_t g_user_count = 0;
static long g_next_user_id = 1;

static mock_group_t g_groups[32];
static size_t g_group_count = 0;
static long g_next_group_id = 1;

static mock_request_t g_requests[64];
static size_t g_request_count = 0;
static long g_next_request_id = 1;

static mock_invite_t g_invites[64];
static size_t g_invite_count = 0;
static long g_next_invite_id = 1;

static mock_entry_t g_entries[256];
static size_t g_entry_count = 0;
static long g_next_entry_id = 1;

void mock_repo_reset(void)
{
    memset(g_users, 0, sizeof(g_users));
    g_user_count = 0;
    g_next_user_id = 1;
    memset(g_groups, 0, sizeof(g_groups));
    g_group_count = 0;
    g_next_group_id = 1;
    memset(g_requests, 0, sizeof(g_requests));
    g_request_count = 0;
    g_next_request_id = 1;
    memset(g_invites, 0, sizeof(g_invites));
    g_invite_count = 0;
    g_next_invite_id = 1;
    memset(g_entries, 0, sizeof(g_entries));
    g_entry_count = 0;
    g_next_entry_id = 1;
}

void mock_repo_set_group(long group_id, long owner_id, const long *member_ids, size_t count)
{
    if (g_group_count >= 32) {
        return;
    }
    mock_group_t *g = &g_groups[g_group_count++];
    g->id = group_id;
    snprintf(g->name, sizeof(g->name), "group_%ld", group_id);
    snprintf(g->dir_path, sizeof(g->dir_path), "root/%ld", group_id);
    g->owner_id = owner_id;
    g->member_count = count < 32 ? count : 32;
    for (size_t i = 0; i < g->member_count; ++i) {
        g->members[i] = member_ids[i];
    }
    if (group_id >= g_next_group_id) {
        g_next_group_id = group_id + 1;
    }
}

/* ==================== USER REPO ==================== */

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
    snprintf(u->created_at, sizeof(u->created_at), "2026-12-16T12:00:00Z");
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
                     "2026-12-16T12:01:00Z");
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

/* ==================== GROUP REPO ==================== */

static mock_group_t *find_mock_group(long group_id)
{
    for (size_t i = 0; i < g_group_count; ++i) {
        if (g_groups[i].id == group_id) {
            return &g_groups[i];
        }
    }
    return NULL;
}

static void add_member_to_mock_group(mock_group_t *g, long user_id)
{
    if (g == NULL || g->member_count >= 32) {
        return;
    }
    for (size_t i = 0; i < g->member_count; ++i) {
        if (g->members[i] == user_id) {
            return;
        }
    }
    g->members[g->member_count++] = user_id;
}

long create_group(PGconn *conn, const char *group_name, long owner_id)
{
    (void)conn;
    if (group_name == NULL || owner_id <= 0 || g_group_count >= 32) {
        return -1;
    }
    mock_group_t *g = &g_groups[g_group_count++];
    g->id = g_next_group_id++;
    snprintf(g->name, sizeof(g->name), "%s", group_name);
    snprintf(g->dir_path, sizeof(g->dir_path), "root/%ld", g->id);
    g->owner_id = owner_id;
    g->members[0] = owner_id;
    g->member_count = 1;
    return g->id;
}

void delete_group(PGconn *conn, long group_id, long owner_id)
{
    (void)conn;
    for (size_t i = 0; i < g_group_count; ++i) {
        if (g_groups[i].id == group_id && g_groups[i].owner_id == owner_id) {
            g_groups[i] = g_groups[--g_group_count];
            return;
        }
    }
}

int get_group_by_id(PGconn *conn, long group_id, Group *out_group, bool *found)
{
    (void)conn;
    *found = false;
    mock_group_t *g = find_mock_group(group_id);
    if (g == NULL) {
        return 0;
    }
    memset(out_group, 0, sizeof(*out_group));
    out_group->id = g->id;
    snprintf(out_group->name, sizeof(out_group->name), "%s", g->name);
    snprintf(out_group->dir_path, sizeof(out_group->dir_path), "%s", g->dir_path);
    out_group->owner_id = g->owner_id;
    *found = true;
    return 0;
}

int list_groups_of_user(PGconn *conn, long user_id, Group **out_groups, int *out_count)
{
    (void)conn;
    *out_groups = calloc(g_group_count + 1, sizeof(Group));
    int n = 0;
    for (size_t i = 0; i < g_group_count; ++i) {
        for (size_t j = 0; j < g_groups[i].member_count; ++j) {
            if (g_groups[i].members[j] == user_id) {
                (*out_groups)[n].id = g_groups[i].id;
                snprintf((*out_groups)[n].name, sizeof((*out_groups)[n].name), "%s", g_groups[i].name);
                snprintf((*out_groups)[n].dir_path, sizeof((*out_groups)[n].dir_path), "%s", g_groups[i].dir_path);
                (*out_groups)[n].owner_id = g_groups[i].owner_id;
                n++;
                break;
            }
        }
    }
    *out_count = n;
    return 0;
}

int list_all_groups(PGconn *conn, Group **out_groups, int *out_count)
{
    (void)conn;
    *out_groups = calloc(g_group_count + 1, sizeof(Group));
    for (size_t i = 0; i < g_group_count; ++i) {
        (*out_groups)[i].id = g_groups[i].id;
        snprintf((*out_groups)[i].name, sizeof((*out_groups)[i].name), "%s", g_groups[i].name);
        snprintf((*out_groups)[i].dir_path, sizeof((*out_groups)[i].dir_path), "%s", g_groups[i].dir_path);
        (*out_groups)[i].owner_id = g_groups[i].owner_id;
    }
    *out_count = (int)g_group_count;
    return 0;
}

int list_group_members(PGconn *conn, long group_id, User **out_members, int *out_count)
{
    (void)conn;
    *out_members = NULL;
    *out_count = 0;
    mock_group_t *g = find_mock_group(group_id);
    if (g == NULL || g->member_count == 0) {
        return 0;
    }
    *out_members = calloc(g->member_count, sizeof(User));
    for (size_t i = 0; i < g->member_count; ++i) {
        User u;
        bool found = false;
        get_user_by_id(NULL, g->members[i], &u, &found);
        (*out_members)[i].id = g->members[i];
        snprintf((*out_members)[i].name, sizeof((*out_members)[i].name), "%s", found ? u.name : "unknown");
        (*out_members)[i].is_owner = (g->members[i] == g->owner_id);
    }
    *out_count = (int)g->member_count;
    return 0;
}

int remove_member_from_group(PGconn *conn, long group_id, long user_id, bool *removed)
{
    (void)conn;
    *removed = false;
    mock_group_t *g = find_mock_group(group_id);
    if (g == NULL) {
        return 0;
    }
    for (size_t i = 0; i < g->member_count; ++i) {
        if (g->members[i] == user_id) {
            g->members[i] = g->members[--g->member_count];
            *removed = true;
            return 0;
        }
    }
    return 0;
}

int check_group_exists(PGconn *conn, long group_id, bool *exists)
{
    (void)conn;
    *exists = (find_mock_group(group_id) != NULL);
    return 0;
}

int check_group_member(PGconn *conn, long group_id, long user_id, bool *is_member)
{
    (void)conn;
    *is_member = false;
    mock_group_t *g = find_mock_group(group_id);
    if (g == NULL) {
        return 0;
    }
    for (size_t i = 0; i < g->member_count; ++i) {
        if (g->members[i] == user_id) {
            *is_member = true;
            return 0;
        }
    }
    return 0;
}

int check_group_owner(PGconn *conn, long group_id, long user_id, bool *is_owner)
{
    (void)conn;
    *is_owner = false;
    mock_group_t *g = find_mock_group(group_id);
    if (g != NULL) {
        *is_owner = (g->owner_id == user_id);
    }
    return 0;
}

/* ==================== REQUEST REPO ==================== */

int check_pending_request_exists(PGconn *conn, long group_id, long requester_id, bool *exists)
{
    (void)conn;
    *exists = false;
    for (size_t i = 0; i < g_request_count; ++i) {
        if (g_requests[i].group_id == group_id &&
            g_requests[i].requester_id == requester_id &&
            strcmp(g_requests[i].status, "PENDING") == 0) {
            *exists = true;
            return 0;
        }
    }
    return 0;
}

int create_join_request(PGconn *conn, long group_id, long requester_id, const char *message, long *out_request_id)
{
    (void)conn;
    if (g_request_count >= 64) {
        return -1;
    }
    mock_request_t *r = &g_requests[g_request_count++];
    r->id = g_next_request_id++;
    r->group_id = group_id;
    r->requester_id = requester_id;
    snprintf(r->message, sizeof(r->message), "%s", message ? message : "");
    snprintf(r->status, sizeof(r->status), "PENDING");
    if (out_request_id != NULL) {
        *out_request_id = r->id;
    }
    return 0;
}

int list_pending_requests(PGconn *conn, long group_id, Request **out_requests, int *out_count)
{
    (void)conn;
    *out_requests = calloc(g_request_count + 1, sizeof(Request));
    int n = 0;
    for (size_t i = 0; i < g_request_count; ++i) {
        if (g_requests[i].group_id == group_id && strcmp(g_requests[i].status, "PENDING") == 0) {
            User u;
            bool found = false;
            get_user_by_id(NULL, g_requests[i].requester_id, &u, &found);
            (*out_requests)[n].id = g_requests[i].id;
            (*out_requests)[n].group_id = g_requests[i].group_id;
            (*out_requests)[n].requester_id = g_requests[i].requester_id;
            snprintf((*out_requests)[n].requester_name, sizeof((*out_requests)[n].requester_name),
                     "%s", found ? u.name : "unknown");
            snprintf((*out_requests)[n].status, sizeof((*out_requests)[n].status), "PENDING");
            snprintf((*out_requests)[n].created_at, sizeof((*out_requests)[n].created_at), "2026-12-16");
            n++;
        }
    }
    *out_count = n;
    return 0;
}

int process_join_request(PGconn *conn, long group_id, long requester_id, const char *action, bool *found)
{
    (void)conn;
    *found = false;
    for (size_t i = 0; i < g_request_count; ++i) {
        if (g_requests[i].group_id == group_id &&
            g_requests[i].requester_id == requester_id &&
            strcmp(g_requests[i].status, "PENDING") == 0) {
            snprintf(g_requests[i].status, sizeof(g_requests[i].status), "%s", action);
            if (strcmp(action, "ACCEPTED") == 0) {
                add_member_to_mock_group(find_mock_group(group_id), requester_id);
            }
            *found = true;
            return 0;
        }
    }
    return 0;
}

/* ==================== INVITE REPO ==================== */

int check_pending_invite_exists(PGconn *conn, long group_id, long invitee_id, bool *exists)
{
    (void)conn;
    *exists = false;
    for (size_t i = 0; i < g_invite_count; ++i) {
        if (g_invites[i].group_id == group_id &&
            g_invites[i].invitee_id == invitee_id &&
            strcmp(g_invites[i].status, "PENDING") == 0) {
            *exists = true;
            return 0;
        }
    }
    return 0;
}

int create_group_invite(PGconn *conn, long group_id, long owner_id, long invitee_id, long *out_invite_id)
{
    (void)conn;
    if (g_invite_count >= 64) {
        return -1;
    }
    mock_invite_t *inv = &g_invites[g_invite_count++];
    inv->id = g_next_invite_id++;
    inv->group_id = group_id;
    inv->owner_id = owner_id;
    inv->invitee_id = invitee_id;
    snprintf(inv->status, sizeof(inv->status), "PENDING");
    if (out_invite_id != NULL) {
        *out_invite_id = inv->id;
    }
    return 0;
}

int list_pending_invites(PGconn *conn, long invitee_id, Invite **out_invites, int *out_count)
{
    (void)conn;
    *out_invites = calloc(g_invite_count + 1, sizeof(Invite));
    int n = 0;
    for (size_t i = 0; i < g_invite_count; ++i) {
        if (g_invites[i].invitee_id == invitee_id && strcmp(g_invites[i].status, "PENDING") == 0) {
            mock_group_t *g = find_mock_group(g_invites[i].group_id);
            User o;
            bool ofound = false;
            get_user_by_id(NULL, g_invites[i].owner_id, &o, &ofound);
            (*out_invites)[n].id = g_invites[i].id;
            (*out_invites)[n].group_id = g_invites[i].group_id;
            snprintf((*out_invites)[n].group_name, sizeof((*out_invites)[n].group_name),
                     "%s", g ? g->name : "unknown");
            (*out_invites)[n].owner_id = g_invites[i].owner_id;
            snprintf((*out_invites)[n].owner_name, sizeof((*out_invites)[n].owner_name),
                     "%s", ofound ? o.name : "unknown");
            (*out_invites)[n].invitee_id = invitee_id;
            snprintf((*out_invites)[n].status, sizeof((*out_invites)[n].status), "PENDING");
            snprintf((*out_invites)[n].created_at, sizeof((*out_invites)[n].created_at), "2026-12-16");
            n++;
        }
    }
    *out_count = n;
    return 0;
}

int process_group_invite(PGconn *conn, long group_id, long invitee_id, const char *action, bool *found)
{
    (void)conn;
    *found = false;
    for (size_t i = 0; i < g_invite_count; ++i) {
        if (g_invites[i].group_id == group_id &&
            g_invites[i].invitee_id == invitee_id &&
            strcmp(g_invites[i].status, "PENDING") == 0) {
            snprintf(g_invites[i].status, sizeof(g_invites[i].status), "%s", action);
            if (strcmp(action, "ACCEPTED") == 0) {
                add_member_to_mock_group(find_mock_group(group_id), invitee_id);
            }
            *found = true;
            return 0;
        }
    }
    return 0;
}

/* ==================== ENTRY REPO ==================== */

static mock_entry_t *find_mock_entry(long entry_id, long group_id)
{
    for (size_t i = 0; i < g_entry_count; ++i) {
        if (g_entries[i].active && g_entries[i].e.id == entry_id && g_entries[i].e.group_id == group_id) {
            return &g_entries[i];
        }
    }
    return NULL;
}

void get_entries_by_parent(PGconn *conn, long group_id, const char *parent_id, Entry **entries, int *count)
{
    (void)conn;
    long pid = (parent_id != NULL) ? atol(parent_id) : 0;
    *entries = calloc(g_entry_count + 1, sizeof(Entry));
    int n = 0;
    for (size_t i = 0; i < g_entry_count; ++i) {
        if (g_entries[i].active &&
            g_entries[i].e.group_id == group_id &&
            g_entries[i].e.parent_id == pid) {
            (*entries)[n++] = g_entries[i].e;
        }
    }
    *count = n;
}

void insert_entry(PGconn *conn, const char *name, const char *type, const char *parent_id, long uploader_id, long group_id, Entry **entry)
{
    (void)conn;
    *entry = NULL;
    if (g_entry_count >= 256) {
        return;
    }
    long pid = (parent_id != NULL) ? atol(parent_id) : 0;
    char base[1025];
    if (pid == 0) {
        snprintf(base, sizeof(base), "root/%ld", group_id);
    } else {
        mock_entry_t *p = find_mock_entry(pid, group_id);
        if (p == NULL || strcmp(p->e.type, "DIRECTORY") != 0) {
            return;
        }
        snprintf(base, sizeof(base), "%s", p->e.path);
    }

    mock_entry_t *slot = &g_entries[g_entry_count++];
    memset(slot, 0, sizeof(*slot));
    slot->active = true;
    slot->e.id = g_next_entry_id++;
    snprintf(slot->e.name, sizeof(slot->e.name), "%s", name);
    snprintf(slot->e.type, sizeof(slot->e.type), "%s", type);
    snprintf(slot->e.path, sizeof(slot->e.path), "%.768s/%.255s", base, name);
    slot->e.uploader_id = uploader_id;
    slot->e.group_id = group_id;
    slot->e.parent_id = pid;
    snprintf(slot->e.uploaded_at, sizeof(slot->e.uploaded_at), "2026-12-16");

    *entry = malloc(sizeof(Entry));
    **entry = slot->e;
}

static void cascade_delete_mock(long parent_id, long group_id)
{
    for (size_t i = 0; i < g_entry_count; ++i) {
        if (g_entries[i].active && g_entries[i].e.group_id == group_id && g_entries[i].e.parent_id == parent_id) {
            g_entries[i].active = false;
            if (strcmp(g_entries[i].e.type, "DIRECTORY") == 0) {
                cascade_delete_mock(g_entries[i].e.id, group_id);
            }
        }
    }
}

void delete_entry(PGconn *conn, long entry_id, long group_id, Entry **deleted_entry)
{
    (void)conn;
    *deleted_entry = NULL;
    mock_entry_t *m = find_mock_entry(entry_id, group_id);
    if (m == NULL) {
        return;
    }
    *deleted_entry = malloc(sizeof(Entry));
    **deleted_entry = m->e;
    m->active = false;
    if (strcmp(m->e.type, "DIRECTORY") == 0) {
        cascade_delete_mock(entry_id, group_id);
    }
}

int get_entry_by_id(PGconn *conn, long entry_id, long group_id, Entry *out_entry, bool *found)
{
    (void)conn;
    *found = false;
    mock_entry_t *m = find_mock_entry(entry_id, group_id);
    if (m != NULL) {
        *out_entry = m->e;
        *found = true;
    }
    return 0;
}

int check_name_exists_in_parent(PGconn *conn, long group_id, long parent_id, const char *name, bool *exists)
{
    (void)conn;
    *exists = false;
    for (size_t i = 0; i < g_entry_count; ++i) {
        if (g_entries[i].active &&
            g_entries[i].e.group_id == group_id &&
            g_entries[i].e.parent_id == parent_id &&
            strcmp(g_entries[i].e.name, name) == 0) {
            *exists = true;
            return 0;
        }
    }
    return 0;
}

static void update_descendants_mock(long group_id, const char *new_path, const char *old_path)
{
    size_t old_len = strlen(old_path);
    for (size_t i = 0; i < g_entry_count; ++i) {
        if (g_entries[i].active && g_entries[i].e.group_id == group_id) {
            if (strncmp(g_entries[i].e.path, old_path, old_len) == 0 &&
                g_entries[i].e.path[old_len] == '/') {
                char updated[1025];
                snprintf(updated, sizeof(updated), "%s%s", new_path, g_entries[i].e.path + old_len);
                snprintf(g_entries[i].e.path, sizeof(g_entries[i].e.path), "%s", updated);
            }
        }
    }
}

int rename_entry_with_descendants(PGconn *conn, long entry_id, long group_id,
                                  const char *new_name, const char *new_path, const char *old_path, bool is_dir)
{
    (void)conn;
    mock_entry_t *m = find_mock_entry(entry_id, group_id);
    if (m == NULL) {
        return -1;
    }
    snprintf(m->e.name, sizeof(m->e.name), "%s", new_name);
    snprintf(m->e.path, sizeof(m->e.path), "%s", new_path);
    if (is_dir) {
        update_descendants_mock(group_id, new_path, old_path);
    }
    return 0;
}

int move_entry_with_descendants(PGconn *conn, long entry_id, long group_id, long new_parent_id,
                                const char *new_path, const char *old_path, bool is_dir)
{
    (void)conn;
    mock_entry_t *m = find_mock_entry(entry_id, group_id);
    if (m == NULL) {
        return -1;
    }
    m->e.parent_id = new_parent_id;
    snprintf(m->e.path, sizeof(m->e.path), "%s", new_path);
    if (is_dir) {
        update_descendants_mock(group_id, new_path, old_path);
    }
    return 0;
}

static int copy_mock_subtree(long src_id, long group_id, long dest_parent_id, long uploader_id, Entry *out_root)
{
    mock_entry_t *src_slot = find_mock_entry(src_id, group_id);
    if (src_slot == NULL) {
        return -1;
    }
    Entry src_copy = src_slot->e;

    char pid_buf[32];
    const char *pid_param = NULL;
    if (dest_parent_id > 0) {
        snprintf(pid_buf, sizeof(pid_buf), "%ld", dest_parent_id);
        pid_param = pid_buf;
    }
    Entry *created = NULL;
    insert_entry(NULL, src_copy.name, src_copy.type, pid_param, uploader_id, group_id, &created);
    if (created == NULL) {
        return -1;
    }
    if (out_root != NULL) {
        *out_root = *created;
    }
    long new_id = created->id;
    free(created);

    if (strcmp(src_copy.type, "DIRECTORY") == 0) {
        size_t snapshot_count = g_entry_count;
        for (size_t i = 0; i < snapshot_count; ++i) {
            if (g_entries[i].active &&
                g_entries[i].e.group_id == group_id &&
                g_entries[i].e.parent_id == src_id) {
                if (copy_mock_subtree(g_entries[i].e.id, group_id, new_id, uploader_id, NULL) != 0) {
                    return -1;
                }
            }
        }
    }
    return 0;
}

int copy_entry_tree(PGconn *conn, long src_entry_id, long group_id, long dest_parent_id, long uploader_id, Entry *out_new_root)
{
    (void)conn;
    return copy_mock_subtree(src_entry_id, group_id, dest_parent_id, uploader_id, out_new_root);
}

int check_entry_is_descendant(PGconn *conn, long group_id, long candidate_id, long ancestor_id, bool *is_desc)
{
    (void)conn;
    *is_desc = false;
    if (candidate_id <= 0) {
        return 0;
    }
    if (candidate_id == ancestor_id) {
        *is_desc = true;
        return 0;
    }
    long cur = candidate_id;
    for (int d = 0; d < 256 && cur > 0; ++d) {
        mock_entry_t *m = find_mock_entry(cur, group_id);
        if (m == NULL) {
            return 0;
        }
        if (m->e.parent_id == ancestor_id) {
            *is_desc = true;
            return 0;
        }
        cur = m->e.parent_id;
    }
    return 0;
}
