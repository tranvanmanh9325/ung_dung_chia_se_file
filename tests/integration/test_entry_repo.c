#include <assert.h>
#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../fs_db.h"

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

    snprintf(parent_id, sizeof(parent_id), "%ld", dir->id);
    Entry *list;
    int count;
    bool exists;
    get_entries_by_parent(conn, group_id, NULL, &list, &count);
    assert(count == 1 && list[0].id == dir->id);
    free(list);
    get_parent_dir_entries(conn, file->id, group_id, &list, &count);
    assert(count == 1 && list[0].id == file->id);
    free(list);
    get_entries_by_parent(conn, group_id, "0", &list, &count);
    assert(count == 0 && !list);
    check_duplicate_entry(conn, group_id, parent_id, "note.txt", "FILE", &exists);
    assert(exists);
    check_duplicate_entry(conn, group_id, parent_id, "note.txt", "DIRECTORY", &exists);
    assert(!exists);
    char path[128], tiny[2];
    long found;
    assert(get_file_entry_info(conn, dir->id, &found, path, sizeof(path)) == 1);
    assert(get_file_entry_info(conn, file->id, &found, tiny, sizeof(tiny)) == -1);
    assert(get_file_entry_info(conn, 0, &found, path, sizeof(path)) == -1);
    assert(get_directory_entry_info(conn, group_id, -1, path, sizeof(path)) == -1);
    assert(get_directory_entry_info(conn, group_id, 0, tiny, sizeof(tiny)) == -1);
    assert(get_directory_entry_info(conn, 99999, 0, path, sizeof(path)) == 1);
    rename_entry(conn, dir->id, group_id, "bad", "/bad");
    assert(get_directory_entry_info(conn, group_id, dir->id, path, sizeof(path)) == 0);
    assert(!strcmp(path, dir->path));
    rename_entry(conn, dir->id, group_id, "new", "root/entry_repo_test/new");
    rename_entry(conn, dir->id, 99999, "wrong", "root/wrong");
    update_descendant_paths(conn, "/bad", dir->path, group_id);
    update_descendant_paths(conn, "root/entry_repo_test/new", dir->path, group_id);
    assert(get_file_entry_info(conn, file->id, &found, path, sizeof(path)) == 0);
    assert(found == group_id && !strcmp(path, "root/entry_repo_test/new/note.txt"));
    delete_entry(conn, file->id, 99999, &invalid);
    assert(!invalid);
    delete_entry(conn, file->id, group_id, &invalid);
    assert(invalid && invalid->id == file->id && !strcmp(invalid->path, path));
    free(invalid);
    assert(get_file_entry_info(conn, file->id, &found, path, sizeof(path)) == 1);

    // Mô phỏng kết nối không thấy schema, rồi khôi phục trong transaction.
    sql(conn, "SET LOCAL search_path = pg_catalog");
#define NO_SCHEMA(call) do { \
        sql(conn, "SAVEPOINT no_schema"); \
        call; \
        assert(PQtransactionStatus(conn) == PQTRANS_INERROR); \
        sql(conn, "ROLLBACK TO no_schema"); \
        sql(conn, "RELEASE no_schema"); \
    } while (0)
    NO_SCHEMA(get_entries_by_parent(conn, group_id, NULL, &list, &count));
    assert(!list && count == 0);
    NO_SCHEMA(get_parent_dir_entries(conn, dir->id, group_id, &list, &count));
    assert(!list && count == 0);
    NO_SCHEMA(check_duplicate_entry(conn, group_id, NULL, "new", "DIRECTORY", &exists));
    assert(!exists);
    NO_SCHEMA(assert(get_directory_entry_info(conn, group_id, 0, path, sizeof(path)) == -1));
    NO_SCHEMA(assert(get_file_entry_info(conn, file->id, &found, path, sizeof(path)) == -1));
    NO_SCHEMA(insert_entry(conn, "no", "FILE", NULL, user_id, group_id, &invalid));
    assert(!invalid);
    NO_SCHEMA(rename_entry(conn, dir->id, group_id, "no", "root/no"));
    NO_SCHEMA(update_descendant_paths(conn, "root/no", dir->path, group_id));
    NO_SCHEMA(delete_entry(conn, dir->id, group_id, &invalid));
    assert(!invalid);
#undef NO_SCHEMA
    free(file);
    free(dir);
}

int main(void)
{
    assert(unsetenv("PGHOSTADDR") == 0);
    assert(unsetenv("PGSERVICE") == 0);
    PGconn *conn = PQconnectdb("host=/var/run/postgresql dbname=" FS_TEST_DATABASE " connect_timeout=3");
    assert(conn && PQstatus(conn) == CONNECTION_OK && !strcmp(PQdb(conn), FS_TEST_DATABASE));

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
