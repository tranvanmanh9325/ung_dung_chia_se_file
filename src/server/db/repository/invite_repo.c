#include "invite_repo.h"

#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../database.h"

static const char * const QUERY_CHECK_PENDING_INVITE =
    "SELECT EXISTS ("
    "    SELECT 1 FROM invites "
    "    WHERE group_id = $1 AND invitee_id = $2 AND status = 'PENDING'"
    ");";

static const char * const QUERY_CREATE_GROUP_INVITE =
    "INSERT INTO invites (group_id, owner_id, invitee_id) "
    "VALUES ($1, $2, $3) "
    "RETURNING id;";

static const char * const QUERY_LIST_PENDING_INVITES =
    "SELECT i.id, i.group_id, g.name, i.owner_id, u.name, i.invitee_id, i.status, i.created_at "
    "FROM invites i "
    "JOIN groups g ON g.id = i.group_id "
    "JOIN users u ON u.id = i.owner_id "
    "WHERE i.invitee_id = $1 AND i.status = 'PENDING' "
    "ORDER BY i.created_at ASC, i.id ASC;";

/* CTE cap nhat loi moi PENDING va them vao users_groups neu duoc chap nhan */
static const char * const QUERY_PROCESS_GROUP_INVITE =
    "WITH processed AS ("
    "    UPDATE invites "
    "    SET status = $1 "
    "    WHERE group_id = $2 AND invitee_id = $3 AND status = 'PENDING' "
    "    RETURNING group_id, invitee_id"
    "), "
    "added AS ("
    "    INSERT INTO users_groups (user_id, group_id, is_owner) "
    "    SELECT invitee_id, group_id, FALSE "
    "    FROM processed "
    "    WHERE $1 = 'ACCEPTED' "
    "    ON CONFLICT (user_id, group_id) DO NOTHING"
    ") "
    "SELECT EXISTS (SELECT 1 FROM processed);";

int check_pending_invite_exists(PGconn *conn, long group_id, long invitee_id, bool *exists)
{
    if (conn == NULL || group_id <= 0 || invitee_id <= 0 || exists == NULL) {
        return -1;
    }

    *exists = false;
    char g_buf[32];
    char u_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    snprintf(u_buf, sizeof(u_buf), "%ld", invitee_id);

    const char *params[] = { g_buf, u_buf };
    PGresult *result = NULL;
    if (db_execute(conn, QUERY_CHECK_PENDING_INVITE, 2, params, &result) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        *exists = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    }

    PQclear(result);
    return 0;
}

int create_group_invite(PGconn *conn, long group_id, long owner_id, long invitee_id, long *out_invite_id)
{
    if (conn == NULL || group_id <= 0 || owner_id <= 0 || invitee_id <= 0) {
        return -1;
    }

    char g_buf[32];
    char o_buf[32];
    char u_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    snprintf(o_buf, sizeof(o_buf), "%ld", owner_id);
    snprintf(u_buf, sizeof(u_buf), "%ld", invitee_id);

    const char *params[] = { g_buf, o_buf, u_buf };
    PGresult *result = NULL;
    if (db_execute(conn, QUERY_CREATE_GROUP_INVITE, 3, params, &result) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) <= 0) {
        PQclear(result);
        return -1;
    }

    if (out_invite_id != NULL) {
        *out_invite_id = atol(PQgetvalue(result, 0, 0));
    }

    PQclear(result);
    return 0;
}

int list_pending_invites(PGconn *conn, long invitee_id, Invite **out_invites, int *out_count)
{
    if (conn == NULL || invitee_id <= 0 || out_invites == NULL || out_count == NULL) {
        return -1;
    }

    *out_invites = NULL;
    *out_count = 0;

    char u_buf[32];
    snprintf(u_buf, sizeof(u_buf), "%ld", invitee_id);
    const char *params[] = { u_buf };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_LIST_PENDING_INVITES, 1, params, &result) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    int count = PQntuples(result);
    if (count > 0) {
        *out_invites = calloc((size_t)count, sizeof(Invite));
        if (*out_invites == NULL) {
            PQclear(result);
            return -1;
        }
        for (int i = 0; i < count; i++) {
            (*out_invites)[i].id = atol(PQgetvalue(result, i, 0));
            (*out_invites)[i].group_id = atol(PQgetvalue(result, i, 1));
            snprintf((*out_invites)[i].group_name, sizeof((*out_invites)[i].group_name), "%s", PQgetvalue(result, i, 2));
            (*out_invites)[i].owner_id = atol(PQgetvalue(result, i, 3));
            snprintf((*out_invites)[i].owner_name, sizeof((*out_invites)[i].owner_name), "%s", PQgetvalue(result, i, 4));
            (*out_invites)[i].invitee_id = atol(PQgetvalue(result, i, 5));
            snprintf((*out_invites)[i].status, sizeof((*out_invites)[i].status), "%s", PQgetvalue(result, i, 6));
            snprintf((*out_invites)[i].created_at, sizeof((*out_invites)[i].created_at), "%s", PQgetvalue(result, i, 7));
        }
    }

    *out_count = count;
    PQclear(result);
    return 0;
}

int process_group_invite(PGconn *conn, long group_id, long invitee_id, const char *action, bool *found)
{
    if (conn == NULL || group_id <= 0 || invitee_id <= 0 || action == NULL || found == NULL) {
        return -1;
    }
    if (strcmp(action, "ACCEPTED") != 0 && strcmp(action, "REJECTED") != 0) {
        return -1;
    }

    *found = false;
    char g_buf[32];
    char u_buf[32];
    snprintf(g_buf, sizeof(g_buf), "%ld", group_id);
    snprintf(u_buf, sizeof(u_buf), "%ld", invitee_id);

    const char *params[] = { action, g_buf, u_buf };
    PGresult *result = NULL;
    if (db_execute(conn, QUERY_PROCESS_GROUP_INVITE, 3, params, &result) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        *found = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    }

    PQclear(result);
    return 0;
}
