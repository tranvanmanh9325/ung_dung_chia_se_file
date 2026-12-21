#include <assert.h>
#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/server/db/database.h"
#include "../../src/server/db/repository/entry_repo.h"

static void test_insert_entry(PGconn *conn, long user_id, long group_id)
{
    Entry *dir, *file, *invalid;
    insert_entry(conn, "docs", "DIRECTORY", NULL, user_id, group_id, &dir);
    assert(dir != NULL);
    assert(strcmp(dir->path, "root/entry_repo_test/docs") == 0);
    assert(dir->parent_id == 0 && dir->group_id == group_id);

    char parent_id[32];
    snprintf(parent_id, sizeof(parent_id), "%ld", dir->id);
    insert_entry(conn, "note.txt", "FILE", parent_id, user_id, group_id, &file);
    assert(file != NULL);
    assert(strcmp(file->path, "root/entry_repo_test/docs/note.txt") == 0);
    assert(file->parent_id == dir->id);

    snprintf(parent_id, sizeof(parent_id), "%ld", file->id);
    insert_entry(conn, "child.txt", "FILE", parent_id, user_id, group_id, &invalid);
    assert(invalid == NULL);
    assert(PQtransactionStatus(conn) == PQTRANS_INTRANS);
    free(file);
    free(dir);
}

int main(void)
{
    assert(unsetenv("PGHOSTADDR") == 0);
    assert(unsetenv("PGSERVICE") == 0);
    PGconn *conn = PQconnectdb("host=/var/run/postgresql dbname=fileshare_test connect_timeout=3");
    assert(conn != NULL);
    if (PQstatus(conn) != CONNECTION_OK) {
        printf("SKIP: test_entry_repo (fileshare_test): %s", PQerrorMessage(conn));
        PQfinish(conn);
        return 0;
    }

    PGresult *result;
    assert(db_execute(conn, "BEGIN", 0, NULL, &result) == DB_EXECUTE_SUCCESS);
    PQclear(result);

    const char *fixture =
        "WITH u AS ("
        "    INSERT INTO users (name, password) VALUES ('entry_repo_' || txid_current(), 'unused') "
        "    RETURNING id"
        ") "
        "INSERT INTO groups (name, dir_path, owner_id) "
        "SELECT 'entry_repo_test', 'root/entry_repo_test', id FROM u RETURNING owner_id, id";
    assert(db_execute(conn, fixture, 0, NULL, &result) == DB_EXECUTE_SUCCESS);
    assert(PQntuples(result) == 1);
    long user_id = atol(PQgetvalue(result, 0, 0));
    long group_id = atol(PQgetvalue(result, 0, 1));
    PQclear(result);

    test_insert_entry(conn, user_id, group_id);

    assert(db_execute(conn, "ROLLBACK", 0, NULL, &result) == DB_EXECUTE_SUCCESS);
    PQclear(result);
    PQfinish(conn);
    puts("PASS: test_entry_repo");
    return 0;
}
