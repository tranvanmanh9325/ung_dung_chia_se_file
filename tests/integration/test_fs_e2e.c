#include "../fs_db.h"
#include "../fs_test_dir.h"
#include "../fs_tcp.h"
#include "../../src/server/util/fs_utils.h"
#include <dirent.h>
#include <sodium.h>
#include <time.h>

static long entry_id(PGconn *conn, const char *path)
{
    const char *arg[] = {path};
    PGresult *r;
    assert(db_execute(conn, "SELECT id FROM entries WHERE path=$1", 1, arg, &r) == DB_EXECUTE_SUCCESS);
    assert(PQntuples(r) == 1);
    long id = atol(PQgetvalue(r, 0, 0));
    PQclear(r);
    return id;
}

static void expect_upload(int fd, const char *cmd, const char *data)
{
    tcp_send(fd, cmd);
    int channel = open_test_data(fd);
    assert(channel >= 0);
    tcp_expect(fd, "260 Transfer Ready");
    char started[64];
    snprintf(started, sizeof(started), "261 Transfer Started %zu", strlen(data));
    tcp_expect(fd, started);
    assert(send_all(channel, data, strlen(data)) == 0 && close(channel) == 0);
    tcp_expect(fd, "252 File Upload Successful");
}

static void expect_download(int fd, long id, const char *data)
{
    char cmd[64], buf[64];
    snprintf(cmd, sizeof(cmd), "DOWNLOAD %ld", id);
    tcp_send(fd, cmd);
    int channel = open_test_data(fd);
    assert(channel >= 0);
    tcp_expect(fd, "260 Transfer Ready");
    snprintf(cmd, sizeof(cmd), "261 Transfer Started %zu", strlen(data));
    tcp_expect(fd, cmd);
    size_t n = strlen(data);
    assert(n < sizeof(buf) && recv_all(channel, buf, n) == 0);
    assert(!memcmp(buf, data, n) && recv(channel, buf, 1, 0) == 0);
    assert(close(channel) == 0);
    tcp_expect(fd, "253 File Download Successful");
}

static void command(int fd, const char *verb, long id, const char *arg, const char *reply)
{
    char buf[128];
    snprintf(buf, sizeof(buf), "%s %ld%s%s", verb, id, arg ? " " : "", arg ? arg : "");
    tcp_send(fd, buf);
    tcp_expect(fd, reply);
}

static void check_hash(const char *path, const char *data)
{
    unsigned char bytes[32], actual[32], expected[32];
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t n = fread(bytes, 1, sizeof(bytes), f);
    assert(feof(f) && fclose(f) == 0 && n == strlen(data));
    assert(crypto_hash_sha256(actual, bytes, n) == 0);
    assert(crypto_hash_sha256(expected, (const unsigned char *)data, n) == 0);
    assert(memcmp(actual, expected, sizeof(actual)) == 0);
}

static int start_upload(int fd, const char *name)
{
    char line[128];
    snprintf(line, sizeof(line), "UPLOAD 3 0 %s 3", name);
    tcp_send(fd, line);
    int channel = open_test_data(fd);
    assert(channel >= 0);
    tcp_expect(fd, "260 Transfer Ready");
    tcp_expect(fd, "261 Transfer Started 3");
    return channel;
}

static void upload_races(PGconn *conn, int owner, int member)
{
    assert(sodium_init() >= 0);
    expect_upload(owner, "UPLOAD 3 0 source 3", "old");
    long source = entry_id(conn, "root/3/source");
    int channel = start_upload(member, "a");
    assert(send_all(channel, "n", 1) == 0);
    command(owner, "RENAME", source, "a", "245 File Renamed");
    assert(send_all(channel, "ew", 2) == 0 && close(channel) == 0);
    tcp_expect(member, "527 File Already Exists");
    assert(entry_id(conn, "root/3/a") == source);
    check_hash("root/3/a", "old");
    assert(access("root/3/source", F_OK) < 0);

    int first = start_upload(owner, "same");
    int second = start_upload(member, "same");
    assert(send_all(first, "one", 3) == 0 && send_all(second, "two", 3) == 0);
    assert(close(first) == 0 && close(second) == 0);
    char a[64], b[64];
    assert(recv_until_terminator(owner, a, sizeof(a), "\r\n\r\n") == 0);
    assert(recv_until_terminator(member, b, sizeof(b), "\r\n\r\n") == 0);
    const char *winner = "one";
    if (strcmp(a, "252 File Upload Successful") == 0) {
        assert(strcmp(b, "527 File Already Exists") == 0);
    } else {
        assert(strcmp(a, "527 File Already Exists") == 0);
        assert(strcmp(b, "252 File Upload Successful") == 0);
        winner = "two";
    }
    assert(entry_id(conn, "root/3/same") > 0);
    check_hash("root/3/same", winner);
}

static void case_collision(int fd)
{
    const char *base = getenv("FS_TEST_DIR");
    if (!base || strncmp(base, "/mnt/d/", 7)) return;
    expect_upload(fd, "UPLOAD 3 0 a.txt 3", "abc");
    assert(access("root/3/A.txt", F_OK) == 0);
    tcp_send(fd, "UPLOAD 3 0 A.txt 3");
    tcp_expect(fd, "527 File Already Exists");
    tcp_send(fd, "MKDIR 3 0 A.txt");
    tcp_expect(fd, "528 Directory Already Exists");
    check_hash("root/3/a.txt", "abc");
    puts("PASS: va chạm A.txt/a.txt trên /mnt/d");
}

static int check_single_session(unsigned short port, int owner)
{
    int next = connect_test_server(port);
    assert(next >= 0);
    tcp_login(next, "owner");
    tcp_expect(next, "514 Already Authenticated");

    /* Chờ server dọn session trước khi dùng lại tài khoản. */
    char byte;
    assert(shutdown(owner, SHUT_WR) == 0 && recv(owner, &byte, 1, 0) == 0);
    assert(close(owner) == 0);
    tcp_login_as(next, "owner");
    puts("PASS: single session and login after disconnect");
    return next;
}

int main(void)
{
    PGconn *conn = test_db();
    if (!conn) return 0;
    enable_fixture_login(conn);
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "e2e");
    unsigned short port = start_test_server();
    int owner = connect_test_server(port), member = connect_test_server(port);
    int partial = connect_test_server(port);
    assert(owner >= 0 && member >= 0 && partial >= 0);
    tcp_send(member, "UPLOAD 1 0 prelogin 0");
    tcp_expect(member, "515 User Not Authenticated");
    tcp_send(member, "DOWNLOAD 1");
    tcp_expect(member, "515 User Not Authenticated");
    tcp_login_as(owner, "owner");
    owner = check_single_session(port, owner);
    tcp_login_as(member, "member");
    tcp_send(owner, "UPLOAD 1 0 bad/name 0");
    tcp_expect(owner, "536 File Size Invalid");
    tcp_send(owner, "UPLOAD 1 0 .upload-fake 0");
    tcp_expect(owner, "536 File Size Invalid");
    tcp_send(owner, "UPLOAD 0 0 note 0");
    tcp_expect(owner, "551 Group Not Found");
    tcp_send(owner, "UPLOAD 50 0 note 0");
    tcp_expect(owner, "551 Group Not Found");
    tcp_send(owner, "UPLOAD 2 0 note 0");
    tcp_expect(owner, "515 Group Access Denied");
    tcp_send(owner, "UPLOAD 1 50 note 0");
    tcp_expect(owner, "515 Group Access Denied");
    tcp_send(owner, "UPLOAD 1 0 note 0");
    tcp_expect(owner, "404 Storage Temporarily Unavailable");
    tcp_send(owner, "DOWNLOAD 0");
    tcp_expect(owner, "525 File Not Found");
    tcp_send(owner, "GROUP_CREATE integration");
    tcp_expect(owner, "220 Creation Successful\r\n3");
    sql(conn, "INSERT INTO users_groups VALUES (2,3,false),(3,3,false)");
    tcp_send(member, "GROUP_LIST");
    char result[2048];
    assert(recv_until_terminator(member, result, sizeof(result), "\r\n\r\n") == 0);
    assert(strstr(result, "3|integration|"));

    tcp_send(member, "MKDIR 3 0 docs");
    tcp_expect(member, "240 Directory Created 1");
    tcp_send(owner, "MKDIR 3 1 archive");
    tcp_expect(owner, "240 Directory Created 2");
    expect_upload(member, "UPLOAD 3 1 first.txt 5", "first");
    expect_upload(owner, "UPLOAD 3 2 second.txt 6", "second");
    long first = entry_id(conn, "root/3/docs/first.txt");
    long second = entry_id(conn, "root/3/docs/archive/second.txt");
    expect_download(owner, first, "first");
    expect_download(member, second, "second");
    tcp_send(member, "UPLOAD 3 1 first.txt 5");
    tcp_expect(member, "527 File Already Exists");
    command(owner, "RENAME", first, "renamed.txt", "245 File Renamed");
    command(owner, "COPY", first, "0", "247 File Copied");
    command(owner, "MOVE", first, "2", "248 File Moved");
    command(owner, "DELETE", second, NULL, "246 File Deleted");
    command(owner, "RENAME_DIR", 2, "old", "241 Directory Renamed");
    command(owner, "MOVE_DIR", 2, "0", "244 Directory Moved");
    command(owner, "COPY_DIR", 2, "1", "243 Directory Copied");
    command(owner, "RMDIR", 2, NULL, "242 Directory Deleted");
    long remaining = entry_id(conn, "root/3/docs/old/renamed.txt");
    expect_download(owner, remaining, "first");
    upload_races(conn, owner, member);
    case_collision(owner);
    tcp_login_as(partial, "other");
    int channel = start_upload(partial, "partial");
    assert(send_all(channel, "p", 1) == 0 && close(channel) == 0);
    tcp_expect(partial, "402 Transfer Interrupted");
    if (getenv("FS_TEST_WAIT_PASSIVE")) {
        tcp_send(partial, "UPLOAD 3 0 no_peer 3");
        int passive = passive_port(partial);
        assert(passive > 0);
        struct timespec before, after;
        assert(clock_gettime(CLOCK_MONOTONIC, &before) == 0);
        tcp_expect(partial, "406 Transfer Timeout");
        assert(clock_gettime(CLOCK_MONOTONIC, &after) == 0);
        long seconds = after.tv_sec - before.tv_sec;
        assert(seconds >= 59 && seconds < 90);
        assert(connect_test_server((unsigned short)passive) < 0);
        printf("PASS: passive listener timeout after %ld s\n", seconds);
    }
    tcp_send(partial, "LIST 3 99999");
    tcp_expect(partial, "526 Directory Not Found");
    DIR *dir = opendir("root/3");
    assert(dir);
    struct dirent *file;
    while ((file = readdir(dir)) != NULL) assert(strncmp(file->d_name, ".upload-", 8) != 0);
    assert(closedir(dir) == 0 && access("root/3/partial", F_OK) < 0);
    tcp_send(owner, "GROUP_REMOVE 3 2");
    tcp_expect(owner, "228 Member Removed");
    tcp_send(member, "LIST 3 0");
    tcp_expect(member, "515 Group Access Denied");
    command(member, "DOWNLOAD", remaining, NULL, "515 Group Access Denied");
    tcp_send(member, "GROUP_LIST");
    assert(recv_until_terminator(member, result, sizeof(result), "\r\n\r\n") == 0);
    assert(strstr(result, "integration") == NULL);

    close(owner);
    close(member);
    close(partial);
    stop_test_server();
    db_disconnect(conn);
    assert(fs_remove_tree("root/3") == 0 && rmdir("root") == 0);
    assert(unlink("server-test.log") == 0);
    fs_test_rmdir(tmp);
    puts("PASS: test_fs_e2e");
}
