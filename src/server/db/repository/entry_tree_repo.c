#include "entry_tree_repo.h"
#include <limits.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIELDS "id,name,type,path,uploader_id,group_id,parent_id,uploaded_at"

static int query(PGconn *conn, const char *sql, int n, const char **params, PGresult **out)
{
    if (!conn) return ENTRY_ERROR;
    PGresult *res = PQexecParams(conn, sql, n, NULL, params, NULL, NULL, 0);
    ExecStatusType status = PQresultStatus(res);
    if (status == PGRES_TUPLES_OK || status == PGRES_COMMAND_OK) {
        *out = res;
        return 0;
    }
    const char *state = PQresultErrorField(res, PG_DIAG_SQLSTATE);
    int rc = state && strcmp(state, "23505") == 0 ? ENTRY_UNIQUE : ENTRY_ERROR;
    PQclear(res);
    return rc;
}

static void unpack(PGresult *r, int row, Entry *e)
{
    e->id = atol(PQgetvalue(r, row, 0));
    snprintf(e->name, sizeof(e->name), "%s", PQgetvalue(r, row, 1));
    snprintf(e->type, sizeof(e->type), "%s", PQgetvalue(r, row, 2));
    snprintf(e->path, sizeof(e->path), "%s", PQgetvalue(r, row, 3));
    e->uploader_id = atol(PQgetvalue(r, row, 4));
    e->group_id = atol(PQgetvalue(r, row, 5));
    e->parent_id = atol(PQgetvalue(r, row, 6));
    snprintf(e->uploaded_at, sizeof(e->uploaded_at), "%s", PQgetvalue(r, row, 7));
}

static int one(PGconn *conn, const char *sql, int n, const char **params, Entry *out)
{
    PGresult *r;
    int rc = query(conn, sql, n, params, &r);
    if (rc != 0) return rc;
    if (PQntuples(r) == 0) rc = ENTRY_MISSING;
    else if (out) unpack(r, 0, out);
    PQclear(r);
    return rc;
}

static int many(PGconn *conn, const char *sql, const char **params, Entry **list, int *count)
{
    *list = NULL;
    *count = 0;
    PGresult *r;
    int rc = query(conn, sql, 2, params, &r);
    if (rc != 0) return rc;
    int n = PQntuples(r);
    if (n > 0) {
        *list = calloc((size_t)n, sizeof(**list));
        if (!*list) rc = ENTRY_ERROR;
        else {
            *count = n;
            for (int i = 0; i < n; ++i) unpack(r, i, &(*list)[i]);
        }
    }
    PQclear(r);
    return rc;
}

int entry_get(PGconn *conn, long id, Entry *out)
{
    char key[32];
    snprintf(key, sizeof(key), "%ld", id);
    const char *p[] = {key};
    return one(conn, "SELECT " FIELDS " FROM entries WHERE id=$1", 1, p, out);
}

int entry_name_taken(PGconn *conn, long group, long parent, const char *name, bool *taken)
{
    char g[32], par[32];
    snprintf(g, sizeof(g), "%ld", group);
    snprintf(par, sizeof(par), "%ld", parent);
    const char *p[] = {g, par, name};
    PGresult *r;
    int rc = query(conn, "SELECT 1 FROM entries WHERE group_id=$1 "
                        "AND COALESCE(parent_id,0)=$2 AND name=$3", 3, p, &r);
    *taken = false;
    if (rc != 0) return rc;
    *taken = PQntuples(r) > 0;
    PQclear(r);
    return 0;
}

int entry_create(PGconn *conn, long group, long parent, const char *name,
                 const char *type, long uploader, Entry *out)
{
    char g[32], par[32], u[32];
    snprintf(g, sizeof(g), "%ld", group);
    snprintf(par, sizeof(par), "%ld", parent);
    snprintf(u, sizeof(u), "%ld", uploader);
    const char *p[] = {g, parent ? par : NULL, name, type, u};
    return one(conn, "INSERT INTO entries(name,type,path,uploader_id,group_id,parent_id) "
                    "SELECT $3::text,$4::text,COALESCE(parent.path,g.dir_path)||'/'||$3,"
                    "$5::bigint,g.id,$2::bigint FROM groups g LEFT JOIN entries parent "
                    "ON parent.id=$2 AND parent.group_id=g.id AND parent.type='DIRECTORY' "
                    "WHERE g.id=$1 AND ($2 IS NULL OR parent.id IS NOT NULL) RETURNING " FIELDS,
               5, p, out);
}

int entry_rename(PGconn *conn, long id, long group, const char *name, const char *path)
{
    char key[32], g[32];
    snprintf(key, sizeof(key), "%ld", id);
    snprintf(g, sizeof(g), "%ld", group);
    const char *p[] = {key, g, name, path};
    return one(conn, "UPDATE entries SET name=$3,path=$4 WHERE id=$1 AND group_id=$2 RETURNING id", 4, p, NULL);
}

int entry_move(PGconn *conn, long id, long group, long parent, const char *path)
{
    char key[32], g[32], par[32];
    snprintf(key, sizeof(key), "%ld", id);
    snprintf(g, sizeof(g), "%ld", group);
    snprintf(par, sizeof(par), "%ld", parent);
    const char *p[] = {key, g, parent ? par : NULL, path};
    return one(conn, "UPDATE entries SET parent_id=$3,path=$4 WHERE id=$1 AND group_id=$2 RETURNING id", 4, p, NULL);
}

int entry_update_descendants(PGconn *conn, long group, const char *old_path, const char *path)
{
    char g[32];
    snprintf(g, sizeof(g), "%ld", group);
    const char *p[] = {g, old_path, path};
    PGresult *r;
    int rc = query(conn, "UPDATE entries SET path=$3::text||SUBSTRING(path FROM CHAR_LENGTH($2::text)+1) "
                         "WHERE group_id=$1 AND LEFT(path,CHAR_LENGTH($2)+1)=$2||'/'", 3, p, &r);
    if (rc == 0) PQclear(r);
    return rc;
}

int entry_delete(PGconn *conn, long id, long group)
{
    char key[32], g[32];
    snprintf(key, sizeof(key), "%ld", id);
    snprintf(g, sizeof(g), "%ld", group);
    const char *p[] = {key, g};
    return one(conn, "DELETE FROM entries WHERE id=$1 AND group_id=$2 RETURNING id", 2, p, NULL);
}

int entry_children(PGconn *conn, long group, long parent, Entry **list, int *count)
{
    char g[32], par[32];
    snprintf(g, sizeof(g), "%ld", group);
    snprintf(par, sizeof(par), "%ld", parent);
    const char *p[] = {g, par};
    return many(conn, "SELECT " FIELDS " FROM entries WHERE group_id=$1 "
                      "AND COALESCE(parent_id,0)=$2 ORDER BY type,name", p, list, count);
}

int entry_list_subtree(PGconn *conn, long group, long root, Entry **list, int *count)
{
    *list = NULL;
    *count = 0;
    Entry first;
    int rc = entry_get(conn, root, &first);
    if (rc < 0) return rc;
    if (rc || first.group_id != group) return 0;

    int cap = 16, n = 1;
    Entry *tree = malloc((size_t)cap * sizeof(*tree));
    if (!tree) return ENTRY_ERROR;
    tree[0] = first;
    /* Duyệt theo tầng để cha luôn đứng trước con. */
    for (int i = 0; i < n; ++i) {
        if (strcmp(tree[i].type, "DIRECTORY")) continue;
        Entry *children;
        int len;
        rc = entry_children(conn, group, tree[i].id, &children, &len);
        if (rc) break;
        if (len > INT_MAX - n) rc = ENTRY_ERROR;
        else if (n + len > cap) {
            if (cap <= INT_MAX / 2) cap *= 2;
            if (cap < n + len) cap = n + len;
            Entry *buf = realloc(tree, (size_t)cap * sizeof(*tree));
            if (!buf) rc = ENTRY_ERROR;
            else tree = buf;
        }
        if (!rc && len) {
            memcpy(tree + n, children, (size_t)len * sizeof(*tree));
            n += len;
        }
        free(children);
        if (rc) break;
    }
    if (rc) {
        free(tree);
        return rc;
    }
    *list = tree;
    *count = n;
    return 0;
}

bool entry_path_below(const char *ancestor, const char *candidate)
{
    size_t n = strlen(ancestor);
    return strncmp(ancestor, candidate, n) == 0 && (candidate[n] == '\0' || candidate[n] == '/');
}
