#ifndef TEST_FS_DB_H
#define TEST_FS_DB_H

#include <assert.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/server/db/database.h"

#define FS_TEST_PASSWORD "test-pass-07"

static inline void test_password_hash(char hash[crypto_pwhash_STRBYTES])
{
    assert(sodium_init() >= 0);
    assert(crypto_pwhash_str(hash, FS_TEST_PASSWORD, sizeof(FS_TEST_PASSWORD) - 1,
                            crypto_pwhash_OPSLIMIT_INTERACTIVE,
                            crypto_pwhash_MEMLIMIT_INTERACTIVE) == 0);
}

static inline void enable_fixture_login(PGconn *conn)
{
    char hash[crypto_pwhash_STRBYTES];
    test_password_hash(hash);
    const char *params[] = {hash};
    PGresult *res;
    assert(db_execute(conn, "UPDATE users SET password=$1", 1, params, &res) == DB_EXECUTE_SUCCESS);
    PQclear(res);
}

static inline void sql(PGconn *conn, const char *cmd)
{
    PGresult *r = PQexec(conn, cmd);
    if (PQresultStatus(r) != PGRES_COMMAND_OK) fputs(PQerrorMessage(conn), stderr);
    assert(PQresultStatus(r) == PGRES_COMMAND_OK);
    PQclear(r);
}

static inline PGconn *test_db(void)
{
    assert(setenv("DATABASE_URL", "dbname=fileshare_test connect_timeout=3", 1) == 0);
    PGconn *conn = db_connect();
    if (!conn) {
        puts("SKIP: fileshare_test unavailable");
        return NULL;
    }
    assert(strcmp(PQdb(conn), "fileshare_test") == 0);
    sql(conn, "TRUNCATE users, groups, users_groups, entries, requests, invites RESTART IDENTITY CASCADE");
    sql(conn, "INSERT INTO users(name,password) VALUES ('owner','unused'),('member','unused'),('other','unused')");
    sql(conn, "INSERT INTO groups(name,dir_path,owner_id) VALUES ('g1','root/1',1),('g2','root/2',3)");
    sql(conn, "INSERT INTO users_groups VALUES (1,1,true),(2,1,false),(3,2,true)");
    return conn;
}

#endif
