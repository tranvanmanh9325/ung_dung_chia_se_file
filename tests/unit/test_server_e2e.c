#include <arpa/inet.h>
#include <assert.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "../../src/common/net_io.h"
#include "../../src/common/protocol.h"
#include "../../src/server/logger.h"
#include "../../src/server/server.h"

extern void mock_repo_reset(void);
extern void mock_repo_set_group(long group_id, long owner_id, const long *member_ids, size_t count);

static void *server_thread_fn(void *arg)
{
    FileShareServer *srv = (FileShareServer *)arg;
    server_run(srv);
    return NULL;
}

static int connect_client(uint16_t port, net_stream_t *stream)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    assert(connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    net_stream_init(stream);

    char line[PROTO_MAX_LINE_LEN];
    assert(net_read_line_blocking(fd, stream, line, sizeof(line)) == 1);
    assert(strncmp(line, "200 Connection Successful", 25) == 0);
    return fd;
}

static void send_cmd_expect(int fd, net_stream_t *stream, const char *cmd, const char *prefix)
{
    assert(net_send_all(fd, cmd, strlen(cmd)) == (ssize_t)strlen(cmd));
    char line[PROTO_MAX_LINE_LEN];
    assert(net_read_line_blocking(fd, stream, line, sizeof(line)) == 1);
    assert(strncmp(line, prefix, strlen(prefix)) == 0);
}

enum { BURST_COUNT = 3000 };

static void *send_burst(void *arg)
{
    int fd = *(int *)arg;
    const char cmd[] = "WHOAMI\r\n";
    char buf[BURST_COUNT * (sizeof(cmd) - 1)];
    for (size_t i = 0; i < sizeof(buf); i += sizeof(cmd) - 1) {
        memcpy(buf + i, cmd, sizeof(cmd) - 1);
    }
    assert(send(fd, buf, sizeof(buf), MSG_NOSIGNAL) == (ssize_t)sizeof(buf));
    return NULL;
}

static void test_register_half_close(uint16_t port)
{
    net_stream_t stream;
    int fd = connect_client(port, &stream);
    struct timeval timeout = { .tv_sec = 5 };
    assert(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);

    const char cmd[] = "REGISTER eve secret123\r\n";
    assert(net_send_all(fd, cmd, sizeof(cmd) - 1) == (ssize_t)(sizeof(cmd) - 1));
    assert(shutdown(fd, SHUT_WR) == 0);

    char line[PROTO_MAX_LINE_LEN];
    assert(net_read_line_blocking(fd, &stream, line, sizeof(line)) == 1);
    assert(strncmp(line, "210 ", 4) == 0);
    assert(net_read_line_blocking(fd, &stream, line, sizeof(line)) == 0);
    close(fd);

    fd = connect_client(port, &stream);
    send_cmd_expect(fd, &stream, "LOGIN eve secret123\r\n", "211 ");
    close(fd);
}

static void test_pipelined_commands(uint16_t port)
{
    net_stream_t stream;
    int fd = connect_client(port, &stream);
    struct timeval timeout = { .tv_sec = 5 };
    assert(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);

    pthread_t sender;
    assert(pthread_create(&sender, NULL, send_burst, &fd) == 0);
    char line[PROTO_MAX_LINE_LEN];
    for (int i = 0; i < BURST_COUNT; ++i) {
        assert(net_read_line_blocking(fd, &stream, line, sizeof(line)) == 1);
        assert(strncmp(line, "452 ", 4) == 0);
    }
    assert(pthread_join(sender, NULL) == 0);

    char cmd[PROTO_MAX_LINE_LEN + 2];
    memset(cmd, ' ', sizeof(cmd));
    memcpy(cmd, "WHOAMI", 6);
    memcpy(cmd + PROTO_MAX_LINE_LEN - 1, "\r\n", 3);
    send_cmd_expect(fd, &stream, cmd, "452 ");

    memset(cmd, 'x', PROTO_MAX_LINE_LEN);
    assert(net_send_all(fd, cmd, PROTO_MAX_LINE_LEN) == PROTO_MAX_LINE_LEN);
    assert(net_read_line_blocking(fd, &stream, line, sizeof(line)) == 1);
    assert(strcmp(line, "502 Invalid Syntax Line too long") == 0);
    assert(net_read_line_blocking(fd, &stream, line, sizeof(line)) == 0);
    close(fd);
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);

    const char *log_path = "/tmp/test_fileshare_e2e.log";
    unlink(log_path);
    mock_repo_reset();
    assert(logger_init(log_path, false) == 0);

    FileShareServer srv;
    assert(server_init(&srv, 0, 16, 2, NULL) == 0);
    assert(srv.port > 0);

    pthread_t srv_th;
    assert(pthread_create(&srv_th, NULL, server_thread_fn, &srv) == 0);

    net_stream_t s1, s2, s3;
    int c1 = connect_client(srv.port, &s1);
    int c2 = connect_client(srv.port, &s2);
    int c3 = connect_client(srv.port, &s3);

    /* 1. Chan chua dang nhap */
    send_cmd_expect(c1, &s1, "WHOAMI\r\n", "452 ");
    send_cmd_expect(c1, &s1, "LIST 1\r\n", "452 ");

    /* 2. Dang ky tai khoan va validate */
    send_cmd_expect(c1, &s1, "REGISTER\r\n", "512 ");
    send_cmd_expect(c1, &s1, "REGISTER alice\r\n", "513 ");
    send_cmd_expect(c1, &s1, "REGISTER a! secret123\r\n", "503 ");
    send_cmd_expect(c1, &s1, "REGISTER alice ab\r\n", "504 ");
    send_cmd_expect(c1, &s1, "REGISTER alice secret123\r\n", "210 ");
    send_cmd_expect(c1, &s1, "REGISTER alice secret123\r\n", "510 ");
    send_cmd_expect(c2, &s2, "REGISTER bob bobpass1\r\n", "210 ");
    send_cmd_expect(c3, &s3, "REGISTER charlie charpass1\r\n", "210 ");

    /* Nhom 1: owner = alice (id=1), members = {alice(1), bob(2)}, charlie(3) khong thuoc nhom */
    long members[2] = { 1, 2 };
    mock_repo_set_group(1, 1, members, 2);

    /* 3. Dang nhap sai mat khau & gui phan manh tung byte */
    send_cmd_expect(c1, &s1, "LOGIN alice wrongpass\r\n", "511 ");
    const char *frag_login = "LOGIN alice secret123\r\n";
    for (size_t i = 0; i < strlen(frag_login); ++i) {
        assert(net_send_all(c1, &frag_login[i], 1) == 1);
    }
    char line[PROTO_MAX_LINE_LEN];
    assert(net_read_line_blocking(c1, &s1, line, sizeof(line)) == 1);
    assert(strncmp(line, "211 ", 4) == 0);

    /* Chan dang nhap trung cung tai khoan tu c2 */
    send_cmd_expect(c2, &s2, "LOGIN alice secret123\r\n", "514 ");
    send_cmd_expect(c2, &s2, "LOGIN bob bobpass1\r\n", "211 ");
    send_cmd_expect(c3, &s3, "LOGIN charlie charpass1\r\n", "211 ");

    /* 4. Dinh goi (sticky packets) tren c1: WHOAMI + CHANGE_PASSWORD */
    const char *sticky = "WHOAMI\r\nCHANGE_PASSWORD secret123 newsecret123\r\n";
    assert(net_send_all(c1, sticky, strlen(sticky)) == (ssize_t)strlen(sticky));
    assert(net_read_line_blocking(c1, &s1, line, sizeof(line)) == 1);
    assert(strncmp(line, "213 Profile Retrieved", 21) == 0);
    assert(strstr(line, "name=alice") != NULL);
    assert(net_read_line_blocking(c1, &s1, line, sizeof(line)) == 1);
    assert(strncmp(line, "214 Password Changed", 20) == 0);

    /* 5. Kiem soat quyen truy cap (RBAC) */
    send_cmd_expect(c3, &s3, "LIST 1\r\n", "515 ");
    send_cmd_expect(c2, &s2, "LIST 1\r\n", "505 ");
    send_cmd_expect(c2, &s2, "GROUP_REMOVE 1 2\r\n", "516 ");
    send_cmd_expect(c2, &s2, "DELETE 1 10\r\n", "535 ");
    send_cmd_expect(c1, &s1, "GROUP_REMOVE 1 2\r\n", "505 ");
    send_cmd_expect(c1, &s1, "DELETE 1 10\r\n", "505 ");

    /* 6. PASV mode mo cong ket noi du lieu */
    assert(net_send_all(c1, "PASV\r\n", 6) == 6);
    assert(net_read_line_blocking(c1, &s1, line, sizeof(line)) == 1);
    unsigned int h1, h2, h3, h4, p1, p2;
    assert(sscanf(line, "227 Entering Passive Mode (%u,%u,%u,%u,%u,%u)",
                  &h1, &h2, &h3, &h4, &p1, &p2) == 6);
    uint16_t data_port = (uint16_t)(p1 * 256U + p2);
    int dfd = socket(AF_INET, SOCK_STREAM, 0);
    assert(dfd >= 0);
    struct sockaddr_in daddr;
    memset(&daddr, 0, sizeof(daddr));
    daddr.sin_family = AF_INET;
    daddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    daddr.sin_port = htons(data_port);
    assert(connect(dfd, (struct sockaddr *)&daddr, sizeof(daddr)) == 0);
    close(dfd);

    /* 7. LOGOUT & dang nhap lai voi mat khau moi */
    send_cmd_expect(c1, &s1, "LOGOUT\r\n", "212 ");
    send_cmd_expect(c1, &s1, "WHOAMI\r\n", "452 ");
    send_cmd_expect(c1, &s1, "LOGIN alice newsecret123\r\n", "211 ");

    /* 8. QUIT */
    send_cmd_expect(c2, &s2, "QUIT\r\n", "201 ");
    assert(net_read_line_blocking(c2, &s2, line, sizeof(line)) == 0);
    close(c2);

    /* 9. Timeout phien khong hoat dong (idle_timeout_sec = 2) */
    sleep(3);
    assert(net_read_line_blocking(c3, &s3, line, sizeof(line)) == 1);
    assert(strncmp(line, "450 Session Expired", 19) == 0);
    close(c3);
    close(c1);

    test_register_half_close(srv.port);
    test_pipelined_commands(srv.port);

    server_stop(&srv);
    pthread_join(srv_th, NULL);
    server_destroy(&srv);
    logger_close();

    /* 10. Kiem tra noi dung file log hoat dong */
    FILE *fp = fopen(log_path, "r");
    assert(fp != NULL);
    char all_logs[32768];
    size_t nread = fread(all_logs, 1, sizeof(all_logs) - 1, fp);
    all_logs[nread] = '\0';
    fclose(fp);
    unlink(log_path);

    assert(strstr(all_logs, "action=REGISTER") != NULL);
    assert(strstr(all_logs, "action=LOGIN") != NULL);
    assert(strstr(all_logs, "action=CHANGE_PASSWORD") != NULL);
    assert(strstr(all_logs, "action=LOGOUT") != NULL);
    assert(strstr(all_logs, "status=452") != NULL);
    assert(strstr(all_logs, "status=516") != NULL);

    puts("PASS: test_server_e2e");
    return 0;
}
