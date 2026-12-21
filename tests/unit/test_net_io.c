#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../src/server/util/server_utils.h"

static void *send_lines(void *arg)
{
    int fd = *(int *)arg;
    const char *line = "LOGIN alice test-pass\r\n";
    for (; *line; ++line) assert(send_all(fd, line, 1) == 0);
    const char rest[] = "WHOAMI\r\nLOGOUT\r\n";
    assert(send_all(fd, rest, sizeof(rest) - 1) == 0);
    return NULL;
}

int main(void)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    pthread_t sender;
    assert(pthread_create(&sender, NULL, send_lines, &sv[0]) == 0);
    char line[64];
    const char *expected[] = {"LOGIN alice test-pass", "WHOAMI", "LOGOUT"};
    for (size_t i = 0; i < sizeof(expected)/sizeof(expected[0]); ++i) {
        assert(recv_until_terminator(sv[1], line, sizeof(line), "\r\n") == 0);
        assert(strcmp(line, expected[i]) == 0);
    }
    assert(pthread_join(sender, NULL) == 0);
    const char data[] = {'x',0,'\r','\n'};
    assert(send_all(sv[0], data, sizeof(data)) == 0);
    assert(recv_all(sv[1], line, sizeof(data)) == 0 && !memcmp(data, line, sizeof(data)));
    assert(close(sv[0]) == 0);
    assert(recv_all(sv[1], line, 1) < 0 && errno == ECONNRESET);
    assert(send_all(sv[1], line, 1) < 0 && errno == EPIPE);
    assert(close(sv[1]) == 0);
    puts("PASS: test_net_io");
}
