#include "group_repo.h"

#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../database.h"

static const char* QUERY_CREATE_GROUP =
    "WITH new_group AS ( "
    "    INSERT INTO groups (name, dir_path, owner_id) "
    "    VALUES ($1, '', $2) "
    "    RETURNING id, owner_id "
    "), "
    "updated_group AS ( "
    "    UPDATE groups "
    "    SET dir_path = 'root/' || id "
    "    WHERE id = (SELECT id FROM new_group) "
    "    RETURNING id "
    ") "
    "INSERT INTO users_groups (user_id, group_id, is_owner) "
    "SELECT new_group.owner_id, updated_group.id, TRUE "
    "FROM new_group, updated_group "
    "RETURNING group_id;";

static const char* QUERY_DELETE_GROUP =
    "DELETE FROM groups "
    "WHERE id = $1 AND owner_id = $2 "
    "RETURNING id;";

static const char* QUERY_GET_ALL_GROUP_MEMBERS =
    "SELECT id, name, last_login_at FROM users "
    "JOIN users_groups "
    "    ON users.id = users_groups.user_id "
    "WHERE users_groups.group_id = $1;";

static const char* QUERY_GET_ALL_GROUPS_OF_USER =
    "SELECT groups.* FROM groups "
    "JOIN users_groups "
    "    ON groups.id = users_groups.group_id "
    "WHERE users_groups.user_id = $1;";

static const char* QUERY_GET_ALL_PENDING_REQUESTS =
    "SELECT * FROM requests "
    "WHERE group_id = $1 "
    "    AND status = 'PENDING';";

static const char* QUERY_PROCESS_REQUEST =
    "WITH processed AS ("
    "    UPDATE requests "
    "    SET status = $1 "
    "    WHERE id = $2 AND status = 'PENDING' "
    "    RETURNING requester_id, group_id"
    ") "
    "INSERT INTO users_groups (user_id, group_id) "
    "SELECT requester_id, group_id FROM processed "
    "WHERE $1 = 'ACCEPTED' "
    "RETURNING user_id;";

static const char* QUERY_REMOVE_USER_FROM_GROUP =
    "DELETE FROM users_groups "
    "WHERE user_id = $1 AND group_id = $2 "
    "RETURNING user_id, group_id;";

static const char* QUERY_CHECK_GROUP_EXISTS =
    "SELECT EXISTS (SELECT 1 FROM groups WHERE id = $1);";

static const char* QUERY_CHECK_GROUP_MEMBER =
    "SELECT EXISTS ("
    "    SELECT 1 FROM users_groups WHERE group_id = $1 AND user_id = $2"
    ");";

static const char* QUERY_CHECK_GROUP_OWNER =
    "SELECT EXISTS ("
    "    SELECT 1 FROM groups WHERE id = $1 AND owner_id = $2"
    ");";

long create_group(PGconn *conn, const char *group_name, long owner_id) {
    char owner_id_str[32];

    snprintf(owner_id_str, sizeof(owner_id_str), "%ld", owner_id);

    const char *params[] = { group_name, owner_id_str };

    PGresult *result = NULL;

    if (db_execute(
        conn,
        QUERY_CREATE_GROUP,
        2,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    // Check whether a group was actually created
    if (PQntuples(result) == 0) {
        PQclear(result);
        return -1;
    }

    // Retrieve the new group's ID
    int group_id = atoi(PQgetvalue(result, 0, 0));

    PQclear(result);

    return group_id;
}

void delete_group(PGconn *conn, long group_id, long owner_id) {
    char group_id_str[32];
    char owner_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(owner_id_str, sizeof(owner_id_str), "%ld", owner_id);

    const char *params[] = {
        group_id_str,
        owner_id_str
    };

    PGresult *result = NULL;

    if (db_execute(
        conn,
        QUERY_DELETE_GROUP,
        2,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return;
    }

    if (PQntuples(result) == 0) {
        // Group doesn't exist or user isn't the owner
        PQclear(result);
        return;
    }

    PQclear(result);
}

void get_all_group_members(PGconn *conn, long group_id, User **members)
{
    *members = NULL;
    char group_id_str[32];
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    const char *params[] = { group_id_str };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_GET_ALL_GROUP_MEMBERS, 1, params, &result) == DB_EXECUTE_FAILED) {
        return;
    }

    int count = PQntuples(result);
    *members = calloc((size_t)(count + 1), sizeof(User));

    if (*members == NULL) {
        PQclear(result);
        return;
    }

    for (int i = 0; i < count; i++) {
        (*members)[i].id = atol(PQgetvalue(result, i, 0));
        snprintf((*members)[i].name, sizeof((*members)[i].name), "%s", PQgetvalue(result, i, 1));
        if (!PQgetisnull(result, i, 2)) {
            snprintf((*members)[i].last_login_at, sizeof((*members)[i].last_login_at),
                     "%s", PQgetvalue(result, i, 2));
        }
    }

    PQclear(result);
}

int get_all_groups_of_user(PGconn *conn, long user_id, Group **groups)
{
    *groups = NULL;
    char user_id_str[32];
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);
    const char *params[] = { user_id_str };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_GET_ALL_GROUPS_OF_USER, 1, params, &result) == DB_EXECUTE_FAILED) {
        return;
    }

    int count = PQntuples(result);
    *groups = calloc((size_t)(count + 1), sizeof(Group));

    if (*groups == NULL) {
        PQclear(result);
        return;
    }

    for (int i = 0; i < count; i++) {
        (*groups)[i].id = atol(PQgetvalue(result, i, 0));
        snprintf((*groups)[i].name, sizeof((*groups)[i].name), "%s", PQgetvalue(result, i, 1));
        snprintf((*groups)[i].dir_path, sizeof((*groups)[i].dir_path), "%s", PQgetvalue(result, i, 2));
        (*groups)[i].owner_id = atol(PQgetvalue(result, i, 3));
        snprintf((*groups)[i].created_at, sizeof((*groups)[i].created_at), "%s", PQgetvalue(result, i, 4));
        snprintf((*groups)[i].updated_at, sizeof((*groups)[i].updated_at), "%s", PQgetvalue(result, i, 5));
    }

    PQclear(result);
    return count;
}

void get_all_pending_requests(PGconn *conn, long group_id, Request **requests)
{
    *requests = NULL;
    char group_id_str[32];
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    const char *params[] = { group_id_str };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_GET_ALL_PENDING_REQUESTS, 1, params, &result) == DB_EXECUTE_FAILED) {
        return;
    }

    int count = PQntuples(result);
    *requests = calloc((size_t)(count + 1), sizeof(Request));

    if (*requests == NULL) {
        PQclear(result);
        return;
    }

    for (int i = 0; i < count; i++) {
        (*requests)[i].id = atol(PQgetvalue(result, i, 0));
        snprintf((*requests)[i].message, sizeof((*requests)[i].message), "%s", PQgetvalue(result, i, 1));
        (*requests)[i].requester_id = atol(PQgetvalue(result, i, 2));
        (*requests)[i].group_id = atol(PQgetvalue(result, i, 3));
        snprintf((*requests)[i].status, sizeof((*requests)[i].status), "%s", PQgetvalue(result, i, 4));
        snprintf((*requests)[i].created_at, sizeof((*requests)[i].created_at), "%s", PQgetvalue(result, i, 5));
    }

    PQclear(result);
}

void process_request(PGconn *conn, long request_id, const char *action)
{
    if (action == NULL || (strcmp(action, "ACCEPTED") != 0 && strcmp(action, "REJECTED") != 0)) {
        return;
    }

    char request_id_str[32];
    snprintf(request_id_str, sizeof(request_id_str), "%ld", request_id);

    const char *params[] = { action, request_id_str };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_PROCESS_REQUEST, 2, params, &result) == DB_EXECUTE_FAILED) {
        return;
    }

    PQclear(result);
}

void remove_user_from_group(PGconn *conn, long user_id, long group_id)
{
    char user_id_str[32];
    char group_id_str[32];
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = { user_id_str, group_id_str };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_REMOVE_USER_FROM_GROUP, 2, params, &result) == DB_EXECUTE_FAILED) {
        return;
    }

    PQclear(result);
}

int check_group_exists(PGconn *conn, long group_id, bool *exists)
{
    if (conn == NULL || group_id <= 0 || exists == NULL) {
        return -1;
    }

    *exists = false;
    char g_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    const char *params[] = { g_buf };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CHECK_GROUP_EXISTS, 1, params, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        *exists = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    }

    PQclear(result);
    return 0;
}

int check_group_member(PGconn *conn, long group_id, long user_id, bool *is_member)
{
    if (conn == NULL || group_id <= 0 || user_id <= 0 || is_member == NULL) {
        return -1;
    }

    *is_member = false;
    char g_buf[32];
    char u_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    snprintf(u_buf, sizeof(u_buf), "%ld", user_id);
    const char *params[] = { g_buf, u_buf };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CHECK_GROUP_MEMBER, 2, params, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        *is_member = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    }

    PQclear(result);
    return 0;
}

int check_group_owner(PGconn *conn, long group_id, long user_id, bool *is_owner)
{
    if (conn == NULL || group_id <= 0 || user_id <= 0 || is_owner == NULL) {
        return -1;
    }

    *is_owner = false;
    char g_buf[32];
    char u_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    snprintf(u_buf, sizeof(u_buf), "%ld", user_id);
    const char *params[] = { g_buf, u_buf };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CHECK_GROUP_OWNER, 2, params, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        *is_owner = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    }

    PQclear(result);
    return 0;
}

int create_group(PGconn *conn, const char *name, long owner_id)
{
    if (conn == NULL || name == NULL || owner_id <= 0) {
        return -1;
    }

    char owner_id_str[32];
    snprintf(owner_id_str, sizeof(owner_id_str), "%ld", owner_id);

    PGresult *result = NULL;

    // Start transaction
    if (db_execute(conn, "BEGIN;", 0, NULL, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }
    PQclear(result);

    // Create group
    const char *create_params[] = { name, owner_id_str };

    if (db_execute(conn, QUERY_CREATE_GROUP, 2, create_params, &result) == DB_EXECUTE_FAILED) {
        goto rollback;
    }

    if (PQntuples(result) == 0) {
        PQclear(result);
        goto rollback;
    }

    long group_id = atol(PQgetvalue(result, 0, 0));
    PQclear(result);

    // Generate directory path
    char group_id_str[32];
    char dir_path[256];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(dir_path, sizeof(dir_path), "root/%ld", group_id);

    // Update directory path
    const char *update_params[] = { dir_path, group_id_str };

    if (db_execute(conn, QUERY_UPDATE_GROUP_DIR, 2, update_params, &result) == DB_EXECUTE_FAILED) {
        goto rollback;
    }
    PQclear(result);

    // Add owner as group member
    const char *member_params[] = { owner_id_str, group_id_str };

    if (db_execute(conn, QUERY_ADD_GROUP_OWNER, 2, member_params, &result) == DB_EXECUTE_FAILED) {
        goto rollback;
    }
    PQclear(result);

    // Commit transaction
    if (db_execute(conn, "COMMIT;", 0, NULL, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }
    PQclear(result);

    return (int)group_id;

rollback:
    db_execute(conn, "ROLLBACK;", 0, NULL, &result);
    if (result != NULL) {
        PQclear(result);
    }

    return -1;
}

void delete_group(PGconn *conn, long group_id)
{
    char group_id_str[32];
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = { group_id_str };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_DELETE_GROUP, 1, params, &result) == DB_EXECUTE_FAILED) {
        return;
    }

    PQclear(result);
}
