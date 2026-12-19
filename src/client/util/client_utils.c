#include "client_utils.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../common/protocol.h"

void client_trim(char *str)
{
    if (str == NULL) {
        return;
    }

    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }

    char *start = str;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        start++;
    }
    if (start != str) {
        memmove(str, start, strlen(start) + 1);
    }
}

bool client_prompt(const char *label, char *buf, size_t size)
{
    if (buf == NULL || size == 0) {
        return false;
    }
    printf("%s", label);
    fflush(stdout);
    if (fgets(buf, (int)size, stdin) == NULL) {
        return false;
    }
    client_trim(buf);
    return true;
}

int client_connect_tcp(const char *host, uint16_t port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    if (inet_pton(AF_INET, host, &addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid IPv4 address: %s\n", host);
        close(fd);
        return -1;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return -1;
    }
    return fd;
}

int client_parse_code(const char *resp_line)
{
    if (resp_line == NULL || strlen(resp_line) < 3) {
        return -1;
    }
    for (int i = 0; i < 3; ++i) {
        if (!isdigit((unsigned char)resp_line[i])) {
            return -1;
        }
    }
    char buf[4] = { resp_line[0], resp_line[1], resp_line[2], '\0' };
    return atoi(buf);
}

int client_send_and_read(ClientSession *sess, const char *cmd_line, char *resp_buf, size_t resp_size)
{
    if (sess == NULL || cmd_line == NULL || resp_buf == NULL || resp_size == 0) {
        return -1;
    }

    size_t len = strlen(cmd_line);
    if (net_send_all(sess->socket_fd, cmd_line, len) != (ssize_t)len) {
        fprintf(stderr, "Failed to send command to server.\n");
        return -1;
    }

    int rc = net_read_line_blocking(sess->socket_fd, &sess->stream, resp_buf, resp_size);
    return (rc <= 0) ? 0 : 1;
}

/* Gui lenh PASV, doc port p1*256+p2 va mo ket noi TCP thu hai (Data Connection) */
int client_open_pasv_data(ClientSession *sess)
{
    char resp[PROTO_MAX_LINE_LEN];
    if (client_send_and_read(sess, "PASV\r\n", resp, sizeof(resp)) <= 0) {
        return -1;
    }

    unsigned int h1, h2, h3, h4, p1, p2;
    if (sscanf(resp, "227 Entering Passive Mode (%u,%u,%u,%u,%u,%u)",
               &h1, &h2, &h3, &h4, &p1, &p2) != 6) {
        printf("<< %s\n", resp);
        return -1;
    }

    return client_connect_tcp(sess->server_host, (uint16_t)(p1 * 256U + p2));
}

int client_read_data_to_buffer(int data_fd, char **out_buf, size_t *out_len)
{
    if (data_fd < 0 || out_buf == NULL || out_len == NULL) {
        return -1;
    }

    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    if (buf == NULL) {
        return -1;
    }

    for (;;) {
        if (len + 4096 + 1 > cap) {
            cap *= 2;
            char *grown = realloc(buf, cap);
            if (grown == NULL) {
                free(buf);
                return -1;
            }
            buf = grown;
        }
        ssize_t n = recv(data_fd, buf + len, 4096, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            break;
        }
        len += (size_t)n;
    }

    buf[len] = '\0';
    *out_buf = buf;
    *out_len = len;
    return 0;
}

int client_exec_simple(ClientSession *sess, const char *cmd_line)
{
    char resp[PROTO_MAX_LINE_LEN];
    if (client_send_and_read(sess, cmd_line, resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s\n", resp);
    return 0;
}

int client_run_pasv_list(ClientSession *sess, const char *cmd_line, const char *header)
{
    int dfd = client_open_pasv_data(sess);
    char resp[PROTO_MAX_LINE_LEN];
    if (client_send_and_read(sess, cmd_line, resp, sizeof(resp)) <= 0) {
        if (dfd >= 0) {
            close(dfd);
        }
        return 1;
    }

    if (client_parse_code(resp) != RESP_TRANSFER_READY) {
        if (dfd >= 0) {
            close(dfd);
        }
        printf("<< %s\n", resp);
        return 0;
    }

    char *data = NULL;
    size_t len = 0;
    if (dfd >= 0) {
        (void)client_read_data_to_buffer(dfd, &data, &len);
        close(dfd);
    }

    if (net_read_line_blocking(sess->socket_fd, &sess->stream, resp, sizeof(resp)) <= 0) {
        free(data);
        return 1;
    }
    printf("<< %s\n", resp);
    if (data != NULL && len > 0) {
        if (header != NULL) {
            printf("%s\n", header);
        }
        printf("%s", data);
    } else if (header != NULL) {
        puts("(empty)");
    }
    free(data);
    return 0;
}
