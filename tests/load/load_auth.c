#include "../fs_tcp.h"
#include "../fs_test_dir.h"
#include <semaphore.h>
#include <stdbool.h>
#include <time.h>

enum { REGISTER, LOGIN, CREATE, LIST, JOIN, REQUESTS, APPROVE, MEMBERS, LOGOUT, COMMANDS };
enum { HASH_LIMIT = 6 };

static const char *const names[] = {
    "REGISTER", "LOGIN", "GROUP_CREATE", "GROUP_LIST", "GROUP_JOIN",
    "REQUEST_LIST", "REQUEST_PROCESS", "MEMBER_LIST", "LOGOUT"
};

static const char *const expected[] = {
    "210 Register Successful", "211 Login Successful", "220 Creation Successful",
    "225 Group Listed", "221 Request Sent", "231 Request Listed",
    "223 Request Processed", "230 Member Listed", "212 Logout Successful"
};

typedef struct {
    double time;
    int ok, errors;
} Metric;

typedef struct {
    pthread_barrier_t phase;
    sem_t hash_slots;
    unsigned short port;
    int n;
} Run;

typedef struct Worker {
    Run *run;
    struct Worker *peer;
    int id;
    long group;
    Metric metrics[COMMANDS];
} Worker;

static double seconds(void)
{
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return now.tv_sec + now.tv_nsec / 1e9;
}

static bool request(int fd, Worker *w, int op, const char *args, char *reply)
{
    char command[160];
    int n = snprintf(command, sizeof(command), "%s%s%s\r\n", names[op], *args ? " " : "", args);
    assert(n > 0 && (size_t)n < sizeof(command));
    if (op == REGISTER || op == LOGIN) {
        int rc;
        do { rc = sem_wait(&w->run->hash_slots); } while (rc < 0 && errno == EINTR);
        assert(rc == 0);
    }
    double start = seconds();
    bool read = send_all(fd, command, (size_t)n) == 0 &&
                recv_until_terminator(fd, reply, 4096, "\r\n\r\n") == 0;
    Metric *m = &w->metrics[op];
    m->time += seconds() - start;
    if (op == REGISTER || op == LOGIN) assert(sem_post(&w->run->hash_slots) == 0);
    size_t len = strlen(expected[op]);
    bool ok = read && !strncmp(reply, expected[op], len) && (reply[len] == '\0' || reply[len] == '\r');
    if (ok) ++m->ok;
    else {
        ++m->errors;
        fprintf(stderr, "client %d %s: %s\n", w->id, names[op], read ? reply : "lỗi kết nối");
    }
    return ok;
}

static void *worker(void *arg)
{
    Worker *w = arg;
    int fd = connect_test_server(w->run->port);
    char args[80], reply[4096];
    pthread_barrier_wait(&w->run->phase);
    snprintf(args, sizeof(args), "auth_%d %s", w->id, FS_TEST_PASSWORD);
    bool logged = fd >= 0 && request(fd, w, REGISTER, args, reply) && request(fd, w, LOGIN, args, reply);
    if (logged) {
        snprintf(args, sizeof(args), "group_%d", w->id);
        if (request(fd, w, CREATE, args, reply) &&
            sscanf(reply, "220 Creation Successful\r\n%ld", &w->group) != 1) w->group = 0;
        if (request(fd, w, LIST, "", reply) && !strstr(reply, args)) {
            --w->metrics[LIST].ok;
            ++w->metrics[LIST].errors;
        }
    }
    pthread_barrier_wait(&w->run->phase);
    if (logged && w->peer->group) {
        snprintf(args, sizeof(args), "%ld", w->peer->group);
        request(fd, w, JOIN, args, reply);
    }
    pthread_barrier_wait(&w->run->phase);
    if (logged && w->group) {
        long requester;
        snprintf(args, sizeof(args), "%ld", w->group);
        if (request(fd, w, REQUESTS, args, reply) &&
            sscanf(reply, "231 Request Listed\r\n%*d|%ld|", &requester) == 1) {
            snprintf(args, sizeof(args), "%ld %ld ACCEPT", w->group, requester);
            request(fd, w, APPROVE, args, reply);
        }
        snprintf(args, sizeof(args), "%ld", w->group);
        if (request(fd, w, MEMBERS, args, reply)) {
            snprintf(args, sizeof(args), "|auth_%d|MEMBER", (w->id + 1) % w->run->n);
            if (!strstr(reply, args)) {
                --w->metrics[MEMBERS].ok;
                ++w->metrics[MEMBERS].errors;
            }
        }
        request(fd, w, LOGOUT, "", reply);
    }
    if (fd >= 0) close(fd);
    return NULL;
}

int main(int argc, char **argv)
{
    long n = argc == 2 ? strtol(argv[1], NULL, 10) : 50;
    assert(n >= 2 && n <= 80);
    PGconn *db = test_db();
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp, "load_auth");
    Run run = {.port = start_test_server(), .n = n};
    assert(pthread_barrier_init(&run.phase, NULL, (unsigned)n + 1) == 0);
    assert(sem_init(&run.hash_slots, 0, HASH_LIMIT) == 0);
    Worker jobs[80] = {0};
    pthread_t threads[80];
    for (int i = 0; i < n; ++i) {
        jobs[i].run = &run;
        jobs[i].id = i;
        jobs[i].peer = &jobs[(i + n - 1) % n];
        assert(pthread_create(&threads[i], NULL, worker, &jobs[i]) == 0);
    }
    double start = seconds();
    for (int i = 0; i < 3; ++i) pthread_barrier_wait(&run.phase);
    for (int i = 0; i < n; ++i) assert(pthread_join(threads[i], NULL) == 0);
    double elapsed = seconds() - start;
    int done = 0, errors = 0;
    int attempts = 0;
    double latency = 0;
    for (int op = 0; op < COMMANDS; ++op) {
        Metric m = {0};
        for (int i = 0; i < n; ++i) {
            m.ok += jobs[i].metrics[op].ok;
            m.errors += jobs[i].metrics[op].errors;
            m.time += jobs[i].metrics[op].time;
        }
        int missed = n - m.ok - m.errors;
        done += m.ok;
        errors += m.errors + missed;
        attempts += m.ok + m.errors;
        latency += m.time;
        printf("%s ops=%d errors=%d skipped=%d mean=%.2fms\n",
               names[op], m.ok, m.errors, missed, m.ok + m.errors ? m.time * 1000 / (m.ok + m.errors) : 0);
    }
    printf("clients=%ld hash_slots=%d ops=%d errors=%d elapsed=%.3fs ops/s=%.1f mean=%.2fms\n",
           n, HASH_LIMIT, done, errors, elapsed, done / elapsed, attempts ? latency * 1000 / attempts : 0);
    char status[64], line[128];
    snprintf(status, sizeof(status), "/proc/%ld/status", (long)child_server);
    FILE *proc = fopen(status, "r");
    assert(proc);
    while (fgets(line, sizeof(line), proc)) {
        if (!strncmp(line, "VmHWM:", 6)) {
            printf("Server %s", line);
            break;
        }
    }
    fclose(proc);
    stop_test_server();
    assert(sem_destroy(&run.hash_slots) == 0 && pthread_barrier_destroy(&run.phase) == 0);
    db_disconnect(db);
    if (errors) {
        fprintf(stderr, "Log server: %s/server-test.log\n", tmp);
        return 1;
    }
    for (int i = 0; i < n; ++i) {
        char path[48];
        snprintf(path, sizeof(path), "root/%ld", jobs[i].group);
        assert(rmdir(path) == 0);
    }
    assert(rmdir("root") == 0 && unlink("server-test.log") == 0);
    fs_test_rmdir(tmp);
    return 0;
}
