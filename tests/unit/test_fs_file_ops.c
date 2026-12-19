#include "../fs_transfer_test.h"
#include "../fs_test_dir.h"
#include "../../src/server/handlers/file_handlers.h"
#include "../../src/server/db/repository/entry_tree_repo.h"
#include "../../src/server/util/fs_utils.h"
#include <sodium.h>
#include <sys/stat.h>

pthread_mutex_t session_mutex = PTHREAD_MUTEX_INITIALIZER;

static void hash(const char *path, unsigned char *digest)
{
    FILE *f = fopen(path, "rb");
    assert(f);
    crypto_hash_sha256_state state;
    assert(crypto_hash_sha256_init(&state) == 0);
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)))
        assert(crypto_hash_sha256_update(&state, buf, n) == 0);
    assert(!ferror(f) && fclose(f) == 0);
    assert(crypto_hash_sha256_final(&state, digest) == 0);
}

int main(void)
{
    PGconn *conn = test_db();
    if (!conn) return 0;
    assert(sodium_init() >= 0);
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "file");
    assert(mkdir("root", 0700) == 0 && mkdir("root/1", 0700) == 0);
    assert(mkdir("root/1/dest", 0700) == 0);
    Entry e;
    assert(entry_create(conn, 1, 0, "a", "FILE", 1, &e) == 0 && e.id == 1);
    assert(entry_create(conn, 1, 0, "dest", "DIRECTORY", 1, NULL) == 0);
    assert(entry_create(conn, 2, 0, "foreign", "DIRECTORY", 3, NULL) == 0);
    assert(entry_create(conn, 1, 0, "large", "FILE", 1, NULL) == 0);
    assert(entry_create(conn, 1, 0, "absent", "DIRECTORY", 1, NULL) == 0);
    FILE *f = fopen("root/1/a", "wb");
    assert(f && fputs("abc", f) >= 0 && fclose(f) == 0);
    f = fopen("root/1/large", "wb");
    assert(f);
    unsigned char buf[65536] = {42};
    for (int i = 0; i < 320; ++i) assert(fwrite(buf, 1, sizeof(buf), f) == sizeof(buf));
    assert(fclose(f) == 0);

    TestClient cli;
    start_transfer_client(&cli);
    login_as(&cli, 2);
    cmd_is(&cli, conn, "RENAME 1 b", "535 Not Group Owner");
    cmd_is(&cli, conn, "DELETE 1", "535 Not Group Owner");
    cmd_is(&cli, conn, "COPY 1 2", "535 Not Group Owner");
    cmd_is(&cli, conn, "MOVE 1 2", "535 Not Group Owner");
    login_as(&cli, 1);
    cmd_is(&cli, conn, "RENAME 1 ../x", "529 Invalid File Name");
    cmd_is(&cli, conn, "RENAME 1 .trash-no", "529 Invalid File Name");
    cmd_is(&cli, conn, "RENAME 1 large", "527 File Already Exists");
    cmd_is(&cli, conn, "COPY 1 1", "526 Directory Not Found");
    cmd_is(&cli, conn, "COPY 1 3", "526 Directory Not Found");
    cmd_is(&cli, conn, "DELETE 2", "525 File Not Found");
    cmd_is(&cli, conn, "COPY 1 0", "527 File Already Exists");
    cmd_is(&cli, conn, "DELETE 1 garbage", "500 Server Error");
    assert(mkdir("root/1/on_disk", 0700) == 0);
    cmd_is(&cli, conn, "RENAME 1 on_disk", "527 File Already Exists");
    assert(rmdir("root/1/on_disk") == 0);
    sql(conn, "ALTER TABLE entries ADD CONSTRAINT fs_test_name CHECK (name <> 'blocked')");
    cmd_is(&cli, conn, "RENAME 1 blocked", "500 Server Error");
    assert(access("root/1/a", F_OK) == 0 && access("root/1/blocked", F_OK) == -1);
    sql(conn, "ALTER TABLE entries DROP CONSTRAINT fs_test_name");
    sql(conn, "ALTER TABLE entries ADD CONSTRAINT fs_test_copy CHECK (name <> 'a' OR parent_id IS NULL)");
    cmd_is(&cli, conn, "COPY 1 2", "500 Server Error");
    assert(access("root/1/dest/a", F_OK) == -1);
    sql(conn, "ALTER TABLE entries DROP CONSTRAINT fs_test_copy");
    sql(conn, "CREATE TABLE fs_test_ref (id bigint REFERENCES entries(id) ON DELETE RESTRICT)");
    sql(conn, "INSERT INTO fs_test_ref VALUES (1)");
    cmd_is(&cli, conn, "DELETE 1", "500 Server Error");
    assert(access("root/1/a", F_OK) == 0 && entry_get(conn, 1, &e) == 0);
    sql(conn, "DROP TABLE fs_test_ref");
    cmd_is(&cli, conn, "COPY 4 5", "500 Server Error");
    bool taken;
    assert(entry_name_taken(conn, 1, 5, "large", &taken) == 0 && !taken);
    cmd_is(&cli, conn, "COPY 4 2", "247 File Copied");
    unsigned char original[32], copied[32];
    hash("root/1/large", original);
    hash("root/1/dest/large", copied);
    assert(memcmp(original, copied, sizeof(original)) == 0);
    cmd_is(&cli, conn, "RENAME 1 b", "245 File Renamed");
    sql(conn, "ALTER TABLE entries ADD CONSTRAINT fs_test_move CHECK (name <> 'b' OR parent_id IS NULL)");
    cmd_is(&cli, conn, "MOVE 1 2", "500 Server Error");
    assert(access("root/1/b", F_OK) == 0 && access("root/1/dest/b", F_OK) == -1);
    sql(conn, "ALTER TABLE entries DROP CONSTRAINT fs_test_move");
    cmd_is(&cli, conn, "MOVE 1 2", "248 File Moved");
    assert(entry_get(conn, 1, &e) == 0 && e.parent_id == 2 && !strcmp(e.path, "root/1/dest/b"));
    assert(access("root/1/a", F_OK) == -1 && access("root/1/b", F_OK) == -1);
    TransferCall call = { .cli = &cli, .conn = conn, .value = 1 };
    pthread_t thread;
    assert(pthread_create(&thread, NULL, run_transfer, &call) == 0);
    int data = open_test_data(cli.sv[1]);
    assert(data >= 0);
    reply_is(&cli, "260 Transfer Ready");
    reply_is(&cli, "261 Transfer Started 3");
    char body[3];
    assert(recv_all(data, body, sizeof(body)) == 0 && !memcmp(body, "abc", sizeof(body)));
    assert(recv(data, body, 1, 0) == 0 && close(data) == 0);
    reply_is(&cli, "253 File Download Successful");
    assert(pthread_join(thread, NULL) == 0);
    cmd_is(&cli, conn, "DELETE 1", "246 File Deleted");
    assert(entry_get(conn, 1, &e) == ENTRY_MISSING && access("root/1/dest/b", F_OK) == -1);
    handle_download_file(cli.sv[0], &cli.head, conn, 1);
    reply_is(&cli, "525 File Not Found");
    stop_client(&cli);
    db_disconnect(conn);
    assert(fs_remove_tree("root/1") == 0 && rmdir("root") == 0);
    fs_test_rmdir(tmp);
    puts("PASS: test_fs_file_ops");
}
