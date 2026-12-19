#include "../fs_handler_test.h"
#include "../fs_test_dir.h"
#include "../../src/server/db/repository/entry_tree_repo.h"
#include "../../src/server/util/fs_utils.h"
#include <sodium.h>
#include <sys/stat.h>

typedef struct {
    PGconn *conn;
    TestClient *cli;
    const char *cmd;
    char reply[64];
} Move;

static void *move(void *arg)
{
    Move *m = arg;
    dispatch(m->cli, m->conn, m->cmd);
    assert(recv_until_terminator(m->cli->sv[1], m->reply, sizeof(m->reply), "\r\n\r\n") == 0);
    return NULL;
}

static void compare_files(const char *a, const char *b)
{
    FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
    assert(f && g);
    unsigned char x[64], y[64], hx[32], hy[32];
    size_t n = fread(x, 1, sizeof(x), f), m = fread(y, 1, sizeof(y), g);
    assert(n == m && feof(f) && feof(g));
    assert(crypto_hash_sha256(hx, x, n) == 0 && crypto_hash_sha256(hy, y, m) == 0);
    assert(!memcmp(hx, hy, sizeof(hx)));
    assert(fclose(f) == 0 && fclose(g) == 0);
}

int main(void)
{
    PGconn *conn = test_db();
    if (!conn) return 0;
    assert(sodium_init() >= 0);
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "dir_ops");
    assert(mkdir("root", 0700) == 0 && mkdir("root/1", 0700) == 0);
    TestClient cli, other;
    start_client(&cli);
    start_client(&other);
    login_as(&cli, 1);
    login_as(&other, 1);
    cmd_is(&cli, conn, "MKDIR 1 0 a", "240 Directory Created 1");
    cmd_is(&cli, conn, "MKDIR 1 1 b", "240 Directory Created 2");
    cmd_is(&cli, conn, "MKDIR 1 2 c", "240 Directory Created 3");
    cmd_is(&cli, conn, "MKDIR 1 0 dest", "240 Directory Created 4");
    for (int i = 0; i < 20; ++i) {
        char name[32];
        snprintf(name, sizeof(name), "note_%d", i);
        Entry e;
        assert(entry_create(conn, 1, 3, name, "FILE", 1, &e) == 0);
        FILE *f = fopen(e.path, "wb");
        assert(f && fprintf(f, "content %d", i) > 0 && fclose(f) == 0);
    }
    cmd_is(&cli, conn, "RENAME_DIR 1 docs", "241 Directory Renamed");
    Entry *list, *copy;
    int n, copied;
    assert(entry_list_subtree(conn, 1, 1, &list, &n) == 0 && n == 23);
    for (int i = 0; i < n; ++i)
        assert(entry_path_below("root/1/docs", list[i].path) && access(list[i].path, F_OK) == 0);
    cmd_is(&cli, conn, "COPY_DIR 1 1", "532 Invalid Destination");
    cmd_is(&cli, conn, "COPY_DIR 1 3", "532 Invalid Destination");
    cmd_is(&cli, conn, "MOVE_DIR 1 1", "532 Invalid Destination");
    cmd_is(&cli, conn, "MOVE_DIR 1 3", "532 Invalid Destination");
    cmd_is(&cli, conn, "COPY_DIR 1 0", "528 Directory Already Exists");
    cmd_is(&cli, conn, "RENAME_DIR 1 ..", "530 Invalid Directory Name");
    cmd_is(&cli, conn, "RENAME_DIR 1 .upload-no", "530 Invalid Directory Name");
    login_as(&cli, 2);
    cmd_is(&cli, conn, "MOVE_DIR 1 4", "535 Not Group Owner");
    login_as(&cli, 1);

    assert(rename(list[n-1].path, "root/1/hold") == 0);
    cmd_is(&cli, conn, "COPY_DIR 1 4", "500 Server Error");
    assert(rename("root/1/hold", list[n-1].path) == 0);
    assert(entry_children(conn, 1, 4, &copy, &copied) == 0 && copied == 0);
    assert(access("root/1/dest/docs", F_OK) == -1);
    cmd_is(&cli, conn, "RMDIR 1 garbage", "500 Server Error");
    assert(mkdir("root/1/dest/docs", 0700) == 0);
    cmd_is(&cli, conn, "COPY_DIR 1 4", "528 Directory Already Exists");
    assert(rmdir("root/1/dest/docs") == 0);
    sql(conn, "ALTER TABLE entries ADD CONSTRAINT fs_dir_copy CHECK (name <> 'docs' OR parent_id IS NULL)");
    cmd_is(&cli, conn, "COPY_DIR 1 4", "500 Server Error");
    assert(access("root/1/dest/docs", F_OK) == -1);
    sql(conn, "ALTER TABLE entries DROP CONSTRAINT fs_dir_copy");
    assert(rename("root/1/docs", "root/1/hidden") == 0);
    cmd_is(&cli, conn, "COPY_DIR 1 4", "500 Server Error");
    assert(rename("root/1/hidden", "root/1/docs") == 0);
    cmd_is(&cli, conn, "COPY_DIR 1 4", "243 Directory Copied");
    assert(entry_children(conn, 1, 4, &copy, &copied) == 0 && copied == 1);
    long copy_id = copy[0].id;
    free(copy);
    assert(entry_list_subtree(conn, 1, copy_id, &copy, &copied) == 0 && copied == n);
    for (int i = 0; i < n; ++i) {
        assert(copy[i].id != list[i].id && strcmp(copy[i].name, list[i].name) == 0);
        if (i > 2) {
            assert(copy[i].parent_id == copy[2].id);
            compare_files(list[i].path, copy[i].path);
        } else if (i > 0) assert(copy[i].parent_id == copy[i-1].id);
    }
    free(list);
    free(copy);
    cmd_is(&cli, conn, "RMDIR 1", "242 Directory Deleted");
    Entry e;
    assert(entry_get(conn, 3, &e) == ENTRY_MISSING && access("root/1/docs", F_OK) == -1);
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "MOVE_DIR %ld 0", copy_id);
    cmd_is(&cli, conn, cmd, "244 Directory Moved");
    assert(entry_get(conn, copy_id, &e) == 0 && e.parent_id == 0 && !strcmp(e.path, "root/1/docs"));
    assert(access("root/1/docs/b/c/note_0", F_OK) == 0);

    PGconn *conn2 = db_connect();
    assert(conn2);
    char into_dest[64], into_copy[64];
    snprintf(into_dest, sizeof(into_dest), "MOVE_DIR %ld 4", copy_id);
    snprintf(into_copy, sizeof(into_copy), "MOVE_DIR 4 %ld", copy_id);
    Move a = { .conn = conn, .cli = &cli, .cmd = into_dest };
    Move b = { .conn = conn2, .cli = &other, .cmd = into_copy };
    pthread_t t1, t2;
    assert(pthread_create(&t1, NULL, move, &a) == 0 && pthread_create(&t2, NULL, move, &b) == 0);
    assert(pthread_join(t1, NULL) == 0 && pthread_join(t2, NULL) == 0);
    assert((!strcmp(a.reply, "244 Directory Moved") && !strcmp(b.reply, "532 Invalid Destination")) ||
           (!strcmp(b.reply, "244 Directory Moved") && !strcmp(a.reply, "532 Invalid Destination")));
    assert(entry_get(conn, 4, &e) == 0 && access(e.path, F_OK) == 0);
    assert(entry_get(conn, copy_id, &e) == 0 && access(e.path, F_OK) == 0);
    db_disconnect(conn2);
    stop_client(&other);
    stop_client(&cli);
    db_disconnect(conn);
    assert(fs_remove_tree("root/1") == 0 && rmdir("root") == 0);
    fs_test_rmdir(tmp);
    puts("PASS: test_fs_dir_ops");
}
