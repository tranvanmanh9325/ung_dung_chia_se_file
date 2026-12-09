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

static const char* QUERY_GET_ALL_PENDING_REQUESTS =
    "SELECT * FROM requests "
    "WHERE group_id = $1 "
    "    AND status = 'PENDING';";

static const char* QUERY_PROCESS_REQUEST =
    "WITH processed AS ( "
    "    UPDATE requests "
    "    SET status = $1 "
    "    WHERE id = $2 AND status = 'PENDING' "
    "    RETURNING id, requester_id, group_id "
    "), "
    "inserted_member AS ( "
    "    INSERT INTO users_groups (user_id, group_id, is_owner) "
    "    SELECT requester_id, group_id, FALSE "
    "    FROM processed "
    "    WHERE $1 = 'ACCEPTED' "
    "    RETURNING user_id "
    ") "
    "SELECT id FROM processed;";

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

long create_group(PGconn *conn, const char* group_name, long owner_id)
{
    if (conn == NULL || group_name == NULL || owner_id <= 0) {
        return -1;
    }

    char owner_id_str[32];
    snprintf(owner_id_str, sizeof(owner_id_str), "%ld", owner_id);

    const char *params[] = {
        group_name,
        owner_id_str
    };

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

    if (PQntuples(result) == 0) {
        PQclear(result);
        return -1;
    }

    long group_id = atol(PQgetvalue(result, 0, 0));

    PQclear(result);

    return group_id;
}


/* ============================================================
 * DELETE GROUP
 * ============================================================ */

int delete_group(PGconn *conn, long group_id, long owner_id)
{
    if (conn == NULL || group_id <= 0 || owner_id <= 0) {
        return -1;
    }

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
    PGconn *conn,
    long group_id,
    User **members
) {
    if (conn == NULL || group_id <= 0 || members == NULL) {
        return -1;
    }

    *members = NULL;

    char group_id_str[32];
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = {
        group_id_str
    };

    PGresult *result = NULL;

    if (db_execute(
        conn,
        QUERY_GET_ALL_GROUP_MEMBERS,
        1,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    int count = PQntuples(result);

    *members = calloc((size_t)(count + 1), sizeof(User));

    if (*members == NULL) {
        PQclear(result);
        return -1;
    }

    for (int i = 0; i < count; i++) {
        (*members)[i].id = atol(PQgetvalue(result, i, 0));

        snprintf(
            (*members)[i].name,
            sizeof((*members)[i].name),
            "%s",
            PQgetvalue(result, i, 1)
        );

        if (!PQgetisnull(result, i, 2)) {
            snprintf(
                (*members)[i].last_login_at,
                sizeof((*members)[i].last_login_at),
                "%s",
                PQgetvalue(result, i, 2)
            );
        }
    }

    PQclear(result);
    return 0;
}


/* ============================================================
 * GET ALL GROUPS OF USER
 * ============================================================ */

int get_all_groups_of_user(
    PGconn *conn,
    long user_id,
    Group **groups
) {
    if (conn == NULL || user_id <= 0 || groups == NULL) {
        return -1;
    }

    *groups = NULL;

    char user_id_str[32];
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char *params[] = {
        user_id_str
    };

    PGresult *result = NULL;

    if (db_execute(
        conn,
        QUERY_GET_ALL_GROUPS_OF_USER,
        1,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    int count = PQntuples(result);

    *groups = calloc((size_t)(count + 1), sizeof(Group));

    if (*groups == NULL) {
        PQclear(result);
        return -1;
    }

    for (int i = 0; i < count; i++) {
        (*groups)[i].id = atol(PQgetvalue(result, i, 0));

        snprintf(
            (*groups)[i].name,
            sizeof((*groups)[i].name),
            "%s",
            PQgetvalue(result, i, 1)
        );

        snprintf(
            (*groups)[i].dir_path,
            sizeof((*groups)[i].dir_path),
            "%s",
            PQgetvalue(result, i, 2)
        );

        (*groups)[i].owner_id = atol(PQgetvalue(result, i, 3));

        snprintf(
            (*groups)[i].created_at,
            sizeof((*groups)[i].created_at),
            "%s",
            PQgetvalue(result, i, 4)
        );

        snprintf(
            (*groups)[i].updated_at,
            sizeof((*groups)[i].updated_at),
            "%s",
            PQgetvalue(result, i, 5)
        );
    }

    PQclear(result);
    return 0;
}


/* ============================================================
 * GET ALL PENDING REQUESTS
 * ============================================================ */

int get_all_pending_requests(
    PGconn *conn,
    long group_id,
    Request **requests
) {
    if (conn == NULL || group_id <= 0 || requests == NULL) {
        return -1;
    }

    *requests = NULL;

    char group_id_str[32];
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = {
        group_id_str
    };

    PGresult *result = NULL;

    if (db_execute(
        conn,
        QUERY_GET_ALL_PENDING_REQUESTS,
        1,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    int count = PQntuples(result);

    *requests = calloc((size_t)(count + 1), sizeof(Request));

    if (*requests == NULL) {
        PQclear(result);
        return -1;
    }

    for (int i = 0; i < count; i++) {
        (*requests)[i].id = atol(PQgetvalue(result, i, 0));

        snprintf(
            (*requests)[i].message,
            sizeof((*requests)[i].message),
            "%s",
            PQgetvalue(result, i, 1)
        );

        (*requests)[i].requester_id = atol(PQgetvalue(result, i, 2));
        (*requests)[i].group_id = atol(PQgetvalue(result, i, 3));

        snprintf(
            (*requests)[i].status,
            sizeof((*requests)[i].status),
            "%s",
            PQgetvalue(result, i, 4)
        );

        snprintf(
            (*requests)[i].created_at,
            sizeof((*requests)[i].created_at),
            "%s",
            PQgetvalue(result, i, 5)
        );
    }

    PQclear(result);
    return 0;
}


/* ============================================================
 * PROCESS REQUEST
 * ============================================================ */

int process_request(
    PGconn *conn,
    long request_id,
    const char *action
) {
    if (conn == NULL || request_id <= 0 || action == NULL) {
        return -1;
    }

    if (strcmp(action, "ACCEPTED") != 0 &&
        strcmp(action, "REJECTED") != 0) {
        return -1;
    }

    char request_id_str[32];
    snprintf(request_id_str, sizeof(request_id_str), "%ld", request_id);

    const char *params[] = {
        action,
        request_id_str
    };

    PGresult *result = NULL;

    if (db_execute(
        conn,
        QUERY_PROCESS_REQUEST,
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
 * REMOVE USER FROM GROUP
 * ============================================================ */

int remove_user_from_group(
    PGconn *conn,
    long user_id,
    long group_id
) {
    if (conn == NULL || user_id <= 0 || group_id <= 0) {
        return -1;
    }

    char user_id_str[32];
    char group_id_str[32];

    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = {
        user_id_str,
        group_id_str
    };

    PGresult *result = NULL;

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

int check_group_exists(
    PGconn *conn,
    long group_id,
    bool *exists
) {
    if (conn == NULL || group_id <= 0 || exists == NULL) {
        return -1;
    }

    *exists = false;

    char group_id_str[32];
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = {
        group_id_str
    };

    PGresult *result = NULL;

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
    PGconn *conn,
    long group_id,
    long user_id,
    bool *is_member
) {
    if (conn == NULL ||
        group_id <= 0 ||
        user_id <= 0 ||
        is_member == NULL) {
        return -1;
    }

    *is_member = false;

    char group_id_str[32];
    char user_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char *params[] = {
        group_id_str,
        user_id_str
    };

    PGresult *result = NULL;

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
    PGconn *conn,
    long group_id,
    long user_id,
    bool *is_owner
) {
    if (conn == NULL ||
        group_id <= 0 ||
        user_id <= 0 ||
        is_owner == NULL) {
        return -1;
    }

    *is_owner = false;

    char group_id_str[32];
    char user_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char *params[] = {
        group_id_str,
        user_id_str
    };

    PGresult *result = NULL;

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
