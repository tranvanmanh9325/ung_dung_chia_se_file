#include <stdio.h>
#include <stdlib.h>
#include <libpq-fe.h>
#include "database.h"
#include "config.h"

PGconn* db_connect(void) {
    char port[16];
    snprintf(port, sizeof(port), "%d", DB_PORT);

    const char *keywords[] = {
        "host",
        "port",
        "dbname",
        "user",
        "password",
        NULL
    };
    const char *values[] = {
        DB_HOST,
        port,
        DB_NAME,
        DB_USER,
        DB_PASS,
        NULL
    };

    const char *url = getenv("DATABASE_URL");
    PGconn *conn = url && *url ? PQconnectdb(url) : PQconnectdbParams(keywords, values, 0);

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
