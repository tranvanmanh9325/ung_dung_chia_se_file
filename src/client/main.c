#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../common/net_io.h"
#include "../common/protocol.h"

static void print_usage(const char *prog)
{
    printf("Usage: %s [--host <ip>] [--port <port>] [--version]\n", prog);
}

static void print_menu_help(void)
{
    puts("Commands / Shortcuts:");
    puts("  1 | REGISTER <username> <password>");
    puts("  2 | LOGIN <username> <password>");
    puts("  3 | WHOAMI (hoac PROFILE)");
    puts("  4 | CHANGE_PASSWORD <old_password> <new_password>");
    puts("  5 | LOGOUT");
    puts("  6 | PASV");
    puts("  0 | QUIT");
    puts("  help - Hien thi huong dan; hoac nhap truc tiep lenh giao thuc bat ky.");
}

static void trim_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

static bool prompt_field(const char *label, char *buf, size_t size)
{
    printf("%s", label);
    fflush(stdout);
    if (fgets(buf, (int)size, stdin) == NULL) {
        return false;
    }
    trim_newline(buf);
    return true;
}

static int connect_to_server(const char *host, uint16_t port)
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

int main(int argc, char **argv)
{
    const char *host = "127.0.0.1";
    uint16_t port = PROTO_DEFAULT_PORT;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--version") == 0) {
            return puts("FileShare client") == EOF;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = (uint16_t)atoi(argv[++i]);
        } else {
            fprintf(stderr, "Unknown or incomplete option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    int fd = connect_to_server(host, port);
    if (fd < 0) {
        return 1;
    }

    net_stream_t stream;
    net_stream_init(&stream);

    char resp[PROTO_MAX_LINE_LEN];
    int rc = net_read_line_blocking(fd, &stream, resp, sizeof(resp));
    if (rc <= 0) {
        fprintf(stderr, "Server closed connection unexpectedly.\n");
        close(fd);
        return 1;
    }
    printf("<< %s\n", resp);

    print_menu_help();

    char input[PROTO_MAX_LINE_LEN - 4];
    char cmd_line[PROTO_MAX_LINE_LEN];

    for (;;) {
        printf("fileshare> ");
        fflush(stdout);
        if (fgets(input, sizeof(input), stdin) == NULL) {
            snprintf(cmd_line, sizeof(cmd_line), "QUIT\r\n");
        } else {
            trim_newline(input);
            if (input[0] == '\0') {
                continue;
            }
            if (strcmp(input, "help") == 0 || strcmp(input, "?") == 0) {
                print_menu_help();
                continue;
            } else if (strcmp(input, "1") == 0) {
                char u[128], p[256];
                if (!prompt_field("Username: ", u, sizeof(u)) ||
                    !prompt_field("Password: ", p, sizeof(p))) {
                    break;
                }
                snprintf(cmd_line, sizeof(cmd_line), "REGISTER %s %s\r\n", u, p);
            } else if (strcmp(input, "2") == 0) {
                char u[128], p[256];
                if (!prompt_field("Username: ", u, sizeof(u)) ||
                    !prompt_field("Password: ", p, sizeof(p))) {
                    break;
                }
                snprintf(cmd_line, sizeof(cmd_line), "LOGIN %s %s\r\n", u, p);
            } else if (strcmp(input, "3") == 0) {
                snprintf(cmd_line, sizeof(cmd_line), "WHOAMI\r\n");
            } else if (strcmp(input, "4") == 0) {
                char old_p[256], new_p[256];
                if (!prompt_field("Old password: ", old_p, sizeof(old_p)) ||
                    !prompt_field("New password: ", new_p, sizeof(new_p))) {
                    break;
                }
                snprintf(cmd_line, sizeof(cmd_line), "CHANGE_PASSWORD %s %s\r\n", old_p, new_p);
            } else if (strcmp(input, "5") == 0) {
                snprintf(cmd_line, sizeof(cmd_line), "LOGOUT\r\n");
            } else if (strcmp(input, "6") == 0) {
                snprintf(cmd_line, sizeof(cmd_line), "PASV\r\n");
            } else if (strcmp(input, "0") == 0) {
                snprintf(cmd_line, sizeof(cmd_line), "QUIT\r\n");
            } else {
                if (strlen(input) + 3 > sizeof(cmd_line)) {
                    fprintf(stderr, "Command too long.\n");
                    continue;
                }
                snprintf(cmd_line, sizeof(cmd_line), "%s\r\n", input);
            }
        }

        size_t send_len = strlen(cmd_line);
        if (net_send_all(fd, cmd_line, send_len) != (ssize_t)send_len) {
            fprintf(stderr, "Failed to send command to server.\n");
            break;
        }

        rc = net_read_line_blocking(fd, &stream, resp, sizeof(resp));
        if (rc == 0) {
            puts("Server closed connection.");
            break;
        }
        if (rc < 0) {
            fprintf(stderr, "Error reading response from server.\n");
            break;
        }

        printf("<< %s\n", resp);
        if (strncmp(resp, "201", 3) == 0 || strncmp(resp, "450", 3) == 0) {
            break;
        }
    }

    close(fd);
    return 0;
}
