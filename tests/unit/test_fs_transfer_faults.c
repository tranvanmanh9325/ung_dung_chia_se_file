#include "../fs_transfer_test.h"
#include "../fs_test_dir.h"
#include "../../src/server/handlers/file_handlers.h"
#include "../../src/server/db/repository/entry_tree_repo.h"
#include "../../src/server/util/fs_utils.h"
#include <errno.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

pthread_mutex_t session_mutex = PTHREAD_MUTEX_INITIALIZER;

enum { VOL = 1, OPT, CLOSE, RECV, SEND, INSERT, MISSING_TEMP, NO_PEER };
static int fault, fault_errno;

int __real_statvfs64(const char *path, struct statvfs *vfs);
int __real_setsockopt(int fd, int level, int option, const void *val, socklen_t len);
int __real_fclose(FILE *f);
int __real_recv_file(int fd, const char *path, size_t n);
int __real_send_file(int fd, const char *path, size_t n);
int __real_entry_create(PGconn *conn, long group, long parent, const char *name,
                        const char *type, long user, Entry *out);

int __wrap_statvfs64(const char *path, struct statvfs *vfs)
{
    if (fault != VOL) return __real_statvfs64(path, vfs);
    errno = EIO;
    return -1;
}

int __wrap_setsockopt(int fd, int level, int option, const void *val, socklen_t len)
{
    if (level == SOL_SOCKET && (option == SO_RCVTIMEO || option == SO_SNDTIMEO) &&
        len == sizeof(struct timeval) && ((const struct timeval *)val)->tv_sec == 60) {
        struct sockaddr_in peer;
        socklen_t size = sizeof(peer);
        bool connected = getpeername(fd, (struct sockaddr *)&peer, &size) == 0;
        if (fault == OPT && connected) {
            errno = EBADF;
            return -1;
        }
        if (fault == NO_PEER && !connected) {
            const struct timeval short_wait = { .tv_usec = 25000 };
            return __real_setsockopt(fd, level, option, &short_wait, sizeof(short_wait));
        }
    }
    return __real_setsockopt(fd, level, option, val, len);
}

int __wrap_fclose(FILE *f)
{
    int rc = __real_fclose(f);
    if (fault != CLOSE) return rc;
    errno = ENOSPC;
    return EOF;
}

int __wrap_recv_file(int fd, const char *path, size_t n)
{
    if (fault == MISSING_TEMP) return unlink(path);
    if (fault != RECV) return __real_recv_file(fd, path, n);
    errno = fault_errno;
    return -1;
}

int __wrap_send_file(int fd, const char *path, size_t n)
{
    if (fault != SEND) return __real_send_file(fd, path, n);
    errno = EAGAIN;
    return -1;
}

int __wrap_entry_create(PGconn *conn, long group, long parent, const char *name,
                        const char *type, long user, Entry *out)
{
    if (fault != INSERT) return __real_entry_create(conn, group, parent, name, type, user, out);
    return ENTRY_UNIQUE;
}

static void upload_is(PGconn *conn, size_t n, bool started, const char *reply)
{
    TestClient cli;
    start_transfer_client(&cli);
    login_as(&cli, 1);
    TransferCall call = { .cli = &cli, .conn = conn, .upload = "fault", .value = (long)n };
    pthread_t thread;
    assert(pthread_create(&thread, NULL, run_transfer, &call) == 0);
    int data = -1;
    if (fault == NO_PEER) {
        int port = passive_port(cli.sv[1]);
        assert(port > 0);
    } else if (started || fault == OPT) {
        data = open_test_data(cli.sv[1]);
        assert(data >= 0);
    }
    if (started) {
        char start[64];
        snprintf(start, sizeof(start), "261 Transfer Started %zu", n);
        reply_is(&cli, "260 Transfer Ready");
        reply_is(&cli, start);
    }
    reply_is(&cli, reply);
    assert(pthread_join(thread, NULL) == 0);
    if (data >= 0) assert(close(data) == 0);
    stop_client(&cli);
    assert(access("root/1/fault", F_OK) == -1);
}

int main(void)
{
    PGconn *conn = test_db();
    if (!conn) return 0;
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "fault");
    assert(mkdir("root", 0700) == 0 && mkdir("root/1", 0700) == 0);
    upload_is(NULL, 0, false, "500 Server Error");
    fault = VOL;
    upload_is(conn, 0, false, "404 Storage Temporarily Unavailable");
    fault = CLOSE;
    upload_is(conn, 0, true, "540 Insufficient Storage");
    fault = OPT;
    upload_is(conn, 0, false, "500 Server Error");
    fault = NO_PEER;
    upload_is(conn, 0, false, "406 Transfer Timeout");
    fault = RECV;
    fault_errno = ENOSPC;
    upload_is(conn, 1, true, "540 Insufficient Storage");
    fault_errno = EAGAIN;
    upload_is(conn, 1, true, "406 Transfer Timeout");
    fault = INSERT;
    upload_is(conn, 0, true, "527 File Already Exists");
    fault = MISSING_TEMP;
    upload_is(conn, 0, true, "500 Server Error");
    fault = 0;
    if (chmod("root/1", 0000) == 0) {
        if (access("root/1", X_OK) < 0) upload_is(conn, 0, false, "500 Server Error");
        else puts("SKIP: quyền chmod 0000 không được áp dụng");
        assert(chmod("root/1", 0700) == 0);
    } else {
        puts("SKIP: hệ thống tệp không hỗ trợ chmod 0000");
    }
    bool taken;
    assert(entry_name_taken(conn, 1, 0, "fault", &taken) == 0 && !taken);

    TestClient cli;
    start_transfer_client(&cli);
    login_as(&cli, 1);
    Entry entry;
    assert(entry_create(conn, 1, 0, "file", "FILE", 1, &entry) == 0);
    handle_download_file(cli.sv[0], &cli.head, NULL, entry.id);
    reply_is(&cli, "500 Server Error");
    handle_download_file(cli.sv[0], &cli.head, conn, entry.id);
    reply_is(&cli, "525 File Not Found");
    FILE *f = fopen("root/1/file", "wb");
    assert(f && fputc('x', f) == 'x' && fclose(f) == 0);
    sql(conn, "SET search_path TO pg_catalog");
    upload_is(conn, 0, false, "500 Server Error");
    handle_download_file(cli.sv[0], &cli.head, conn, entry.id);
    reply_is(&cli, "500 Server Error");
    sql(conn, "RESET search_path");

    sql(conn, "BEGIN");
    sql(conn, "ALTER TABLE users_groups RENAME TO fs_test_no_members");
    upload_is(conn, 0, false, "500 Server Error");
    sql(conn, "ROLLBACK");
    sql(conn, "BEGIN");
    sql(conn, "ALTER TABLE users_groups RENAME TO fs_test_no_members");
    handle_download_file(cli.sv[0], &cli.head, conn, entry.id);
    reply_is(&cli, "500 Server Error");
    sql(conn, "ROLLBACK");
    fault = OPT;
    TransferCall call = { .cli = &cli, .conn = conn, .value = entry.id };
    pthread_t thread;
    assert(pthread_create(&thread, NULL, run_transfer, &call) == 0);
    int data = open_test_data(cli.sv[1]);
    assert(data >= 0);
    reply_is(&cli, "500 Server Error");
    assert(pthread_join(thread, NULL) == 0 && close(data) == 0);
    fault = SEND;
    assert(pthread_create(&thread, NULL, run_transfer, &call) == 0);
    data = open_test_data(cli.sv[1]);
    assert(data >= 0);
    reply_is(&cli, "260 Transfer Ready");
    reply_is(&cli, "261 Transfer Started 1");
    reply_is(&cli, "406 Transfer Timeout");
    assert(pthread_join(thread, NULL) == 0 && close(data) == 0);
    stop_client(&cli);
    db_disconnect(conn);
    assert(fs_remove_tree("root/1") == 0 && rmdir("root") == 0);
    fs_test_rmdir(tmp);
    puts("PASS: test_fs_transfer_faults");
}
