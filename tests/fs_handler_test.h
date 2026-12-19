#ifndef FS_HANDLER_TEST_H
#define FS_HANDLER_TEST_H

#include "fs_db.h"
#include "../src/server/handlers/fs_commands.h"
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

typedef struct {
    Session *head;
    pthread_mutex_t mutex;
    int sv[2];
} TestClient;

static inline void init_test_client(TestClient *cli)
{
    cli->head = NULL;
    assert(pthread_mutex_init(&cli->mutex, NULL) == 0);
    struct timeval tv = { .tv_sec = 3 };
    assert(setsockopt(cli->sv[1], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0);
    assert(add_session(&cli->head, cli->sv[0], &cli->mutex) == 0);
}

static inline void start_client(TestClient *cli)
{
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, cli->sv) == 0);
    init_test_client(cli);
}

static inline void login_as(TestClient *cli, long user)
{
    Session *s = get_session(&cli->head, cli->sv[0], &cli->mutex);
    assert(s);
    s->user_id = user;
    s->logged_in = user > 0;
}

static inline void dispatch(TestClient *cli, PGconn *conn, const char *line)
{
    char cmd[32];
    assert(sscanf(line, "%31s", cmd) == 1);
    assert(try_dispatch_fs_cmd(cli->sv[0], &cli->head, conn, &cli->mutex, cmd, line) == 1);
}

static inline void reply_is(TestClient *cli, const char *expected)
{
    char buf[256];
    size_t n = strlen(expected);
    assert(n + 4 < sizeof(buf));
    assert(recv_all(cli->sv[1], buf, n + 4) == 0);
    if (memcmp(buf, expected, n)) fprintf(stderr, "Expected %s, got %.*s\n", expected, (int)n + 4, buf);
    assert(memcmp(buf, expected, n) == 0 && memcmp(buf + n, "\r\n\r\n", 4) == 0);
}

static inline void cmd_is(TestClient *cli, PGconn *conn, const char *line, const char *expected)
{
    dispatch(cli, conn, line);
    reply_is(cli, expected);
}

static inline void stop_client(TestClient *cli)
{
    remove_session(&cli->head, cli->sv[0], &cli->mutex);
    assert(pthread_mutex_destroy(&cli->mutex) == 0);
    assert(close(cli->sv[0]) == 0 && close(cli->sv[1]) == 0);
}

#endif
