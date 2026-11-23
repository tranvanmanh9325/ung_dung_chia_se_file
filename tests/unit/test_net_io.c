#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../src/common/net_io.h"
#include "../../src/common/protocol.h"

static void test_protocol_parser_and_formatter(void)
{
    proto_command_t cmd;

    assert(proto_parse_line("  login   alice   secret123  ", &cmd) == 0);
    assert(strcmp(cmd.cmd, "LOGIN") == 0);
    assert(cmd.argc == 2);
    assert(strcmp(cmd.argv[0], "alice") == 0);
    assert(strcmp(cmd.argv[1], "secret123") == 0);

    assert(proto_parse_line("logout", &cmd) == 0);
    assert(strcmp(cmd.cmd, "LOGOUT") == 0);
    assert(cmd.argc == 0);

    assert(proto_parse_line("   ", &cmd) == -1);
    assert(proto_parse_line("", &cmd) == -1);
    assert(proto_parse_line(NULL, &cmd) == -1);
    assert(proto_parse_line("LOGIN\x01 alice pass", &cmd) == -1);
    assert(proto_parse_line("CMD 1 2 3 4 5 6 7 8 9", &cmd) == -1);

    char resp[256];
    int len = proto_format_response(resp, sizeof(resp), RESP_REGISTER_OK, "Register Successful", NULL);
    assert(len > 0);
    assert(strcmp(resp, "210 Register Successful\r\n") == 0);

    len = proto_format_response(resp, sizeof(resp), RESP_PROFILE_OK, "Profile Retrieved", "id=1 name=alice");
    assert(len > 0);
    assert(strcmp(resp, "213 Profile Retrieved id=1 name=alice\r\n") == 0);

    assert(proto_format_response(resp, 5, 210, "Register Successful", NULL) == -1);

    assert(proto_is_valid_username("alice_01") == true);
    assert(proto_is_valid_username("ab") == false);
    assert(proto_is_valid_username("bad user") == false);
    assert(proto_is_valid_password("secret123") == true);
    assert(proto_is_valid_password("12345") == false);
    assert(proto_is_valid_password("has space") == false);
}

static void test_sticky_and_fragmented_lines(void)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    const char *sticky = "REGISTER alice secret123\r\nLOGIN alice secret123\r\nLOGOUT\n";
    assert(net_send_all(sv[0], sticky, strlen(sticky)) == (ssize_t)strlen(sticky));

    net_stream_t stream;
    net_stream_init(&stream);
    char line[PROTO_MAX_LINE_LEN];

    assert(net_read_line_blocking(sv[1], &stream, line, sizeof(line)) == 1);
    assert(strcmp(line, "REGISTER alice secret123") == 0);

    assert(net_read_line_blocking(sv[1], &stream, line, sizeof(line)) == 1);
    assert(strcmp(line, "LOGIN alice secret123") == 0);

    assert(net_read_line_blocking(sv[1], &stream, line, sizeof(line)) == 1);
    assert(strcmp(line, "LOGOUT") == 0);

    /* Test phan manh tung 1 byte */
    const char *frag = "CHANGE_PASSWORD secret123 newpass456\r\n";
    size_t flen = strlen(frag);
    for (size_t i = 0; i + 1 < flen; ++i) {
        assert(net_stream_feed(&stream, &frag[i], 1) == 0);
        assert(net_stream_next_line(&stream, line, sizeof(line)) == 0);
    }
    assert(net_stream_feed(&stream, &frag[flen - 1], 1) == 0);
    assert(net_stream_next_line(&stream, line, sizeof(line)) == 1);
    assert(strcmp(line, "CHANGE_PASSWORD secret123 newpass456") == 0);

    /* Test dong qua dai bi tu choi */
    net_stream_t full;
    net_stream_init(&full);
    char chunk[1024];
    memset(chunk, 'A', sizeof(chunk));
    for (int i = 0; i < 8; ++i) {
        assert(net_stream_feed(&full, chunk, sizeof(chunk)) == 0);
    }
    assert(net_stream_feed(&full, "B", 1) == -1);
    assert(net_stream_next_line(&full, line, sizeof(line)) == -1);

    close(sv[0]);
    close(sv[1]);
}

typedef struct {
    int fd;
    const unsigned char *buf;
    size_t len;
} binary_sender_arg_t;

static void *binary_sender_thread(void *arg)
{
    binary_sender_arg_t *a = (binary_sender_arg_t *)arg;
    ssize_t sent = net_send_all(a->fd, a->buf, a->len);
    assert(sent == (ssize_t)a->len);
    return NULL;
}

static void test_binary_roundtrip(void)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    const size_t size = 128 * 1024;
    unsigned char *tx = malloc(size);
    unsigned char *rx = malloc(size);
    assert(tx != NULL && rx != NULL);

    for (size_t i = 0; i < size; ++i) {
        tx[i] = (unsigned char)(i & 0xFF);
    }

    binary_sender_arg_t arg = { .fd = sv[0], .buf = tx, .len = size };
    pthread_t th;
    assert(pthread_create(&th, NULL, binary_sender_thread, &arg) == 0);

    ssize_t got = net_recv_exact(sv[1], rx, size);
    assert(got == (ssize_t)size);
    assert(memcmp(tx, rx, size) == 0);

    pthread_join(th, NULL);
    free(tx);
    free(rx);
    close(sv[0]);
    close(sv[1]);
}

int main(void)
{
    test_protocol_parser_and_formatter();
    test_sticky_and_fragmented_lines();
    test_binary_roundtrip();
    puts("PASS: test_net_io");
    return 0;
}
