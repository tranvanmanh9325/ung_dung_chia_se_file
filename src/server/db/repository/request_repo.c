#include "request_repo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../database.h"

/* ============================================================
 * SQL QUERIES
 * ============================================================ */

static const char* QUERY_CREATE_REQUEST =
    "INSERT INTO requests (requester_id, group_id) "
    "VALUES ($1, $2) "
    "ON CONFLICT (requester_id, group_id) WHERE status = 'PENDING' "
    "DO NOTHING "
    "RETURNING id;";

static const char* QUERY_GET_ALL_PENDING_REQUESTS =
    "SELECT id, requester_id, group_id, status, created_at "
    "FROM requests "
    "WHERE group_id = $1 "
    "  AND status = 'PENDING' "
    "ORDER BY created_at ASC;";

static const char* QUERY_PROCESS_REQUEST =
    "WITH processed AS ( "
    "    UPDATE requests "
    "    SET status = CASE "
    "        WHEN $1 = 'ACCEPT' THEN 'ACCEPTED' "
    "        WHEN $1 = 'REJECT' THEN 'REJECTED' "
    "    END "
    "    WHERE group_id = $2 "
    "      AND requester_id = $3 "
    "      AND status = 'PENDING' "
    "    RETURNING requester_id, group_id "
    "), "
    "inserted_member AS ( "
    "    INSERT INTO users_groups (user_id, group_id, is_owner) "
    "    SELECT requester_id, group_id, FALSE "
    "    FROM processed "
    "    WHERE $1 = 'ACCEPT' "
    "    ON CONFLICT (user_id, group_id) DO NOTHING "
    ") "
    "SELECT requester_id FROM processed;";

static const char* QUERY_CHECK_REQUEST_EXISTS =
    "SELECT EXISTS ("
    "    SELECT 1 "
    "    FROM requests "
    "    WHERE requester_id = $1 "
    "      AND group_id = $2 "
    "      AND status = 'PENDING'"
    ");";

/* ============================================================
 * CREATE NEW REQUEST
 * ============================================================ */

long create_request(PGconn *conn, long requester_id, long group_id)
{
    if (conn == NULL || requester_id <= 0 || group_id <= 0) {
        return -1;
    }

    char requester_id_str[32];
    char group_id_str[32];

    snprintf(requester_id_str, sizeof(requester_id_str), "%ld", requester_id);
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = {
        requester_id_str,
        group_id_str
    };

    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CREATE_REQUEST, 2, params, &result)
        != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) == 0) {
        PQclear(result);
        return 0; /* A pending request already exists. */
    }

    if (PQntuples(result) != 1) {
        PQclear(result);
        return -1;
    }

    long request_id = strtol(PQgetvalue(result, 0, 0), NULL, 10);
    PQclear(result);

    return request_id;
}

/* ============================================================
 * GET ALL PENDING REQUESTS
 * ============================================================ */

int get_all_pending_requests(
    PGconn* conn,
    long group_id,
    Request** requests
) {
    if (conn == NULL || group_id <= 0 || requests == NULL) {
        return -1;
    }

    *requests = NULL;

    char group_id_str[32];
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char* params[] = { group_id_str };
    PGresult* result = NULL;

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

    if (count == 0) {
        PQclear(result);
        return 0;
    }

    *requests = calloc((size_t)count, sizeof(Request));

    if (*requests == NULL) {
        PQclear(result);
        return -1;
    }

    for (int i = 0; i < count; i++) {
        (*requests)[i].id =
            strtol(PQgetvalue(result, i, 0), NULL, 10);

        (*requests)[i].requester_id =
            strtol(PQgetvalue(result, i, 1), NULL, 10);

        (*requests)[i].group_id =
            strtol(PQgetvalue(result, i, 2), NULL, 10);

        snprintf(
            (*requests)[i].status,
            sizeof((*requests)[i].status),
            "%s",
            PQgetvalue(result, i, 3)
        );

        snprintf(
            (*requests)[i].created_at,
            sizeof((*requests)[i].created_at),
            "%s",
            PQgetvalue(result, i, 4)
        );
    }

    PQclear(result);
    return count;
}

/* ============================================================
 * PROCESS REQUEST
 * ============================================================ */

int process_request(
    PGconn* conn,
    long group_id,
    long user_id,
    const char* action
) {
    if (conn == NULL ||
        group_id <= 0 ||
        user_id <= 0 ||
        action == NULL) {
        return -1;
    }

    if (strcmp(action, "ACCEPT") != 0 &&
        strcmp(action, "REJECT") != 0) {
        return -1;
    }

    char group_id_str[32];
    char user_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char* params[] = {
        action,
        group_id_str,
        user_id_str
    };

    PGresult* result = NULL;

    if (db_execute(
        conn,
        QUERY_PROCESS_REQUEST,
        3,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) == 0) {
        PQclear(result);
        return 1;
    }

    PQclear(result);
    return 0;
}

/* ============================================================
 * CHECK IF THERE IS ALREADY A PENDING REQUEST
 * ============================================================ */

int check_request_exists(
    PGconn *conn,
    long requester_id,
    long group_id,
    bool *exists
) {
    if (conn == NULL || requester_id <= 0 || group_id <= 0 || exists == NULL) {
        return -1;
    }

    *exists = false;

    char requester_id_str[32];
    char group_id_str[32];

    snprintf(requester_id_str, sizeof(requester_id_str), "%ld", requester_id);
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = {
        requester_id_str,
        group_id_str
    };

    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CHECK_REQUEST_EXISTS, 2, params, &result)
        != DB_EXECUTE_SUCCESS) {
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
