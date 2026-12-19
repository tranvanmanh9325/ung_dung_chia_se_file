#include "../fs_db.h"
#include "../../src/server/db/repository/entry_tree_repo.h"
#include "../../src/server/util/fs_utils.h"

int main(void)
{
    PGconn *conn = test_db();
    if (!conn) return 0;
    Entry dir, file, got, *list;
    bool taken;
    int n;
    assert(entry_get(NULL, 1, &got) == ENTRY_ERROR);
    assert(entry_get(conn, 1, &got) == ENTRY_MISSING);
    assert(entry_children(conn, 1, 0, &list, &n) == 0 && !list && n == 0);
    assert(entry_create(conn, 1, 0, "docs", "DIRECTORY", 1, &dir) == 0);
    assert(entry_create(conn, 1, dir.id, "a.txt", "FILE", 1, &file) == 0);
    assert(file.parent_id == dir.id && strcmp(file.path, "root/1/docs/a.txt") == 0);
    assert(entry_create(conn, 2, dir.id, "bad", "FILE", 3, NULL) == ENTRY_MISSING);
    assert(entry_create(conn, 1, file.id, "bad", "FILE", 1, NULL) == ENTRY_MISSING);
    assert(entry_create(conn, 1, 0, "docs", "FILE", 1, NULL) == ENTRY_UNIQUE);
    assert(entry_name_taken(conn, 1, 0, "docs", &taken) == 0 && taken);
    assert(entry_name_taken(conn, 1, 0, "a.txt", &taken) == 0 && !taken);
    assert(entry_list_subtree(conn, 1, dir.id, &list, &n) == 0 && n == 2);
    assert(list[0].id == dir.id && list[1].id == file.id);
    free(list);
    assert(fs_tx_begin(conn) == 0);
    assert(entry_rename(conn, dir.id, 1, "new", "root/1/new") == 0);
    assert(entry_update_descendants(conn, 1, dir.path, "root/1/new") == 0);
    assert(entry_get(conn, file.id, &got) == 0 && strcmp(got.path, "root/1/new/a.txt") == 0);
    assert(fs_tx_commit(conn) == 0);
    assert(fs_tx_begin(conn) == 0);
    assert(entry_move(conn, file.id, 1, 0, "root/1/a.txt") == 0);
    assert(fs_tx_rollback(conn) == 0);
    assert(entry_get(conn, file.id, &got) == 0 && got.parent_id == dir.id);
    assert(entry_delete(conn, dir.id, 1) == 0);
    assert(entry_get(conn, file.id, &got) == ENTRY_MISSING);
    db_disconnect(conn);
    puts("PASS: test_fs_entry_tree_repo");
}
