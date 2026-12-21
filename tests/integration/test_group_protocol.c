#include "../fs_tcp.h"
#include "../fs_test_dir.h"
#include "../../src/server/util/fs_utils.h"

static void reply(int fd, const char *cmd, const char *expected)
{
    char buf[1024];
    tcp_send(fd, cmd);
    assert(recv_until_terminator(fd, buf, sizeof(buf), "\r\n\r\n") == 0);
    if (strcmp(buf, expected)) fprintf(stderr, "%s -> %s (chờ %s)\n", cmd, buf, expected);
    assert(!strcmp(buf, expected));
}

static void row(PGconn *db, const char *query, const char *expected)
{
    PGresult *res = PQexec(db, query);
    assert(PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) == 1);
    assert(!strcmp(PQgetvalue(res, 0, 0), expected));
    PQclear(res);
}

static void invalid_commands(int fd)
{
    const char *bad[] = {"", "LOGIN a b c", "REGISTER a b c", "LOGOUT extra",
        "WHOAMI extra", "CHANGE_USERNAME a b", "CHANGE_PASSWORD a b c",
        "GROUP_LIST extra", "GROUP_CREATE x y", "GROUP_LEAVE", "SEARCH_GROUP",
        "MEMBER_LIST", "GROUP_JOIN", "REQUEST_LIST", "REQUEST_PROCESS",
        "INVITE", "INVITE_PROCESS", "INVITE_LIST extra", "UPLOAD x", "DOWNLOAD x"};
    for (size_t i = 0; i < sizeof(bad)/sizeof(*bad); ++i) reply(fd, bad[i], "500 Server Error");
    reply(fd, "GROUP_CREATE", "550 Group Name Missing");
    reply(fd, "LOGIN", "512 Username Missing");
    reply(fd, "LOGIN owner", "513 Password Missing");
    reply(fd, "CHANGE_USERNAME", "512 Username Missing");
    reply(fd, "CHANGE_PASSWORD", "513 Password Missing");
    const char *locked[] = {"GROUP_LIST", "GROUP_CREATE g", "SEARCH_GROUP g",
        "GROUP_LEAVE 1", "MEMBER_LIST 1", "GROUP_JOIN 1", "REQUEST_LIST 1",
        "REQUEST_PROCESS 1 2 ACCEPT", "INVITE 1 3", "INVITE_LIST", "INVITE_PROCESS 1 ACCEPT",
        "CHANGE_USERNAME new", "CHANGE_PASSWORD new", "DOWNLOAD 1"};
    for (size_t i = 0; i < sizeof(locked)/sizeof(*locked); ++i)
        reply(fd, locked[i], "515 User Not Authenticated");
}

static void group_policy(PGconn *db, int owner, int member, int guest)
{
    const char *missing[] = {"GROUP_LEAVE 99", "MEMBER_LIST 99", "GROUP_JOIN 99",
        "REQUEST_LIST 99", "REQUEST_PROCESS 99 2 ACCEPT", "INVITE 99 3", "INVITE_PROCESS 99 ACCEPT"};
    for (size_t i = 0; i < sizeof(missing)/sizeof(*missing); ++i)
        reply(owner, missing[i], "551 Group Not Found");
    reply(owner, "GROUP_LEAVE 1", "520 Cannot Leave Owned Group");
    reply(guest, "GROUP_LEAVE 1", "515 Group Access Denied");
    reply(guest, "MEMBER_LIST 1", "515 Group Access Denied");
    reply(member, "GROUP_JOIN 1", "552 Group Already Joined");
    reply(member, "REQUEST_LIST 1", "516 Permission Denied");
    reply(member, "REQUEST_PROCESS 1 3 ACCEPT", "516 Not Group Owner");
    reply(member, "INVITE 1 3", "516 Not Group Owner");
    reply(owner, "REQUEST_PROCESS 1 0 ACCEPT", "517 Group Request Not Found");
    reply(owner, "REQUEST_PROCESS 1 3 ACCEPT", "517 Group Request Not Found");
    reply(owner, "REQUEST_PROCESS 1 3 UNKNOWN", "500 Server Error");
    reply(owner, "INVITE 1 1", "522 Cannot Invite Self");
    reply(owner, "INVITE 0 3", "500 Server Error");
    reply(owner, "INVITE 1 2", "552 Group Already Joined");
    reply(owner, "INVITE 1 99", "500 Server Error");
    reply(guest, "INVITE_PROCESS 1 ACCEPT", "518 Group Invite Not Found");
    reply(guest, "INVITE_PROCESS 1 UNKNOWN", "500 Server Error");
    reply(guest, "GROUP_JOIN 1", "221 Request Sent");
    reply(guest, "GROUP_JOIN 1", "553 Group Request Existed");
    reply(owner, "REQUEST_PROCESS 1 3 REJECT", "223 Request Processed");
    row(db, "SELECT status FROM requests WHERE group_id=1 AND requester_id=3", "REJECTED");
    reply(owner, "INVITE 1 3", "222 Invite Sent");
    reply(owner, "INVITE 1 3", "554 Group Invite Existed");
    reply(guest, "INVITE_PROCESS 1 REJECT", "224 Invite Processed");
    row(db, "SELECT status FROM invites WHERE group_id=1 AND invitee_id=3", "REJECTED");
    row(db, "SELECT count(*) FROM users_groups WHERE group_id=1 AND user_id=3", "0");
}

static void account_policy(PGconn *db, int owner)
{
    reply(owner, "REGISTER owner " FS_TEST_PASSWORD, "510 User Existed");
    reply(owner, "CHANGE_USERNAME member", "516 Username Already Taken");
    reply(owner, "CHANGE_PASSWORD wrong-old fresh-pass", "511 Authentication Failed");
    reply(owner, "CHANGE_PASSWORD fresh-pass", "215 Password Changed");
    reply(owner, "LOGOUT", "212 Logout Successful");
    reply(owner, "LOGIN owner " FS_TEST_PASSWORD, "511 Authentication Failed");
    reply(owner, "LOGIN owner fresh-pass", "211 Login Successful");
    row(db, "SELECT (last_login_at IS NOT NULL)::text FROM users WHERE id=1", "true");
}

int main(void)
{
    PGconn *db = test_db();
    enable_fixture_login(db);
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "group_protocol");
    unsigned short port = start_test_server();
    int owner = connect_test_server(port), member = connect_test_server(port);
    int guest = connect_test_server(port);
    assert(owner >= 0 && member >= 0 && guest >= 0);
    invalid_commands(owner);
    tcp_login_as(owner, "owner");
    tcp_login_as(member, "member");
    tcp_login_as(guest, "other");
    group_policy(db, owner, member, guest);
    account_policy(db, owner);

    // Đường dẫn gốc bị chiếm, nhóm vừa thêm phải được rollback.
    FILE *file = fopen("root", "w");
    assert(file && fclose(file) == 0);
    reply(owner, "GROUP_CREATE cannot_store", "500 Server Error");
    row(db, "SELECT count(*) FROM groups WHERE name='cannot_store'", "0");
    assert(unlink("root") == 0);
    assert(close(owner) == 0 && close(member) == 0 && close(guest) == 0);
    stop_test_server();
    db_disconnect(db);
    assert(unlink("server-test.log") == 0);
    fs_test_rmdir(tmp);
    puts("PASS: test_group_protocol");
}
