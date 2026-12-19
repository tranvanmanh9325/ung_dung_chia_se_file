#include "../fs_handler_test.h"
#include "../fs_test_dir.h"
#include "../../src/server/db/repository/entry_tree_repo.h"
#include "../../src/server/util/fs_utils.h"
#include <sys/stat.h>

int main(void)
{
    PGconn *conn = test_db();
    if (!conn) return 0;
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "dir");
    assert(mkdir("root", 0700) == 0 && mkdir("root/1", 0700) == 0);
    TestClient cli;
    start_client(&cli);
    cmd_is(&cli, conn, "LIST 1 0", "515 User Not Authenticated");
    login_as(&cli, 3);
    cmd_is(&cli, conn, "LIST 1 0", "515 Group Access Denied");
    login_as(&cli, 2);
    cmd_is(&cli, conn, "LIST 1 0", "249 Directory Listed");
    cmd_is(&cli, conn, "LIST 9 0", "551 Group Not Found");
    cmd_is(&cli, conn, "MKDIR 1 0 first", "240 Directory Created 1");
    cmd_is(&cli, conn, "MKDIR 1 1 second", "240 Directory Created 2");
    cmd_is(&cli, conn, "MKDIR 1 2 third", "240 Directory Created 3");
    assert(access("root/1/first/second/third", F_OK) == 0);
    cmd_is(&cli, conn, "MKDIR 1 0 ..", "530 Invalid Directory Name");
    cmd_is(&cli, conn, "MKDIR 1 0 .copy-no", "530 Invalid Directory Name");
    cmd_is(&cli, conn, "MKDIR 1 0 a/b", "530 Invalid Directory Name");
    cmd_is(&cli, conn, "MKDIR 1 0", "530 Invalid Directory Name");
    char cmd[320];
    snprintf(cmd, sizeof(cmd), "MKDIR 1 0 %0256d", 1);
    cmd_is(&cli, conn, cmd, "530 Invalid Directory Name");
    assert(entry_create(conn, 2, 0, "foreign", "DIRECTORY", 3, NULL) == 0);
    cmd_is(&cli, conn, "LIST 1 4", "526 Directory Not Found");
    cmd_is(&cli, conn, "MKDIR 1 4 x", "526 Directory Not Found");
    sql(conn, "INSERT INTO entries(name,type,path,uploader_id,group_id,parent_id) "
              "SELECT 'f'||i,'FILE','root/1/first/second/third/f'||i,1,1,3 FROM generate_series(1,500) i");
    cmd_is(&cli, conn, "MKDIR 1 3 f1", "528 Directory Already Exists");
    dispatch(&cli, conn, "LIST 1 3");
    char header[sizeof("249 Directory Listed\r\n")];
    assert(recv_all(cli.sv[1], header, sizeof(header) - 1) == 0);
    header[sizeof(header) - 1] = '\0';
    assert(strcmp(header, "249 Directory Listed\r\n") == 0);
    for (int i = 0; i < 500; ++i) {
        char row[512];
        assert(recv_until_terminator(cli.sv[1], row, sizeof(row), "\r\n") == 0);
        assert(strstr(row, "|FILE|0|"));
    }
    assert(recv_all(cli.sv[1], header, 2) == 0 && !memcmp(header, "\r\n", 2));
    cmd_is(&cli, NULL, "LIST 1 0", "500 Server Error");
    assert(mkdir("root/1/on_disk", 0700) == 0);
    cmd_is(&cli, conn, "MKDIR 1 0 on_disk", "528 Directory Already Exists");
    bool taken;
    assert(entry_name_taken(conn, 1, 0, "on_disk", &taken) == 0 && !taken);
    stop_client(&cli);
    db_disconnect(conn);
    assert(fs_remove_tree("root/1") == 0 && rmdir("root") == 0);
    fs_test_rmdir(tmp);
    puts("PASS: test_fs_dir");
}
