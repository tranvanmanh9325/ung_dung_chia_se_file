#include "../fs_db.h"
#include "../fs_test_dir.h"
#include "../fs_tcp.h"
#include "../../src/server/util/fs_utils.h"
#include <sys/stat.h>
#include <time.h>

typedef struct {
    unsigned short port;
    int client, done, errors;
    double elapsed;
    pthread_barrier_t *start;
} Worker;

static double seconds(void)
{
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (double)now.tv_sec + now.tv_nsec / 1e9;
}

static int send_request(int fd, const char *cmd)
{
    char line[192];
    int n = snprintf(line, sizeof(line), "%s\r\n", cmd);
    if (n < 0 || (size_t)n >= sizeof(line)) return -1;
    return send_all(fd, line, (size_t)n);
}

static int request(int fd, const char *cmd, const char *code, char *reply, size_t cap)
{
    if (send_request(fd, cmd) < 0 || recv_until_terminator(fd, reply, cap, "\r\n\r\n") < 0) return -1;
    return strncmp(reply, code, 3) ? -1 : 0;
}

static bool response_is(int fd, const char *expected)
{
    char reply[128];
    return recv_until_terminator(fd, reply, sizeof(reply), "\r\n\r\n") == 0 &&
           strcmp(reply, expected) == 0;
}

static bool transfer(int fd, const char *command, bool upload)
{
    if (send_request(fd, command) < 0) return false;
    int data = open_test_data(fd);
    if (data < 0) return false;
    bool ok = response_is(fd, "260 Transfer Ready") && response_is(fd, "261 Transfer Started 3");
    if (ok && upload) ok = send_all(data, "abc", 3) == 0;
    if (ok && !upload) {
        char body[3];
        ok = recv_all(data, body, sizeof(body)) == 0 &&
             !memcmp(body, "abc", sizeof(body)) && recv(data, body, 1, 0) == 0;
    }
    close(data);
    return ok && response_is(fd, upload ? "252 File Upload Successful" : "253 File Download Successful");
}

static bool run_loop(int fd, Worker *w, int iteration)
{
    char cmd[128], reply[512];
    long dir, file;
    double t = seconds();
    snprintf(cmd, sizeof(cmd), "MKDIR 1 0 load_%d_%d", w->client, iteration);
    if (request(fd, cmd, "240", reply, sizeof(reply)) || sscanf(reply, "240 Directory Created %ld", &dir) != 1)
        return false;
    ++w->done;
    w->elapsed += seconds() - t;

    t = seconds();
    snprintf(cmd, sizeof(cmd), "UPLOAD 1 %ld note 3", dir);
    if (!transfer(fd, cmd, true)) return false;
    ++w->done;
    w->elapsed += seconds() - t;

    t = seconds();
    snprintf(cmd, sizeof(cmd), "LIST 1 %ld", dir);
    if (request(fd, cmd, "249", reply, sizeof(reply)) ||
        sscanf(reply, "249 Directory Listed\r\n%ld", &file) != 1 ||
        !strstr(reply, "|note|FILE|3|")) return false;
    ++w->done;
    w->elapsed += seconds() - t;

    t = seconds();
    snprintf(cmd, sizeof(cmd), "DOWNLOAD %ld", file);
    if (!transfer(fd, cmd, false)) return false;
    ++w->done;
    w->elapsed += seconds() - t;

    t = seconds();
    snprintf(cmd, sizeof(cmd), "RENAME %ld done", file);
    if (request(fd, cmd, "245", reply, sizeof(reply))) return false;
    ++w->done;
    w->elapsed += seconds() - t;

    t = seconds();
    snprintf(cmd, sizeof(cmd), "DELETE %ld", file);
    if (request(fd, cmd, "246", reply, sizeof(reply))) return false;
    ++w->done;
    w->elapsed += seconds() - t;
    return true;
}

static void *worker(void *arg)
{
    Worker *w = arg;
    int fd = connect_test_server(w->port);
    char reply[512];
    bool ready = fd >= 0 && request(fd, "LOGIN 1", "211", reply, sizeof(reply)) == 0;
    pthread_barrier_wait(w->start);
    if (ready) {
        for (int i = 0; i < 5; ++i) {
            if (!run_loop(fd, w, i)) {
                ++w->errors;
                break;
            }
        }
    } else ++w->errors;
    if (fd >= 0) close(fd);
    return NULL;
}

int main(int argc, char **argv)
{
    long n = argc == 2 ? strtol(argv[1], NULL, 10) : 50;
    assert(n > 0 && n <= 80);
    PGconn *conn = test_db();
    if (!conn) return 0;
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "load");
    assert(mkdir("root", 0700) == 0 && mkdir("root/1", 0700) == 0);
    unsigned short port = start_test_server();
    Worker *jobs = calloc((size_t)n, sizeof(*jobs));
    pthread_t *threads = calloc((size_t)n, sizeof(*threads));
    assert(jobs && threads);
    pthread_barrier_t start;
    assert(pthread_barrier_init(&start, NULL, (unsigned)n + 1) == 0);
    for (int i = 0; i < n; ++i) {
        jobs[i] = (Worker){ .port = port, .client = i, .start = &start };
        assert(pthread_create(&threads[i], NULL, worker, &jobs[i]) == 0);
    }
    double begin = seconds();
    pthread_barrier_wait(&start);
    int done = 0, errors = 0;
    double latency = 0;
    for (int i = 0; i < n; ++i) {
        assert(pthread_join(threads[i], NULL) == 0);
        done += jobs[i].done;
        errors += jobs[i].errors;
        latency += jobs[i].elapsed;
    }
    double duration = seconds() - begin;
    printf("clients=%ld ops=%d errors=%d elapsed=%.3fs ops/s=%.1f mean=%.2fms\n",
           n, done, errors, duration, done / duration, done ? latency * 1000 / done : 0);
    assert(pthread_barrier_destroy(&start) == 0);
    free(jobs);
    free(threads);
    stop_test_server();
    db_disconnect(conn);
    assert(fs_remove_tree("root/1") == 0 && rmdir("root") == 0);
    assert(unlink("server-test.log") == 0);
    fs_test_rmdir(tmp);
    return errors || done != n * 5 * 6;
}
