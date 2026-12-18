#include "user_repo.h"

#include <libpq-fe.h>
#include <sodium.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../database.h"

static const char * const QUERY_CHECK_USERNAME_EXIST =
    "SELECT EXISTS ("
    "    SELECT 1 "
    "    FROM users "
    "    WHERE name = $1"
    ");";

static const char * const QUERY_REGISTER_ACCOUNT =
    "INSERT INTO users (name, password) "
    "VALUES ($1, $2) "
    "RETURNING id, name, created_at;";

static const char * const QUERY_GET_USER_AUTHENTICATION =
    "SELECT id, name, password, created_at, last_login_at "
    "FROM users "
    "WHERE name = $1;";

static const char * const QUERY_UPDATE_LAST_LOGIN =
    "UPDATE users "
    "SET last_login_at = CURRENT_TIMESTAMP "
    "WHERE id = $1 "
    "RETURNING last_login_at;";

static const char * const QUERY_GET_USER_BY_ID =
    "SELECT id, name, created_at, last_login_at "
    "FROM users "
    "WHERE id = $1;";

static const char * const QUERY_GET_USER_HASH_BY_ID =
    "SELECT password "
    "FROM users "
    "WHERE id = $1;";

static const char * const QUERY_UPDATE_USER_PASSWORD =
    "UPDATE users "
    "SET password = $2 "
    "WHERE id = $1;";

static const char * const QUERY_CHECK_USER_EXISTS =
    "SELECT EXISTS ("
    "    SELECT 1 "
    "    FROM users "
    "    WHERE id = $1"
    ");";

int user_repo_init(void)
{
    if (sodium_init() < 0) {
        return -1;
    }
    return 0;
}

int check_username_exist(PGconn *conn, const char *name, bool *res)
{
    if (conn == NULL || name == NULL || res == NULL) {
        return -1;
    }

    *res = false;
    const char *params[] = { name };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CHECK_USERNAME_EXIST, 1, params, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        const char *value = PQgetvalue(result, 0, 0);
        *res = (value != NULL && strcmp(value, "t") == 0);
    }

    PQclear(result);
    return 0;
}

int check_user_exists(PGconn *conn, long user_id, bool *res)
{
    if (conn == NULL || user_id <= 0 || res == NULL) {
        return -1;
    }

    *res = false;

    char id_buf[32];
    snprintf(id_buf, sizeof(id_buf), "%ld", user_id);

    const char *params[] = { id_buf };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_CHECK_USER_EXISTS, 1, params, &result)
        == DB_EXECUTE_FAILED) {
        return -1;
    }

    if (PQntuples(result) > 0) {
        const char *value = PQgetvalue(result, 0, 0);
        *res = (value != NULL && strcmp(value, "t") == 0);
    }

    PQclear(result);
    return 0;
}

int register_account(PGconn *conn, const char *name, const char *password_plain, User *user)
{
    if (conn == NULL || name == NULL || password_plain == NULL) {
        return -1;
    }
    if (sodium_init() < 0) {
        return -1;
    }

    char password_hash[crypto_pwhash_STRBYTES];
    if (crypto_pwhash_str(
            password_hash,
            password_plain,
            strlen(password_plain),
            crypto_pwhash_OPSLIMIT_INTERACTIVE,
            crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0) {
        fprintf(stderr, "[DB] Password encryption failed.\n");
        return -1;
    }

    const char *params[] = { name, password_hash };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_REGISTER_ACCOUNT, 2, params, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }

    if (PQntuples(result) <= 0) {
        PQclear(result);
        return -1;
    }

    if (user != NULL) {
        memset(user, 0, sizeof(*user));
        user->id = atol(PQgetvalue(result, 0, 0));
        snprintf(user->name, sizeof(user->name), "%s", PQgetvalue(result, 0, 1));
        snprintf(user->created_at, sizeof(user->created_at), "%s", PQgetvalue(result, 0, 2));
    }

    PQclear(result);
    return 0;
}

int check_credentials(PGconn *conn,
                      const char *name,
                      const char *password_plain,
                      bool *check,
                      User *out_user)
{
    if (conn == NULL || name == NULL || password_plain == NULL || check == NULL) {
        return -1;
    }

    *check = false;
    if (sodium_init() < 0) {
        return -1;
    }

    const char *params[] = { name };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_GET_USER_AUTHENTICATION, 1, params, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }

    if (PQntuples(result) <= 0) {
        PQclear(result);
        return 0;
    }

    const char *password_hash = PQgetvalue(result, 0, 2);
    if (password_hash == NULL ||
        crypto_pwhash_str_verify(password_hash, password_plain, strlen(password_plain)) != 0) {
        PQclear(result);
        return 0;
    }

    User tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.id = atol(PQgetvalue(result, 0, 0));
    snprintf(tmp.name, sizeof(tmp.name), "%s", PQgetvalue(result, 0, 1));
    snprintf(tmp.created_at, sizeof(tmp.created_at), "%s", PQgetvalue(result, 0, 3));
    if (!PQgetisnull(result, 0, 4)) {
        snprintf(tmp.last_login_at, sizeof(tmp.last_login_at), "%s", PQgetvalue(result, 0, 4));
    }
    PQclear(result);

    /* Cap nhat last_login_at */
    char id_buf[32];
    snprintf(id_buf, sizeof(id_buf), "%ld", tmp.id);
    const char *upd_params[] = { id_buf };
    PGresult *upd_res = NULL;
    if (db_execute(conn, QUERY_UPDATE_LAST_LOGIN, 1, upd_params, &upd_res) == DB_EXECUTE_SUCCESS) {
        if (PQntuples(upd_res) > 0 && !PQgetisnull(upd_res, 0, 0)) {
            snprintf(tmp.last_login_at, sizeof(tmp.last_login_at), "%s", PQgetvalue(upd_res, 0, 0));
        }
        PQclear(upd_res);
    }

    *check = true;
    if (out_user != NULL) {
        *out_user = tmp;
    }
    return 0;
}

int get_user_by_id(PGconn *conn, long user_id, User *out_user, bool *found)
{
    if (conn == NULL || user_id <= 0 || out_user == NULL || found == NULL) {
        return -1;
    }

    *found = false;
    char id_buf[32];
    snprintf(id_buf, sizeof(id_buf), "%ld", user_id);
    const char *params[] = { id_buf };
    PGresult *result = NULL;

    if (db_execute(conn, QUERY_GET_USER_BY_ID, 1, params, &result) == DB_EXECUTE_FAILED) {
        return -1;
    }

    if (PQntuples(result) == 0) {
        PQclear(result);
        return 0;
    }

    memset(out_user, 0, sizeof(*out_user));
    out_user->id = atol(PQgetvalue(result, 0, 0));
    snprintf(out_user->name, sizeof(out_user->name), "%s", PQgetvalue(result, 0, 1));
    snprintf(out_user->created_at, sizeof(out_user->created_at), "%s", PQgetvalue(result, 0, 2));
    if (!PQgetisnull(result, 0, 3)) {
        snprintf(out_user->last_login_at, sizeof(out_user->last_login_at), "%s", PQgetvalue(result, 0, 3));
    }

    *found = true;
    PQclear(result);
    return 0;
}

int update_user_password(PGconn *conn,
                         long user_id,
                         const char *old_password_plain,
                         const char *new_password_plain,
                         bool *old_matched)
{
    if (conn == NULL || user_id <= 0 || old_password_plain == NULL ||
        new_password_plain == NULL || old_matched == NULL) {
        return -1;
    }

    *old_matched = false;
    if (sodium_init() < 0) {
        return -1;
    }

    char id_buf[32];
    snprintf(id_buf, sizeof(id_buf), "%ld", user_id);
    const char *sel_params[] = { id_buf };
    PGresult *sel_res = NULL;

    if (db_execute(conn, QUERY_GET_USER_HASH_BY_ID, 1, sel_params, &sel_res) == DB_EXECUTE_FAILED) {
        return -1;
    }
    if (PQntuples(sel_res) == 0) {
        PQclear(sel_res);
        return -1;
    }

    const char *current_hash = PQgetvalue(sel_res, 0, 0);
    bool match = (current_hash != NULL &&
                  crypto_pwhash_str_verify(current_hash, old_password_plain,
                                           strlen(old_password_plain)) == 0);
    PQclear(sel_res);

    if (!match) {
        return 0;
    }

    char new_hash[crypto_pwhash_STRBYTES];
    if (crypto_pwhash_str(
            new_hash,
            new_password_plain,
            strlen(new_password_plain),
            crypto_pwhash_OPSLIMIT_INTERACTIVE,
            crypto_pwhash_MEMLIMIT_INTERACTIVE) != 0) {
        return -1;
    }

    const char *upd_params[] = { id_buf, new_hash };
    PGresult *upd_res = NULL;
    if (db_execute(conn, QUERY_UPDATE_USER_PASSWORD, 2, upd_params, &upd_res) == DB_EXECUTE_FAILED) {
        return -1;
    }
    PQclear(upd_res);

    *old_matched = true;
    return 0;
}
