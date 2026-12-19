#ifndef FS_TEST_TCP_H
#define FS_TEST_TCP_H

#include <arpa/inet.h>
#include <assert.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../src/server/util/server_utils.h"

static inline struct sockaddr_in loopback(unsigned short port)
{
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(port) };
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return addr;
}

static inline int connect_test_server(unsigned short port)
{
    struct sockaddr_in addr = loopback(port);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    struct timeval timeout = { .tv_sec = 90 };
    assert(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) return fd;
    close(fd);
    return -1;
}

static inline int passive_port(int fd)
{
    char reply[128], extra;
    unsigned high, low;
    if (recv_until_terminator(fd, reply, sizeof(reply), "\r\n\r\n") < 0) return -1;
    int n = sscanf(reply, "264 Passive Data Connection Ready\r\n127|0|0|1|%u|%u%c",
                   &high, &low, &extra);
    if (n != 2 || high > 255 || low > 255 || (high == 0 && low == 0)) return -1;
    return (int)(high * 256 + low);
}

static inline int open_test_data(int fd)
{
    int port = passive_port(fd);
    if (port < 0) return -1;
    return connect_test_server((unsigned short)port);
}

static pid_t child_server;
static int probe_fd = -1;

static inline void stop_test_server(void)
{
    if (child_server) {
        kill(child_server, SIGTERM);
        waitpid(child_server, NULL, 0);
        child_server = 0;
    }
    if (probe_fd >= 0) {
        close(probe_fd);
        probe_fd = -1;
    }
}

static inline unsigned short start_test_server(void)
{
    const char *exe = getenv("FS_TEST_SERVER");
    assert(exe && exe[0] == '/');
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    struct sockaddr_in addr = loopback(0);
    socklen_t len = sizeof(addr);
    assert(bind(fd, (struct sockaddr *)&addr, len) == 0);
    assert(getsockname(fd, (struct sockaddr *)&addr, &len) == 0);
    assert(close(fd) == 0);
    unsigned short port = ntohs(addr.sin_port);
    char text[16];
    snprintf(text, sizeof(text), "%hu", port);
    assert(setenv("SERVER_PORT", text, 1) == 0);
    child_server = fork();
    assert(child_server >= 0);
    if (!child_server) {
        if (prctl(PR_SET_PDEATHSIG, SIGTERM) < 0) _exit(126);
        int log = open("server-test.log", O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (log < 0 || dup2(log, STDOUT_FILENO) < 0 || dup2(log, STDERR_FILENO) < 0) _exit(126);
        close(log);
        execl(exe, exe, (char *)NULL);
        _exit(127);
    }
    assert(atexit(stop_test_server) == 0);
    for (int i = 0; i < 100; ++i) {
        fd = connect_test_server(port);
        if (fd >= 0) {
            assert(send_all(fd, "LOGIN 1\r\n", sizeof("LOGIN 1\r\n") - 1) == 0);
            char reply[64];
            assert(recv_until_terminator(fd, reply, sizeof(reply), "\r\n\r\n") == 0);
            assert(strcmp(reply, "211 Login Successful") == 0);
            probe_fd = fd;
            return port;
        }
        assert(waitpid(child_server, NULL, WNOHANG) == 0);
        usleep(20000);
    }
    abort();
}

static inline void tcp_send(int fd, const char *line)
{
    char buf[1024];
    int n = snprintf(buf, sizeof(buf), "%s\r\n", line);
    assert(n > 0 && (size_t)n < sizeof(buf));
    assert(send_all(fd, buf, (size_t)n) == 0);
}

static inline void tcp_expect(int fd, const char *line)
{
    char got[512];
    assert(recv_until_terminator(fd, got, sizeof(got), "\r\n\r\n") == 0);
    if (strcmp(got, line)) fprintf(stderr, "Expected %s, got %s\n", line, got);
    assert(strcmp(got, line) == 0);
}

static inline void tcp_login_as(int fd, long user)
{
    char line[64];
    snprintf(line, sizeof(line), "LOGIN %ld", user);
    tcp_send(fd, line);
    tcp_expect(fd, "211 Login Successful");
}

#endif
