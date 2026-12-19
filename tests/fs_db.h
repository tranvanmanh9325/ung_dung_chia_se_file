#ifndef TEST_FS_DB_H
#define TEST_FS_DB_H

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/server/db/database.h"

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
