#include "group_repo.h"

#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../database.h"

static const char * const SQL_INSERT_GROUP =
    "INSERT INTO groups (name, dir_path, owner_id) VALUES ($1, '', $2) RETURNING id;";

static const char * const SQL_SET_GROUP_DIR =
    "UPDATE groups SET dir_path = 'root/' || $1 WHERE id = $1;";

static const char * const SQL_ADD_GROUP_OWNER =
    "INSERT INTO users_groups (user_id, group_id, is_owner) VALUES ($1, $2, TRUE);";

static const char * const SQL_DELETE_GROUP =
    "DELETE FROM groups WHERE id = $1 AND owner_id = $2 RETURNING id;";

static const char * const SQL_GET_GROUP_BY_ID =
    "SELECT id, name, dir_path, owner_id, created_at, updated_at FROM groups WHERE id = $1;";

static const char * const SQL_LIST_GROUPS_OF_USER =
    "SELECT g.id, g.name, g.dir_path, g.owner_id, g.created_at, g.updated_at "
    "FROM groups g JOIN users_groups ug ON g.id = ug.group_id "
    "WHERE ug.user_id = $1 ORDER BY g.id ASC;";

static const char * const SQL_LIST_ALL_GROUPS =
    "SELECT id, name, dir_path, owner_id, created_at, updated_at FROM groups ORDER BY id ASC;";

static const char * const SQL_LIST_GROUP_MEMBERS =
    "SELECT u.id, u.name, ug.is_owner, u.last_login_at "
    "FROM users u JOIN users_groups ug ON u.id = ug.user_id "
    "WHERE ug.group_id = $1 ORDER BY ug.is_owner DESC, u.id ASC;";

static const char * const SQL_REMOVE_MEMBER =
    "DELETE FROM users_groups WHERE user_id = $1 AND group_id = $2 RETURNING user_id;";

static const char * const SQL_CHECK_EXISTS =
    "SELECT EXISTS (SELECT 1 FROM groups WHERE id = $1);";

static const char * const SQL_CHECK_MEMBER =
    "SELECT EXISTS (SELECT 1 FROM users_groups WHERE group_id = $1 AND user_id = $2);";

static const char * const SQL_CHECK_OWNER =
    "SELECT EXISTS (SELECT 1 FROM groups WHERE id = $1 AND owner_id = $2);";

static void populate_group(PGresult *res, int row, Group *g)
{
    memset(g, 0, sizeof(*g));
    g->id = atol(PQgetvalue(res, row, 0));
    snprintf(g->name, sizeof(g->name), "%s", PQgetvalue(res, row, 1));
    snprintf(g->dir_path, sizeof(g->dir_path), "%s", PQgetvalue(res, row, 2));
    g->owner_id = atol(PQgetvalue(res, row, 3));
    if (!PQgetisnull(res, row, 4)) {
        snprintf(g->created_at, sizeof(g->created_at), "%s", PQgetvalue(res, row, 4));
    }
    if (!PQgetisnull(res, row, 5)) {
        snprintf(g->updated_at, sizeof(g->updated_at), "%s", PQgetvalue(res, row, 5));
    }
}

static int fetch_group_list(PGconn *conn, const char *sql, int nparams,
                            const char *params[], Group **out_groups, int *out_count)
{
    *out_groups = NULL;
    *out_count = 0;

    PGresult *res = NULL;
    if (db_execute(conn, sql, nparams, params, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    int count = PQntuples(res);
    if (count > 0) {
        *out_groups = calloc((size_t)count, sizeof(Group));
        if (*out_groups == NULL) {
            PQclear(res);
            return -1;
        }
        for (int i = 0; i < count; i++) {
            populate_group(res, i, &(*out_groups)[i]);
        }
    }

    *out_count = count;
    PQclear(res);
    return 0;
}

static int query_bool(PGconn *conn, const char *sql, int nparams, const char *params[], bool *out)
{
    *out = false;
    PGresult *res = NULL;
    if (db_execute(conn, sql, nparams, params, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }
    if (PQntuples(res) > 0) {
        *out = (strcmp(PQgetvalue(res, 0, 0), "t") == 0);
    }
    PQclear(res);
    return 0;
}

static int exec_sql_simple(PGconn *conn, const char *sql)
{
    PGresult *res = NULL;
    if (db_execute(conn, sql, 0, NULL, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }
    PQclear(res);
    return 0;
}

long create_group(PGconn *conn, const char *group_name, long owner_id)
{
    if (conn == NULL || group_name == NULL || owner_id <= 0) {
        return -1;
    }
    if (exec_sql_simple(conn, "BEGIN") != 0) {
        return -1;
    }

    char owner_buf[32], gid_buf[32];
    snprintf(owner_buf, sizeof(owner_buf), "%ld", owner_id);
    const char *ins_params[] = { group_name, owner_buf };

    PGresult *res = NULL;
    if (db_execute(conn, SQL_INSERT_GROUP, 2, ins_params, &res) != DB_EXECUTE_SUCCESS) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }
    long gid = (PQntuples(res) > 0) ? atol(PQgetvalue(res, 0, 0)) : -1;
    PQclear(res);
    if (gid <= 0) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }

    snprintf(gid_buf, sizeof(gid_buf), "%ld", gid);
    const char *dir_params[] = { gid_buf };
    if (db_execute(conn, SQL_SET_GROUP_DIR, 1, dir_params, &res) != DB_EXECUTE_SUCCESS) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }
    PQclear(res);

    const char *mem_params[] = { owner_buf, gid_buf };
    if (db_execute(conn, SQL_ADD_GROUP_OWNER, 2, mem_params, &res) != DB_EXECUTE_SUCCESS) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }
    PQclear(res);

    if (exec_sql_simple(conn, "COMMIT") != 0) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }
    return gid;
}

void delete_group(PGconn *conn, long group_id, long owner_id)
{
    char gid_buf[32], oid_buf[32];
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    snprintf(oid_buf, sizeof(oid_buf), "%ld", owner_id);

    const char *params[] = { gid_buf, oid_buf };
    PGresult *res = NULL;
    if (db_execute(conn, SQL_DELETE_GROUP, 2, params, &res) == DB_EXECUTE_SUCCESS) {
        PQclear(res);
    }
}

int get_group_by_id(PGconn *conn, long group_id, Group *out_group, bool *found)
{
    if (conn == NULL || group_id <= 0 || out_group == NULL || found == NULL) {
        return -1;
    }
    *found = false;

    char gid_buf[32];
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    const char *params[] = { gid_buf };

    PGresult *res = NULL;
    if (db_execute(conn, SQL_GET_GROUP_BY_ID, 1, params, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }
    if (PQntuples(res) > 0) {
        populate_group(res, 0, out_group);
        *found = true;
    }
    PQclear(res);
    return 0;
}

int list_groups_of_user(PGconn *conn, long user_id, Group **out_groups, int *out_count)
{
    if (conn == NULL || user_id <= 0 || out_groups == NULL || out_count == NULL) {
        return -1;
    }
    char uid_buf[32];
    snprintf(uid_buf, sizeof(uid_buf), "%ld", user_id);
    const char *params[] = { uid_buf };
    return fetch_group_list(conn, SQL_LIST_GROUPS_OF_USER, 1, params, out_groups, out_count);
}

int list_all_groups(PGconn *conn, Group **out_groups, int *out_count)
{
    if (conn == NULL || out_groups == NULL || out_count == NULL) {
        return -1;
    }
    return fetch_group_list(conn, SQL_LIST_ALL_GROUPS, 0, NULL, out_groups, out_count);
}

int list_group_members(PGconn *conn, long group_id, User **out_members, int *out_count)
{
    if (conn == NULL || group_id <= 0 || out_members == NULL || out_count == NULL) {
        return -1;
    }
    *out_members = NULL;
    *out_count = 0;

    char gid_buf[32];
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    const char *params[] = { gid_buf };

    PGresult *res = NULL;
    if (db_execute(conn, SQL_LIST_GROUP_MEMBERS, 1, params, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    int count = PQntuples(res);
    if (count > 0) {
        *out_members = calloc((size_t)count, sizeof(User));
        if (*out_members == NULL) {
            PQclear(res);
            return -1;
        }
        for (int i = 0; i < count; i++) {
            (*out_members)[i].id = atol(PQgetvalue(res, i, 0));
            snprintf((*out_members)[i].name, sizeof((*out_members)[i].name), "%s", PQgetvalue(res, i, 1));
            (*out_members)[i].is_owner = (!PQgetisnull(res, i, 2) && strcmp(PQgetvalue(res, i, 2), "t") == 0);
            if (!PQgetisnull(res, i, 3)) {
                snprintf((*out_members)[i].last_login_at,
                         sizeof((*out_members)[i].last_login_at),
                         "%s", PQgetvalue(res, i, 3));
            }
        }
    }

    *out_count = count;
    PQclear(res);
    return 0;
}

int remove_member_from_group(PGconn *conn, long group_id, long user_id, bool *removed)
{
    if (conn == NULL || group_id <= 0 || user_id <= 0 || removed == NULL) {
        return -1;
    }
    *removed = false;

    char uid_buf[32], gid_buf[32];
    snprintf(uid_buf, sizeof(uid_buf), "%ld", user_id);
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    const char *params[] = { uid_buf, gid_buf };

    PGresult *res = NULL;
    if (db_execute(conn, SQL_REMOVE_MEMBER, 2, params, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }
    *removed = (PQntuples(res) > 0);
    PQclear(res);
    return 0;
}

int check_group_exists(PGconn *conn, long group_id, bool *exists)
{
    if (conn == NULL || group_id <= 0 || exists == NULL) {
        return -1;
    }
    char gid_buf[32];
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    const char *params[] = { gid_buf };
    return query_bool(conn, SQL_CHECK_EXISTS, 1, params, exists);
}

int check_group_member(PGconn *conn, long group_id, long user_id, bool *is_member)
{
    if (conn == NULL || group_id <= 0 || user_id <= 0 || is_member == NULL) {
        return -1;
    }
    char gid_buf[32], uid_buf[32];
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    snprintf(uid_buf, sizeof(uid_buf), "%ld", user_id);
    const char *params[] = { gid_buf, uid_buf };
    return query_bool(conn, SQL_CHECK_MEMBER, 2, params, is_member);
}

int check_group_owner(PGconn *conn, long group_id, long user_id, bool *is_owner)
{
    if (conn == NULL || group_id <= 0 || user_id <= 0 || is_owner == NULL) {
        return -1;
    }
    char gid_buf[32], uid_buf[32];
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    snprintf(uid_buf, sizeof(uid_buf), "%ld", user_id);
    const char *params[] = { gid_buf, uid_buf };
    return query_bool(conn, SQL_CHECK_OWNER, 2, params, is_owner);
}
