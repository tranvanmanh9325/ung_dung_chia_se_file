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
    "RETURNING id;";

static const char* QUERY_GET_ALL_PENDING_REQUESTS =
    "SELECT * FROM requests "
    "WHERE group_id = $1 "
    "    AND status = 'PENDING';";

static const char* QUERY_PROCESS_REQUEST =
    "WITH processed AS ( "
    "    UPDATE requests "
    "    SET status = $1 "
    "    WHERE id = $2 "
    "      AND group_id = $3 "
    "      AND status = 'PENDING' "
    "    RETURNING id, requester_id, group_id "
    "), "
    "inserted_member AS ( "
    "    INSERT INTO users_groups (user_id, group_id, is_owner) "
    "    SELECT requester_id, group_id, FALSE "
    "    FROM processed "
    "    WHERE $1 = 'ACCEPTED' "
    "    ON CONFLICT (user_id, group_id) DO NOTHING "
    "    RETURNING user_id "
    ") "
    "SELECT id FROM processed;";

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

    const char *params[] = { group_id_str };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_GET_ALL_PENDING_REQUESTS, 1, params, &result)
        != DB_EXECUTE_SUCCESS) {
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
        (*requests)[i].requester_id = atol(PQgetvalue(result, i, 2));
        (*requests)[i].group_id = atol(PQgetvalue(result, i, 3));

        snprintf((*requests)[i].status, sizeof((*requests)[i].status),
                 "%s", PQgetvalue(result, i, 4));

        snprintf((*requests)[i].created_at, sizeof((*requests)[i].created_at),
                 "%s", PQgetvalue(result, i, 5));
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
    long group_id,
    const char *action
) {
    if (conn == NULL ||
        request_id <= 0 ||
        group_id <= 0 ||
        action == NULL) {
        return -1;
    }

    if (strcmp(action, "ACCEPTED") != 0 &&
        strcmp(action, "REJECTED") != 0) {
        return -1;
    }

    char request_id_str[32];
    char group_id_str[32];

    snprintf(request_id_str, sizeof(request_id_str), "%ld", request_id);
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);

    const char *params[] = {
        action,
        request_id_str,
        group_id_str
    };

    PGresult *result = NULL;

    if (db_execute(conn, QUERY_PROCESS_REQUEST, 3, params, &result)
        != DB_EXECUTE_SUCCESS) {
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
