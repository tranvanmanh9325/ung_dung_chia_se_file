#include <stdio.h>
#include <stdlib.h>
#include <libpq-fe.h>
#include "database.h"
#include "config.h"

PGconn* db_connect(void) {
    const char *database_url = getenv("DATABASE_URL");
    PGconn *conn = NULL;

    if (database_url != NULL && database_url[0] != '\0') {
        conn = PQconnectdb(database_url);
    } else {
        const char *host = getenv("DB_HOST");
        const char *port_str = getenv("DB_PORT");
        const char *dbname = getenv("DB_NAME");
        const char *user = getenv("DB_USER");
        const char *pass = getenv("DB_PASS");

        char conninfo[512];
        snprintf(conninfo, sizeof(conninfo),
                 "host=%s port=%s dbname=%s user=%s password=%s",
                 (host && host[0]) ? host : DB_HOST,
                 (port_str && port_str[0]) ? port_str : "5432",
                 (dbname && dbname[0]) ? dbname : DB_NAME,
                 (user && user[0]) ? user : DB_USER,
                 (pass != NULL) ? pass : DB_PASS);
        conn = PQconnectdb(conninfo);
    }

    if (conn == NULL || PQstatus(conn) != CONNECTION_OK) {
        fprintf(stderr, "[DB] Connection to database failed: %s\n",
                conn != NULL ? PQerrorMessage(conn) : "out of memory");
        if (conn != NULL) {
            PQfinish(conn);
        }
        return NULL;
    }

    printf("[DB] Connected to database successfully.\n");
    return conn;
}

void db_disconnect(PGconn *conn) {
    if (conn != NULL) {
        PQfinish(conn);
    }
}

Status db_execute(PGconn* conn, const char* query, int param_count, const char* params[], PGresult** result) {
    if (result == NULL)
        return DB_EXECUTE_FAILED;

    *result = NULL;

    if (conn == NULL || query == NULL) {
        return DB_EXECUTE_FAILED;
    }

    *result = PQexecParams(conn, query, param_count, NULL, params, NULL, NULL, 0);

    if (*result == NULL) {
        fprintf(stderr, "[DB] Query execution failed: %s\n",
                PQerrorMessage(conn));
        return DB_EXECUTE_FAILED;
    }

    ExecStatusType status = PQresultStatus(*result);

    if (status != PGRES_TUPLES_OK && status != PGRES_COMMAND_OK) {
        fprintf(stderr, "[DB] Query failed: %s\n", PQresultErrorMessage(*result));
        PQclear(*result);
        *result = NULL;
        return DB_EXECUTE_FAILED;
    }

    return DB_EXECUTE_SUCCESS;
}
