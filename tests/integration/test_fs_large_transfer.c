#include "../fs_db.h"
#include "../fs_test_dir.h"
#include "../fs_tcp.h"
#include "../../src/server/util/fs_utils.h"
#include <stdint.h>
#include <sodium.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

typedef struct {
    const char *name;
    size_t size;
    bool sparse;
    int fd;
} Job;

static int transfer_ready(int fd, size_t size)
{
    char line[80];
    int data = open_test_data(fd);
    assert(data >= 0);
    tcp_expect(fd, "260 Transfer Ready");
    snprintf(line, sizeof(line), "261 Transfer Started %zu", size);
    tcp_expect(fd, line);
    return data;
}

static void *round_trip(void *arg)
{
    Job *job = arg;
    int fd = job->fd;
    char line[160];
    snprintf(line, sizeof(line), "UPLOAD 1 0 %s %zu", job->name, job->size);
    tcp_send(fd, line);
    int data = transfer_ready(fd, job->size);
    crypto_hash_sha256_state upload, download;
    assert(!crypto_hash_sha256_init(&upload) && !crypto_hash_sha256_init(&download));
    unsigned char buf[65536] = {0}, sent[32], got[32];
    if (!job->sparse)
        for (size_t i = 0; i < sizeof(buf); ++i) buf[i] = (unsigned char)(i % 251);
    FILE *sparse = NULL;
    if (job->sparse) {
        sparse = tmpfile();
        assert(sparse && ftruncate(fileno(sparse), (off_t)job->size) == 0);
    }
    for (size_t left = job->size; left;) {
        size_t n = left < sizeof(buf) ? left : sizeof(buf);
        if (sparse) assert(fread(buf, 1, n, sparse) == n);
        assert(send_all(data, buf, n) == 0 && crypto_hash_sha256_update(&upload, buf, n) == 0);
        left -= n;
    }
    if (sparse) assert(fclose(sparse) == 0);
    assert(close(data) == 0);
    tcp_expect(fd, "252 File Upload Successful");
    PGconn *conn = db_connect();
    assert(conn);
    const char *p[] = {job->name};
    PGresult *r;
    assert(db_execute(conn, "SELECT id FROM entries WHERE name=$1", 1, p, &r) == DB_EXECUTE_SUCCESS);
    assert(PQntuples(r) == 1);
    snprintf(line, sizeof(line), "DOWNLOAD %s", PQgetvalue(r, 0, 0));
    PQclear(r);
    db_disconnect(conn);
    tcp_send(fd, line);
    data = transfer_ready(fd, job->size);
    for (size_t left = job->size; left;) {
        size_t n = left < sizeof(buf) ? left : sizeof(buf);
        assert(recv_all(data, buf, n) == 0 && crypto_hash_sha256_update(&download, buf, n) == 0);
        left -= n;
    }
    assert(recv(data, buf, 1, 0) == 0 && close(data) == 0);
    tcp_expect(fd, "253 File Download Successful");
    assert(!crypto_hash_sha256_final(&upload, sent) && !crypto_hash_sha256_final(&download, got));
    assert(!memcmp(sent, got, sizeof(sent)));
    printf("PASS: transfer %s %zu bytes SHA-256\n", job->name, job->size);
    return NULL;
}

static long peak_kib(void)
{
    char path[64], line[256];
    snprintf(path, sizeof(path), "/proc/%ld/status", (long)child_server);
    FILE *f = fopen(path, "r");
    assert(f);
    long peak = -1;
    while (fgets(line, sizeof(line), f)) if (sscanf(line, "VmHWM: %ld", &peak) == 1) break;
    assert(fclose(f) == 0);
    return peak;
}

int main(void)
{
    PGconn *conn = test_db();
    if (!conn) return 0;
    enable_fixture_login(conn);
    sql(conn, "INSERT INTO users_groups VALUES (3,1,false)");
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "transfer");
    assert(mkdir("root", 0700) == 0 && mkdir("root/1", 0700) == 0);
    unsigned short port = start_test_server();
    Job empty = { .fd = connect_test_server(port), .name = "empty" };
    Job first = { .fd = connect_test_server(port), .name = "first", .size = 1024UL * 1024 * 1024 };
    Job second = { .fd = connect_test_server(port), .name = "second", .size = 64UL * 1024 * 1024 };
    assert(empty.fd >= 0 && first.fd >= 0 && second.fd >= 0);
    tcp_login_as(empty.fd, "owner");
    tcp_login_as(first.fd, "member");
    tcp_login_as(second.fd, "other");
    long baseline = peak_kib();
    assert(baseline > 0);

    round_trip(&empty);
    bool quick = getenv("FS_FAST_TRANSFER") != NULL;
    if (quick) first.size = second.size = 1024 * 1024;
    pthread_t t1, t2;
    assert(pthread_create(&t1, NULL, round_trip, &first) == 0);
    assert(pthread_create(&t2, NULL, round_trip, &second) == 0);
    assert(pthread_join(t1, NULL) == 0 && pthread_join(t2, NULL) == 0);
    struct statvfs vfs;
    assert(statvfs(".", &vfs) == 0);
    Job big = { .fd = empty.fd, .name = "sparse", .size = 5UL * 1024 * 1024 * 1024, .sparse = true };
    if (quick) puts("SKIP: ca 5 GiB trong lượt đo nhanh");
    else if (vfs.f_bavail > (big.size + 32 * 1024 * 1024) / vfs.f_frsize) round_trip(&big);
    else puts("SKIP: không đủ chỗ cho ca 5 GiB");

    int fd = empty.fd;
    tcp_send(fd, "UPLOAD 1 0 too_big 9223372036854775807");
    tcp_expect(fd, "540 Insufficient Storage");
    tcp_send(fd, "UPLOAD 1 0 partial 100000");
    int data = transfer_ready(fd, 100000);
    assert(send_all(data, "abc", 3) == 0 && close(data) == 0);
    tcp_expect(fd, "402 Transfer Interrupted");
    assert(access("root/1/partial", F_OK) == -1);
    PGresult *r = PQexec(conn, "SELECT id FROM entries WHERE name IN ('partial','too_big')");
    assert(PQresultStatus(r) == PGRES_TUPLES_OK && PQntuples(r) == 0);
    PQclear(r);
    long peak = peak_kib();
    printf("VmHWM: %ld KiB after login, %ld KiB after transfer (+%ld KiB)\n",
           baseline, peak, peak - baseline);
    assert(peak >= baseline && peak - baseline < 64 * 1024);
    stop_test_server();
    assert(close(empty.fd) == 0 && close(first.fd) == 0 && close(second.fd) == 0);
    db_disconnect(conn);
    assert(fs_remove_tree("root/1") == 0 && rmdir("root") == 0);
    assert(unlink("server-test.log") == 0);
    fs_test_rmdir(tmp);
    puts("PASS: test_fs_large_transfer");
}
