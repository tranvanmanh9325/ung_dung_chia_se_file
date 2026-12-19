#include "request_repo.h"

#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../database.h"

static const char * const QUERY_CHECK_PENDING_REQUEST =
    "SELECT EXISTS ("
    "    SELECT 1 FROM requests "
    "    WHERE group_id = $1 AND requester_id = $2 AND status = 'PENDING'"
    ");";

static const char * const QUERY_CREATE_JOIN_REQUEST =
    "INSERT INTO requests (group_id, requester_id, message) "
    "VALUES ($1, $2, $3) "
    "RETURNING id;";

static const char * const QUERY_LIST_PENDING_REQUESTS =
    "SELECT r.id, r.message, r.requester_id, u.name, r.group_id, r.status, r.created_at "
    "FROM requests r "
    "JOIN users u ON u.id = r.requester_id "
    "WHERE r.group_id = $1 AND r.status = 'PENDING' "
    "ORDER BY r.created_at ASC, r.id ASC;";

/* CTE cap nhat trang thai PENDING -> ACCEPTED/REJECTED va tu dong them thanh vien neu ACCEPTED */
static const char * const QUERY_PROCESS_JOIN_REQUEST =
    "WITH processed AS ("
    "    UPDATE requests "
    "    SET status = $1 "
    "    WHERE group_id = $2 AND requester_id = $3 AND status = 'PENDING' "
    "    RETURNING requester_id, group_id"
    "), "
    "added AS ("
    "    INSERT INTO users_groups (user_id, group_id, is_owner) "
    "    SELECT requester_id, group_id, FALSE "
    "    FROM processed "
    "    WHERE $1 = 'ACCEPTED' "
    "    ON CONFLICT (user_id, group_id) DO NOTHING"
    ") "
    "SELECT EXISTS (SELECT 1 FROM processed);";

int check_pending_request_exists(PGconn *conn, long group_id, long requester_id, bool *exists)
{
    if (conn == NULL || group_id <= 0 || requester_id <= 0 || exists == NULL) {
        return -1;
    }

    *exists = false;
    char g_buf[32];
    char u_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    snprintf(u_buf, sizeof(u_buf), "%ld", requester_id);

    const char *params[] = { g_buf, u_buf };
    PGresult *result = NULL;
    if (db_execute(conn, QUERY_CHECK_PENDING_REQUEST, 2, params, &result) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        *exists = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    }

    PQclear(result);
    return 0;
}

int create_join_request(PGconn *conn, long group_id, long requester_id, const char *message, long *out_request_id)
{
    if (conn == NULL || group_id <= 0 || requester_id <= 0) {
        return -1;
    }

    char g_buf[32];
    char u_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    snprintf(u_buf, sizeof(u_buf), "%ld", requester_id);
    const char *msg = (message != NULL) ? message : "";

    const char *params[] = { g_buf, u_buf, msg };
    PGresult *result = NULL;
    if (db_execute(conn, QUERY_CREATE_JOIN_REQUEST, 3, params, &result) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) <= 0) {
        PQclear(result);
        return -1;
    }

    if (out_request_id != NULL) {
        *out_request_id = atol(PQgetvalue(result, 0, 0));
    }

    PQclear(result);
    return 0;
}

int list_pending_requests(PGconn *conn, long group_id, Request **out_requests, int *out_count)
{
    if (conn == NULL || group_id <= 0 || out_requests == NULL || out_count == NULL) {
        return -1;
    }

    *out_requests = NULL;
    *out_count = 0;

    char g_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    const char *params[] = { g_buf };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_LIST_PENDING_REQUESTS, 1, params, &result) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    int count = PQntuples(result);
    if (count > 0) {
        *out_requests = calloc((size_t)count, sizeof(Request));
        if (*out_requests == NULL) {
            PQclear(result);
            return -1;
        }
        for (int i = 0; i < count; i++) {
            (*out_requests)[i].id = atol(PQgetvalue(result, i, 0));
            snprintf((*out_requests)[i].message, sizeof((*out_requests)[i].message), "%s", PQgetvalue(result, i, 1));
            (*out_requests)[i].requester_id = atol(PQgetvalue(result, i, 2));
            snprintf((*out_requests)[i].requester_name, sizeof((*out_requests)[i].requester_name), "%s", PQgetvalue(result, i, 3));
            (*out_requests)[i].group_id = atol(PQgetvalue(result, i, 4));
            snprintf((*out_requests)[i].status, sizeof((*out_requests)[i].status), "%s", PQgetvalue(result, i, 5));
            snprintf((*out_requests)[i].created_at, sizeof((*out_requests)[i].created_at), "%s", PQgetvalue(result, i, 6));
        }
    }

    *out_count = count;
    PQclear(result);
    return 0;
}

int process_join_request(PGconn *conn, long group_id, long requester_id, const char *action, bool *found)
{
    if (conn == NULL || group_id <= 0 || requester_id <= 0 || action == NULL || found == NULL) {
        return -1;
    }
    if (strcmp(action, "ACCEPTED") != 0 && strcmp(action, "REJECTED") != 0) {
        return -1;
    }

    *found = false;
    char g_buf[32];
    char u_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    snprintf(u_buf, sizeof(u_buf), "%ld", requester_id);

    const char *params[] = { action, g_buf, u_buf };
    PGresult *result = NULL;
    if (db_execute(conn, QUERY_PROCESS_JOIN_REQUEST, 3, params, &result) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        *found = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    }

    PQclear(result);
    return 0;
}
