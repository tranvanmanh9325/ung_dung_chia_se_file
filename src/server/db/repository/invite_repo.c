#include "invite_repo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include "../database.h"

/* ============================================================
 * SQL QUERIES
 * ============================================================ */

static const char* QUERY_CREATE_INVITE =
    "INSERT INTO invites (owner_id, group_id, invitee_id) "
    "VALUES ($1, $2, $3) "
    "ON CONFLICT (group_id, invitee_id) WHERE status = 'PENDING' "
    "DO NOTHING "
    "RETURNING id;";

static const char* QUERY_GET_ALL_PENDING_INVITES =
    "SELECT id, group_id, owner_id, invitee_id, status, created_at "
    "FROM invites "
    "WHERE invitee_id = $1 "
    "AND status = 'PENDING' "
    "ORDER BY created_at ASC;";

static const char* QUERY_PROCESS_INVITE =
    "WITH processed AS ( "
    "    UPDATE invites "
    "    SET status = $1 "
    "    WHERE group_id = $2 "
    "      AND invitee_id = $3 "
    "      AND status = 'PENDING' "
    "    RETURNING group_id, invitee_id "
    "), "
    "added AS ( "
    "    INSERT INTO users_groups (user_id, group_id, is_owner) "
    "    SELECT invitee_id, group_id, FALSE "
    "    FROM processed "
    "    WHERE $1 = 'ACCEPTED' "
    "    ON CONFLICT (user_id, group_id) DO NOTHING "
    ") "
    "SELECT EXISTS (SELECT 1 FROM processed);";

static const char* QUERY_CHECK_INVITE_EXISTS =
    "SELECT EXISTS ("
    "    SELECT 1 "
    "    FROM invites "
    "    WHERE group_id = $1 "
    "      AND invitee_id = $2 "
    "      AND status = 'PENDING'"
    ");";

/* ============================================================
 * CREATE INVITE
 * ============================================================ */

long create_invite(
    PGconn *conn,
    long owner_id,
    long group_id,
    long invitee_id
) {
    if (conn == NULL || owner_id <= 0 || group_id <= 0 || invitee_id <= 0) {
        return -1;
    }

    char owner_id_str[32];
    char group_id_str[32];
    char invitee_id_str[32];

    snprintf(owner_id_str, sizeof(owner_id_str), "%ld", owner_id);
    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(invitee_id_str, sizeof(invitee_id_str), "%ld", invitee_id);

    const char *params[] = {
        owner_id_str,
        group_id_str,
        invitee_id_str
    };

    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CREATE_INVITE, 3, params, &result)
        != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) == 0) {
        PQclear(result);
        return 0; /* A pending invite already exists. */
    }

    if (PQntuples(result) != 1) {
        PQclear(result);
        return -1;
    }

    long invite_id = strtol(PQgetvalue(result, 0, 0), NULL, 10);
    PQclear(result);

    return invite_id;
}

/* ============================================================
 * GET ALL PENDING INVITES
 * ============================================================ */

int get_all_pending_invites(
    PGconn* conn,
    long user_id,
    Invite** invites,
    int* count
) {
    if (conn == NULL || user_id <= 0 || invites == NULL || count == NULL) {
        return -1;
    }

    *invites = NULL;
    *count = 0;

    char user_id_str[32];
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char* params[] = { user_id_str };
    PGresult* result = NULL;

    if (db_execute(
        conn,
        QUERY_GET_ALL_PENDING_INVITES,
        1,
        params,
        &result
    ) != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    *count = PQntuples(result);

    if (*count == 0) {
        PQclear(result);
        return 0;
    }

    Invite* invite_list = calloc((size_t)*count, sizeof(Invite));

    if (invite_list == NULL) {
        PQclear(result);
        *count = 0;
        return -1;
    }

    for (int i = 0; i < *count; i++) {
        invite_list[i].id = strtol(PQgetvalue(result, i, 0), NULL, 10);
        invite_list[i].group_id = strtol(PQgetvalue(result, i, 1), NULL, 10);
        invite_list[i].owner_id = strtol(PQgetvalue(result, i, 2), NULL, 10);
        invite_list[i].invitee_id = strtol(PQgetvalue(result, i, 3), NULL, 10);

        snprintf(
            invite_list[i].status,
            sizeof(invite_list[i].status),
            "%s",
            PQgetvalue(result, i, 4)
        );

        snprintf(
            invite_list[i].created_at,
            sizeof(invite_list[i].created_at),
            "%s",
            PQgetvalue(result, i, 5)
        );
    }

    PQclear(result);
    *invites = invite_list;

    return 0;
}

/* ============================================================
 * PROCESS INVITE
 * ============================================================ */

int process_invite(
    PGconn* conn,
    long group_id,
    long user_id,
    const char* action
) {
    if (conn == NULL || group_id <= 0 || user_id <= 0 || action == NULL) {
        return -1;
    }

    const char* status;

    if (strcmp(action, "ACCEPT") == 0) {
        status = "ACCEPTED";
    } else if (strcmp(action, "REJECT") == 0) {
        status = "REJECTED";
    } else {
        return -1;
    }

    char group_id_str[32];
    char user_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(user_id_str, sizeof(user_id_str), "%ld", user_id);

    const char* params[] = {
        status,
        group_id_str,
        user_id_str
    };

    PGresult* result = NULL;

    if (db_execute(conn, QUERY_PROCESS_INVITE, 3, params, &result)
        != DB_EXECUTE_SUCCESS) {
        return -2;
    }

    if (PQntuples(result) != 1) {
        PQclear(result);
        return -2;
    }

    bool processed = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    PQclear(result);

    return processed ? 0 : 1;
}

/* ============================================================
 * CHECK INVITE EXISTS
 * ============================================================ */

int check_invite_exists(
    PGconn *conn,
    long group_id,
    long invitee_id
) {
    if (conn == NULL || group_id <= 0 || invitee_id <= 0) {
        return -1;
    }

    char group_id_str[32];
    char invitee_id_str[32];

    snprintf(group_id_str, sizeof(group_id_str), "%ld", group_id);
    snprintf(invitee_id_str, sizeof(invitee_id_str), "%ld", invitee_id);

    const char *params[] = {
        group_id_str,
        invitee_id_str
    };

    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CHECK_INVITE_EXISTS, 2, params, &result)
        != DB_EXECUTE_SUCCESS) {
        return -1;
    }

    if (PQntuples(result) != 1) {
        PQclear(result);
        return -1;
    }

    int exists = (strcmp(PQgetvalue(result, 0, 0), "t") == 0);
    PQclear(result);

    return exists ? 1 : 0;
}
