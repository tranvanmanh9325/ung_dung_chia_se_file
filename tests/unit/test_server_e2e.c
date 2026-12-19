#include <arpa/inet.h>
#include <assert.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "../../src/common/net_io.h"
#include "../../src/common/protocol.h"
#include "../../src/server/util/logger.h"
#include "../../src/server/util/server.h"
#include "../../src/server/util/server_utils.h"

extern void mock_repo_reset(void);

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

static void send_cmd_expect_line(int fd, net_stream_t *stream, const char *cmd, const char *prefix, char *out_line, size_t out_sz)
{
    assert(net_send_all(fd, cmd, strlen(cmd)) == (ssize_t)strlen(cmd));
    char line[PROTO_MAX_LINE_LEN];
    assert(net_read_line_blocking(fd, stream, line, sizeof(line)) == 1);
    if (strncmp(line, prefix, strlen(prefix)) != 0) {
        fprintf(stderr, "CMD '%s' expected '%s', got '%s'\n", cmd, prefix, line);
        assert(0);
    }
    if (out_line != NULL && out_sz > 0) {
        snprintf(out_line, out_sz, "%s", line);
    }
}

static void send_cmd_expect(int fd, net_stream_t *stream, const char *cmd, const char *prefix)
{
    send_cmd_expect_line(fd, stream, cmd, prefix, NULL, 0);
}

static int open_pasv_conn(int ctrl_fd, net_stream_t *stream)
{
    char line[PROTO_MAX_LINE_LEN];
    send_cmd_expect_line(ctrl_fd, stream, "PASV\r\n", "227 Entering Passive Mode", line, sizeof(line));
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
    return dfd;
}

static void read_pasv_list(int ctrl_fd, net_stream_t *stream, const char *cmd, const char *final_prefix, char *out_data, size_t out_cap)
{
    int dfd = open_pasv_conn(ctrl_fd, stream);
    send_cmd_expect(ctrl_fd, stream, cmd, "260 Transfer Ready");
    size_t off = 0;
    for (;;) {
        ssize_t n = recv(dfd, out_data + off, out_cap - 1 - off, 0);
        if (n <= 0) {
            break;
        }
        off += (size_t)n;
        if (off + 1 >= out_cap) {
            break;
        }
    }
    out_data[off] = '\0';
    close(dfd);

    char resp[PROTO_MAX_LINE_LEN];
    assert(net_read_line_blocking(ctrl_fd, stream, resp, sizeof(resp)) == 1);
    assert(strncmp(resp, final_prefix, strlen(final_prefix)) == 0);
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
    const char *storage_root = "/tmp/test_fileshare_storage";
    unlink(log_path);
    fs_remove_recursive(storage_root);
    mock_repo_reset();
    assert(logger_init(log_path, false) == 0);

    FileShareServer srv;
    assert(server_init(&srv, 0, 16, 3, NULL, storage_root) == 0);
    assert(srv.port > 0);

    pthread_t srv_th;
    assert(pthread_create(&srv_th, NULL, server_thread_fn, &srv) == 0);

    net_stream_t s1, s2, s3;
    int c1 = connect_client(srv.port, &s1);
    int c2 = connect_client(srv.port, &s2);
    int c3 = connect_client(srv.port, &s3);

    /* 1. Chan chua dang nhap */
    send_cmd_expect(c1, &s1, "WHOAMI\r\n", "452 ");
    send_cmd_expect(c1, &s1, "LIST\r\n", "452 ");

    /* 2. Dang ky tai khoan va validate */
    send_cmd_expect(c1, &s1, "REGISTER\r\n", "512 ");
    send_cmd_expect(c1, &s1, "REGISTER alice\r\n", "513 ");
    send_cmd_expect(c1, &s1, "REGISTER a! secret123\r\n", "503 ");
    send_cmd_expect(c1, &s1, "REGISTER alice ab\r\n", "504 ");
    send_cmd_expect(c1, &s1, "REGISTER alice secret123\r\n", "210 ");
    send_cmd_expect(c1, &s1, "REGISTER alice secret123\r\n", "510 ");
    send_cmd_expect(c2, &s2, "REGISTER bob bobpass1\r\n", "210 ");
    send_cmd_expect(c3, &s3, "REGISTER charlie charpass1\r\n", "210 ");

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

    /* 5. Quan ly nhom: Tao nhom, yeu cau tham gia, duyet, moi, liet ke, roi/xoa thanh vien */
    send_cmd_expect(c1, &s1, "GROUP_CREATE\r\n", "550 ");
    send_cmd_expect(c1, &s1, "GROUP_CREATE ProjectAlpha\r\n", "220 ");
    send_cmd_expect(c1, &s1, "GROUP_INFO 1\r\n", "226 ");

    char list_buf[8192];
    read_pasv_list(c2, &s2, "GROUP_LIST ALL\r\n", "225 ", list_buf, sizeof(list_buf));
    assert(strstr(list_buf, "ProjectAlpha") != NULL);

    /* Bob xin gia nhap -> Alice tu choi (REJECT) -> Bob van bi 515 -> xin lai -> Alice chap nhan */
    send_cmd_expect(c2, &s2, "GROUP_JOIN 1\r\n", "221 ");
    send_cmd_expect(c2, &s2, "GROUP_JOIN 1\r\n", "553 ");
    send_cmd_expect(c2, &s2, "REQUEST_LIST 1\r\n", "516 ");
    send_cmd_expect(c2, &s2, "REQUEST_PROCESS 1 2 ACCEPT\r\n", "516 ");
    send_cmd_expect(c2, &s2, "INVITE 1 3\r\n", "516 ");
    read_pasv_list(c1, &s1, "REQUEST_LIST 1\r\n", "231 ", list_buf, sizeof(list_buf));
    assert(strstr(list_buf, "|bob|") != NULL);
    send_cmd_expect(c1, &s1, "REQUEST_PROCESS 1 2 REJECT\r\n", "223 ");
    send_cmd_expect(c2, &s2, "GROUP_SELECT 1\r\n", "515 ");
    send_cmd_expect(c2, &s2, "GROUP_JOIN 1\r\n", "221 ");
    send_cmd_expect(c1, &s1, "REQUEST_PROCESS 1 2 ACCEPT\r\n", "223 ");

    /* Alice moi Charlie -> Charlie tu choi (REJECT) -> van bi 515 -> moi lai -> chap nhan */
    send_cmd_expect(c1, &s1, "INVITE 1 1\r\n", "522 ");
    send_cmd_expect(c1, &s1, "INVITE 1 3\r\n", "222 ");
    read_pasv_list(c3, &s3, "INVITE_LIST\r\n", "232 ", list_buf, sizeof(list_buf));
    assert(strstr(list_buf, "ProjectAlpha") != NULL);
    send_cmd_expect(c3, &s3, "INVITE_PROCESS 1 REJECT\r\n", "224 ");
    send_cmd_expect(c3, &s3, "GROUP_SELECT 1\r\n", "515 ");
    send_cmd_expect(c1, &s1, "INVITE 1 3\r\n", "222 ");
    send_cmd_expect(c3, &s3, "INVITE_PROCESS 1 ACCEPT\r\n", "224 ");

    read_pasv_list(c1, &s1, "MEMBER_LIST 1\r\n", "230 ", list_buf, sizeof(list_buf));
    assert(strstr(list_buf, "alice|OWNER") != NULL);
    assert(strstr(list_buf, "bob|MEMBER") != NULL);
    assert(strstr(list_buf, "charlie|MEMBER") != NULL);

    /* Alice khong the tu roi nhom (520), xoa Charlie khoi nhom, Charlie mat quyen */
    send_cmd_expect(c1, &s1, "GROUP_LEAVE 1\r\n", "520 ");
    send_cmd_expect(c1, &s1, "GROUP_REMOVE 1 1\r\n", "524 ");
    send_cmd_expect(c1, &s1, "GROUP_REMOVE 1 3\r\n", "228 ");
    send_cmd_expect(c3, &s3, "GROUP_SELECT 1\r\n", "515 ");

    /* 6. Chon nhom & kiem soat quyen truy cap thu muc/file */
    send_cmd_expect(c1, &s1, "GROUP_SELECT 1\r\n", "229 ");
    send_cmd_expect(c2, &s2, "GROUP_SELECT 1\r\n", "229 ");

    /* Bob (member) tao thu muc con duoc, nhung bi chan toan bo lenh Owner-only & path traversal */
    send_cmd_expect(c2, &s2, "MKDIR 0 ../evil\r\n", "530 ");
    send_cmd_expect(c2, &s2, "UPLOAD ../evil.txt 10\r\n", "529 ");
    send_cmd_expect(c2, &s2, "UPLOAD ok.txt 10\r\n", "400 ");

    send_cmd_expect_line(c2, &s2, "MKDIR 0 docs\r\n", "240 ", line, sizeof(line));
    long docs_id = 0;
    assert(sscanf(line, "240 Directory Created id=%ld", &docs_id) == 1 && docs_id > 0);

    char cmd_buf[256];
    snprintf(cmd_buf, sizeof(cmd_buf), "MKDIR %ld sub\r\n", docs_id);
    send_cmd_expect_line(c2, &s2, cmd_buf, "240 ", line, sizeof(line));
    long sub_id = 0;
    assert(sscanf(line, "240 Directory Created id=%ld", &sub_id) == 1 && sub_id > 0);

    snprintf(cmd_buf, sizeof(cmd_buf), "RENAME_DIR %ld docs2\r\n", docs_id);
    send_cmd_expect(c2, &s2, cmd_buf, "535 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "RMDIR %ld\r\n", docs_id);
    send_cmd_expect(c2, &s2, cmd_buf, "535 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "COPY_DIR %ld 0\r\n", sub_id);
    send_cmd_expect(c2, &s2, cmd_buf, "535 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "MOVE_DIR %ld 0\r\n", sub_id);
    send_cmd_expect(c2, &s2, cmd_buf, "535 ");
    send_cmd_expect(c2, &s2, "GROUP_REMOVE 1 2\r\n", "516 ");

    /* CWD, PWD, LIST qua PASV */
    snprintf(cmd_buf, sizeof(cmd_buf), "CWD %ld\r\n", docs_id);
    send_cmd_expect(c1, &s1, cmd_buf, "250 ");
    send_cmd_expect(c1, &s1, "PWD\r\n", "251 Current Directory Retrieved");
    read_pasv_list(c1, &s1, "LIST\r\n", "249 ", list_buf, sizeof(list_buf));
    assert(strstr(list_buf, "|DIRECTORY|sub|") != NULL);

    /* 7. Upload / Download file lon (5 MB) qua PASV va kiem tra tung byte */
    const size_t large_size = 5U * 1024U * 1024U + 12345U;
    unsigned char *tx_data = malloc(large_size);
    unsigned char *rx_data = malloc(large_size);
    assert(tx_data != NULL && rx_data != NULL);
    for (size_t i = 0; i < large_size; ++i) {
        tx_data[i] = (unsigned char)((i * 131U + 17U) & 0xFFU);
    }

    int dfd = open_pasv_conn(c2, &s2);
    snprintf(cmd_buf, sizeof(cmd_buf), "UPLOAD big.bin %zu\r\n", large_size);
    send_cmd_expect(c2, &s2, cmd_buf, "260 ");
    assert(net_send_all(dfd, tx_data, large_size) == (ssize_t)large_size);
    close(dfd);
    assert(net_read_line_blocking(c2, &s2, line, sizeof(line)) == 1);
    assert(strncmp(line, "252 ", 4) == 0);
    long file_id = 0;
    assert(sscanf(line, "252 File Upload Successful id=%ld", &file_id) == 1 && file_id > 0);

    /* Download file 5 MB tu c1 va doi chieu tung byte */
    dfd = open_pasv_conn(c1, &s1);
    snprintf(cmd_buf, sizeof(cmd_buf), "DOWNLOAD %ld\r\n", file_id);
    send_cmd_expect(c1, &s1, cmd_buf, "260 ");
    assert(net_recv_exact(dfd, rx_data, large_size) == (ssize_t)large_size);
    close(dfd);
    assert(net_read_line_blocking(c1, &s1, line, sizeof(line)) == 1);
    assert(strncmp(line, "253 ", 4) == 0);
    assert(memcmp(tx_data, rx_data, large_size) == 0);
    free(tx_data);
    free(rx_data);

    /* 7b. Edge cases Upload/Download: file 0 byte, trung ten 527, ngat giua chung 402, loi 525/537 */
    dfd = open_pasv_conn(c2, &s2);
    send_cmd_expect(c2, &s2, "UPLOAD empty.txt 0\r\n", "260 ");
    close(dfd);
    assert(net_read_line_blocking(c2, &s2, line, sizeof(line)) == 1);
    assert(strncmp(line, "252 ", 4) == 0);
    long empty_id = 0;
    assert(sscanf(line, "252 File Upload Successful id=%ld", &empty_id) == 1 && empty_id > 0);

    dfd = open_pasv_conn(c1, &s1);
    snprintf(cmd_buf, sizeof(cmd_buf), "DOWNLOAD %ld\r\n", empty_id);
    send_cmd_expect(c1, &s1, cmd_buf, "260 ");
    close(dfd);
    assert(net_read_line_blocking(c1, &s1, line, sizeof(line)) == 1);
    assert(strncmp(line, "253 ", 4) == 0);
    snprintf(cmd_buf, sizeof(cmd_buf), "DELETE %ld\r\n", empty_id);
    send_cmd_expect(c1, &s1, cmd_buf, "246 ");

    /* Trung ten file (527) */
    dfd = open_pasv_conn(c2, &s2);
    send_cmd_expect(c2, &s2, "UPLOAD big.bin 10\r\n", "527 ");
    close(dfd);

    /* Upload ngat giua chung -> 402 Transfer Interrupted, khong luu entry & xoa file .part */
    dfd = open_pasv_conn(c2, &s2);
    send_cmd_expect(c2, &s2, "UPLOAD broken.bin 100000\r\n", "260 ");
    char partial[1000];
    memset(partial, 'Z', sizeof(partial));
    assert(net_send_all(dfd, partial, sizeof(partial)) == (ssize_t)sizeof(partial));
    close(dfd);
    assert(net_read_line_blocking(c2, &s2, line, sizeof(line)) == 1);
    assert(strncmp(line, "402 ", 4) == 0);
    read_pasv_list(c2, &s2, "LIST 0\r\n", "249 ", list_buf, sizeof(list_buf));
    assert(strstr(list_buf, "broken.bin") == NULL);
    assert(access("/tmp/test_fileshare_storage/1/broken.bin.part", F_OK) != 0);

    /* Download ID khong ton tai (525) & Download thu muc (537) */
    dfd = open_pasv_conn(c1, &s1);
    send_cmd_expect(c1, &s1, "DOWNLOAD 999999\r\n", "525 ");
    close(dfd);
    dfd = open_pasv_conn(c1, &s1);
    snprintf(cmd_buf, sizeof(cmd_buf), "DOWNLOAD %ld\r\n", docs_id);
    send_cmd_expect(c1, &s1, cmd_buf, "537 ");
    close(dfd);

    /* 8. Thao tac file & thu muc (RBAC member bi chan, rename, copy, move, cycle 532, MOVE_DIR thanh cong, delete/rmdir) */
    snprintf(cmd_buf, sizeof(cmd_buf), "RENAME %ld big_renamed.bin\r\n", file_id);
    send_cmd_expect(c2, &s2, cmd_buf, "535 "); /* Bob khong phai owner */
    snprintf(cmd_buf, sizeof(cmd_buf), "DELETE %ld\r\n", file_id);
    send_cmd_expect(c2, &s2, cmd_buf, "535 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "COPY %ld %ld\r\n", file_id, docs_id);
    send_cmd_expect(c2, &s2, cmd_buf, "535 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "MOVE %ld %ld\r\n", file_id, docs_id);
    send_cmd_expect(c2, &s2, cmd_buf, "535 ");

    snprintf(cmd_buf, sizeof(cmd_buf), "RENAME %ld big_renamed.bin\r\n", file_id);
    send_cmd_expect(c1, &s1, cmd_buf, "245 ");

    snprintf(cmd_buf, sizeof(cmd_buf), "COPY %ld %ld\r\n", file_id, docs_id);
    send_cmd_expect_line(c1, &s1, cmd_buf, "247 ", line, sizeof(line));
    long copied_file_id = 0;
    assert(sscanf(line, "247 File Copied id=%ld", &copied_file_id) == 1 && copied_file_id > 0);

    snprintf(cmd_buf, sizeof(cmd_buf), "MOVE %ld %ld\r\n", copied_file_id, sub_id);
    send_cmd_expect(c1, &s1, cmd_buf, "248 ");

    /* Chan copy/move thu muc vao ben trong chinh no (532) */
    snprintf(cmd_buf, sizeof(cmd_buf), "COPY_DIR %ld %ld\r\n", docs_id, sub_id);
    send_cmd_expect(c1, &s1, cmd_buf, "532 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "MOVE_DIR %ld %ld\r\n", docs_id, sub_id);
    send_cmd_expect(c1, &s1, cmd_buf, "532 ");

    snprintf(cmd_buf, sizeof(cmd_buf), "RENAME_DIR %ld docs_new\r\n", docs_id);
    send_cmd_expect(c1, &s1, cmd_buf, "241 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "COPY_DIR %ld 0\r\n", sub_id);
    send_cmd_expect_line(c1, &s1, cmd_buf, "243 ", line, sizeof(line));
    long copied_dir_id = 0;
    assert(sscanf(line, "243 Directory Copied id=%ld", &copied_dir_id) == 1 && copied_dir_id > 0);

    /* MOVE_DIR thanh cong: tao thu muc archive -> move copied_dir_id vao archive -> kiem tra CWD/PWD/LIST -> RMDIR */
    send_cmd_expect_line(c1, &s1, "MKDIR 0 archive\r\n", "240 ", line, sizeof(line));
    long archive_id = 0;
    assert(sscanf(line, "240 Directory Created id=%ld", &archive_id) == 1 && archive_id > 0);
    snprintf(cmd_buf, sizeof(cmd_buf), "MOVE_DIR %ld %ld\r\n", copied_dir_id, archive_id);
    send_cmd_expect(c1, &s1, cmd_buf, "244 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "LIST %ld\r\n", archive_id);
    read_pasv_list(c1, &s1, cmd_buf, "249 ", list_buf, sizeof(list_buf));
    assert(strstr(list_buf, "|DIRECTORY|sub|") != NULL);
    snprintf(cmd_buf, sizeof(cmd_buf), "CWD %ld\r\n", copied_dir_id);
    send_cmd_expect(c1, &s1, cmd_buf, "250 ");
    send_cmd_expect(c1, &s1, "PWD\r\n", "251 Current Directory Retrieved /archive/sub");

    snprintf(cmd_buf, sizeof(cmd_buf), "DELETE %ld\r\n", file_id);
    send_cmd_expect(c1, &s1, cmd_buf, "246 ");
    snprintf(cmd_buf, sizeof(cmd_buf), "RMDIR %ld\r\n", archive_id);
    send_cmd_expect(c1, &s1, cmd_buf, "242 ");

    /* Bob roi nhom */
    send_cmd_expect(c2, &s2, "GROUP_LEAVE 1\r\n", "227 ");

    /* 9. LOGOUT & dang nhap lai voi mat khau moi */
    send_cmd_expect(c1, &s1, "LOGOUT\r\n", "212 ");
    send_cmd_expect(c1, &s1, "WHOAMI\r\n", "452 ");
    send_cmd_expect(c1, &s1, "LOGIN alice newsecret123\r\n", "211 ");

    /* 10. QUIT */
    send_cmd_expect(c2, &s2, "QUIT\r\n", "201 ");
    assert(net_read_line_blocking(c2, &s2, line, sizeof(line)) == 0);
    close(c2);

    /* 11. Timeout phien khong hoat dong (idle_timeout_sec = 3) */
    sleep(4);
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

    /* 12. Kiem tra noi dung file log hoat dong */
    FILE *fp = fopen(log_path, "r");
    assert(fp != NULL);
    char all_logs[65536];
    size_t nread = fread(all_logs, 1, sizeof(all_logs) - 1, fp);
    all_logs[nread] = '\0';
    fclose(fp);
    unlink(log_path);
    fs_remove_recursive(storage_root);

    assert(strstr(all_logs, "action=REGISTER") != NULL);
    assert(strstr(all_logs, "action=LOGIN") != NULL);
    assert(strstr(all_logs, "action=GROUP_CREATE") != NULL);
    assert(strstr(all_logs, "action=MKDIR") != NULL);
    assert(strstr(all_logs, "action=UPLOAD") != NULL);
    assert(strstr(all_logs, "action=DOWNLOAD") != NULL);
    assert(strstr(all_logs, "action=RENAME_DIR") != NULL);
    assert(strstr(all_logs, "action=RMDIR") != NULL);
    assert(strstr(all_logs, "status=516") != NULL);
    assert(strstr(all_logs, "status=535") != NULL);

    puts("PASS: test_server_e2e");
    return 0;
}
