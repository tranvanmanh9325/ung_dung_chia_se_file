#include "group_repo.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../database.h"

/* ============================================================
 * SQL QUERIES
 * ============================================================ */

static const char* QUERY_CREATE_GROUP =
    "WITH generated_id AS ( "
    "    SELECT nextval(pg_get_serial_sequence('groups', 'id')) AS id "
    "), "
    "new_group AS ( "
    "    INSERT INTO groups (id, name, dir_path, owner_id) "
    "    OVERRIDING SYSTEM VALUE "
    "    SELECT id, $1, 'root/' || id, $2 "
    "    FROM generated_id "
    "    RETURNING id, owner_id "
    ") "
    "INSERT INTO users_groups (user_id, group_id, is_owner) "
    "SELECT owner_id, id, TRUE "
    "FROM new_group "
    "RETURNING group_id;";

static const char* QUERY_SEARCH_GROUPS =
    "SELECT id, name, dir_path, owner_id, created_at, updated_at "
    "FROM groups "
    "WHERE name ILIKE '%' || $1 || '%' "
    "ORDER BY name ASC;";

static const char* QUERY_DELETE_GROUP =
    "DELETE FROM groups "
    "WHERE id = $1 AND owner_id = $2 "
    "RETURNING id;";

static const char* QUERY_GET_ALL_GROUP_MEMBERS =
    "SELECT users.id, users.name, users.last_login_at "
    "FROM users "
    "JOIN users_groups "
    "    ON users.id = users_groups.user_id "
    "WHERE users_groups.group_id = $1;";

static const char* QUERY_GET_ALL_GROUPS_OF_USER =
    "SELECT groups.* FROM groups "
    "JOIN users_groups "
    "    ON groups.id = users_groups.group_id "
    "WHERE users_groups.user_id = $1;";

static const char* QUERY_REMOVE_USER_FROM_GROUP =
    "DELETE FROM users_groups "
    "WHERE user_id = $1 AND group_id = $2 "
    "RETURNING user_id, group_id;";

static const char* QUERY_CHECK_GROUP_EXISTS =
    "SELECT EXISTS (SELECT 1 FROM groups WHERE id = $1);";

static const char* QUERY_CHECK_GROUP_MEMBER =
    "SELECT EXISTS ("
    "    SELECT 1 FROM users_groups "
    "    WHERE group_id = $1 AND user_id = $2"
    ");";

static const char* QUERY_CHECK_GROUP_OWNER =
    "SELECT EXISTS ("
    "    SELECT 1 FROM groups "
    "    WHERE id = $1 AND owner_id = $2"
    ");";

/* ============================================================
 * CREATE GROUP
 * ============================================================ */

long create_group(PGconn* conn, const char* group_name, long owner_id)
{
    if (conn == NULL || group_name == NULL || owner_id <= 0) {
        printf("[DB] Invalid create_group arguments.\n");
        return -1;
    }

    char owner_id_str[32];

    snprintf(owner_id_str, sizeof(owner_id_str), "%ld", owner_id);

    const char* params[] = {
        group_name,
        owner_id_str
    };

    PGresult* result = NULL;

    int status = db_execute(
        conn,
        QUERY_CREATE_GROUP,
        2,
        params,
        &result
    );

    if (status != DB_EXECUTE_SUCCESS) {
        printf("[DB] create_group query failed.\n");
        printf("[DB] Error: %s\n", PQerrorMessage(conn));
        return -1;
    }

    if (result == NULL) {
        printf("[DB] Query result is NULL.\n");
        return -1;
    }

    if (PQntuples(result) == 0) {
        printf("[DB] Query returned zero rows.\n");
        PQclear(result);
        return -1;
    }

    long group_id = strtol(PQgetvalue(result, 0, 0), NULL, 10);

    PQclear(result);

    return group_id;
}

/* ============================================================
 * SEARCH GROUPS
 * ============================================================ */

int search_groups(
    PGconn* conn,
    const char* keyword,
    Group** groups,
    int* count
) {
    if (conn == NULL || keyword == NULL ||
        groups == NULL || count == NULL) {
        return -1;
    }

    *groups = NULL;
    *count = 0;

    const char* start = keyword;

    while (*start && isspace((unsigned char)*start)) {
        start++;
    }

    if (*start == '\0') {
        return -1;
    }

    const char* end = keyword + strlen(keyword) - 1;

    while (end > start && isspace((unsigned char)*end)) {
        end--;
    }

    size_t keyword_length = (size_t)(end - start + 1);

    char* trimmed_keyword = malloc(keyword_length + 1);

    if (trimmed_keyword == NULL) {
        return -1;
    }

    memcpy(trimmed_keyword, start, keyword_length);
    trimmed_keyword[keyword_length] = '\0';

    const char* params[] = { trimmed_keyword };

    PGresult* result = NULL;

    int db_status = db_execute(
        conn,
        QUERY_SEARCH_GROUPS,
        1,
        params,
        &result
    );

    free(trimmed_keyword);

    if (db_status != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    *count = PQntuples(result);

    if (*count > 0) {
        *groups = calloc((size_t)*count, sizeof(Group));

        if (*groups == NULL) {
            PQclear(result);
            *count = 0;
            return -1;
        }
    }

    for (int i = 0; i < *count; i++) {
        (*groups)[i].id = strtol(PQgetvalue(result, i, 0), NULL, 10);

        snprintf((*groups)[i].name, sizeof((*groups)[i].name),
                 "%s", PQgetvalue(result, i, 1));

        snprintf((*groups)[i].dir_path, sizeof((*groups)[i].dir_path),
                 "%s", PQgetvalue(result, i, 2));

        (*groups)[i].owner_id = strtol(PQgetvalue(result, i, 3), NULL, 10);

        snprintf((*groups)[i].created_at, sizeof((*groups)[i].created_at),
                 "%s", PQgetvalue(result, i, 4));

        snprintf((*groups)[i].updated_at, sizeof((*groups)[i].updated_at),
                 "%s", PQgetvalue(result, i, 5));
    }

    PQclear(result);

    return 0;
}

/* ============================================================
 * DELETE GROUP
 * ============================================================ */

int delete_group(PGconn* conn, long group_id, long owner_id)
{
    if (conn == NULL || group_id <= 0 || owner_id <= 0) {
        return -1;
    }

    char group_id_str[32];
    char owner_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(owner_id_str, sizeof(owner_id_str), "%ld", owner_id);

    const char* params[] = {
        group_id_str,
        owner_id_str
    };

    PGresult* result = NULL;

    if (db_execute(conn, QUERY_DELETE_GROUP, 2, params, &result)
        != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) == 0) {
        PQclear(result);
        return -1;
    }

    PQclear(result);

    return 0;
}

/* ============================================================
 * GET ALL GROUP MEMBERS
 * ============================================================ */

int get_all_group_members(
    PGconn* conn,
    long group_id,
    User** members,
    int* count
) {
    if (conn == NULL || group_id <= 0 ||
        members == NULL || count == NULL) {
        return -1;
    }

    *members = NULL;
    *count = 0;

    char group_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char* params[] = { group_id_str };

    PGresult* result = NULL;

    if (db_execute(
        conn,
        QUERY_GET_ALL_GROUP_MEMBERS,
        1,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    *count = PQntuples(result);

    if (*count > 0) {
        *members = calloc((size_t)*count, sizeof(User));

        if (*members == NULL) {
            PQclear(result);
            *count = 0;
            return -1;
        }
    }

    for (int i = 0; i < *count; i++) {
        (*members)[i].id = strtol(PQgetvalue(result, i, 0), NULL, 10);

        snprintf((*members)[i].name, sizeof((*members)[i].name),
                 "%s", PQgetvalue(result, i, 1));

        if (!PQgetisnull(result, i, 2)) {
            snprintf((*members)[i].last_login_at,
                     sizeof((*members)[i].last_login_at),
                     "%s", PQgetvalue(result, i, 2));
        }
    }

    PQclear(result);

    return 0;
}

/* ============================================================
 * GET ALL GROUPS OF USER
 * ============================================================ */

int get_all_groups_of_user(
    PGconn* conn,
    long user_id,
    Group** groups,
    int* count
) {
    if (conn == NULL || user_id <= 0 ||
        groups == NULL || count == NULL) {
        return -1;
    }

    *groups = NULL;
    *count = 0;

    char user_id_str[32];

    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char* params[] = { user_id_str };

    PGresult* result = NULL;

    if (db_execute(
        conn,
        QUERY_GET_ALL_GROUPS_OF_USER,
        1,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    *count = PQntuples(result);

    if (*count > 0) {
        *groups = calloc((size_t)*count, sizeof(Group));

        if (*groups == NULL) {
            PQclear(result);
            *count = 0;
            return -1;
        }
    }

    for (int i = 0; i < *count; i++) {
        (*groups)[i].id = strtol(PQgetvalue(result, i, 0), NULL, 10);

        snprintf((*groups)[i].name, sizeof((*groups)[i].name),
                 "%s", PQgetvalue(result, i, 1));

        snprintf((*groups)[i].dir_path, sizeof((*groups)[i].dir_path),
                 "%s", PQgetvalue(result, i, 2));

        (*groups)[i].owner_id = strtol(PQgetvalue(result, i, 3), NULL, 10);

        snprintf((*groups)[i].created_at, sizeof((*groups)[i].created_at),
                 "%s", PQgetvalue(result, i, 4));

        snprintf((*groups)[i].updated_at, sizeof((*groups)[i].updated_at),
                 "%s", PQgetvalue(result, i, 5));
    }

    PQclear(result);

    return 0;
}

/* ============================================================
 * REMOVE USER FROM GROUP
 * ============================================================ */

int remove_user_from_group(PGconn* conn, long user_id, long group_id)
{
    if (conn == NULL || user_id <= 0 || group_id <= 0) {
        return -1;
    }

    char user_id_str[32];
    char group_id_str[32];

    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char* params[] = {
        user_id_str,
        group_id_str
    };

    PGresult* result = NULL;

    if (db_execute(
        conn,
        QUERY_REMOVE_USER_FROM_GROUP,
        2,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) == 0) {
        PQclear(result);
        return -1;
    }

    PQclear(result);

    return 0;
}

/* ============================================================
 * CHECK GROUP EXISTS
 * ============================================================ */

int check_group_exists(PGconn* conn, long group_id, bool* exists)
{
    if (conn == NULL || group_id <= 0 || exists == NULL) {
        return -1;
    }

    *exists = false;

    char group_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char* params[] = { group_id_str };

    PGresult* result = NULL;

    if (db_execute(
        conn,
        QUERY_CHECK_GROUP_EXISTS,
        1,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) != 1) {
        PQclear(result);
        return -1;
    }

    *exists = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);

    PQclear(result);

    return 0;
}

/* ============================================================
 * CHECK GROUP MEMBER
 * ============================================================ */

int check_group_member(
    PGconn* conn,
    long group_id,
    long user_id,
    bool* is_member
) {
    if (conn == NULL || group_id <= 0 ||
        user_id <= 0 || is_member == NULL) {
        return -1;
    }

    *is_member = false;

    char group_id_str[32];
    char user_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char* params[] = {
        group_id_str,
        user_id_str
    };

    PGresult* result = NULL;

    if (db_execute(
        conn,
        QUERY_CHECK_GROUP_MEMBER,
        2,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) != 1) {
        PQclear(result);
        return -1;
    }

    *is_member = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);

    PQclear(result);

    return 0;
}

/* ============================================================
 * CHECK GROUP OWNER
 * ============================================================ */

int check_group_owner(
    PGconn* conn,
    long group_id,
    long user_id,
    bool* is_owner
) {
    if (conn == NULL || group_id <= 0 ||
        user_id <= 0 || is_owner == NULL) {
        return -1;
    }

    *is_owner = false;

    char group_id_str[32];
    char user_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char* params[] = {
        group_id_str,
        user_id_str
    };

    PGresult* result = NULL;

    if (db_execute(
        conn,
        QUERY_CHECK_GROUP_OWNER,
        2,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) != 1) {
        PQclear(result);
        return -1;
    }

    *is_owner = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);

    PQclear(result);

    return 0;
}