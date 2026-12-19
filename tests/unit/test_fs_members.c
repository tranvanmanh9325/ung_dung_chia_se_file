#include "../fs_handler_test.h"
#include "../../src/server/db/repository/group_repo.h"

int main(void)
{
    PGconn *conn = test_db();
    if (!conn) return 0;
    TestClient cli;
    start_client(&cli);
    cmd_is(&cli, conn, "GROUP_REMOVE 1 2", "515 User Not Authenticated");
    login_as(&cli, 2);
    cmd_is(&cli, conn, "GROUP_REMOVE 1 1", "516 Not Group Owner");
    login_as(&cli, 1);
    cmd_is(&cli, conn, "GROUP_REMOVE 7 2", "551 Group Not Found");
    cmd_is(&cli, conn, "GROUP_REMOVE 1 3", "519 Group Member Not Found");
    cmd_is(&cli, conn, "GROUP_REMOVE 1 1", "521 Cannot Remove Owner");
    cmd_is(&cli, conn, "GROUP_REMOVE 1 2 extra", "500 Server Error");
    cmd_is(&cli, NULL, "GROUP_REMOVE 1 2", "500 Server Error");
    cmd_is(&cli, conn, "GROUP_REMOVE 1 2", "228 Member Removed");
    bool member;
    assert(check_group_member(conn, 1, 2, &member) == 0 && !member);
    stop_client(&cli);
    db_disconnect(conn);
    puts("PASS: test_fs_members");
}
