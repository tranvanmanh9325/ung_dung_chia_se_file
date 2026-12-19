#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../common/protocol.h"
#include "handlers/client_handler.h"
#include "util/client_utils.h"

static void print_usage(const char *prog)
{
    printf("Usage: %s [--host <ip>] [--port <port>] [--version]\n", prog);
}

static void print_menu_help(void)
{
    puts("=== FileShare Client Menu ===");
    puts("[Auth]");
    puts("  1  | REGISTER <user> <pass>          2  | LOGIN <user> <pass>");
    puts("  3  | WHOAMI                          4  | CHANGE_PASSWORD <old> <new>");
    puts("  5  | LOGOUT                          0  | QUIT");
    puts("[Groups]");
    puts("  6  | GROUP_CREATE <name>             7  | GROUP_LIST (my groups)");
    puts("  8  | GROUP_LIST ALL                  9  | GROUP_SELECT <group_id>");
    puts("  10 | GROUP_INFO <group_id>           11 | MEMBER_LIST <group_id>");
    puts("  12 | GROUP_JOIN <group_id>           13 | REQUEST_LIST <group_id>");
    puts("  14 | REQUEST_PROCESS <gid> <uid> <ACCEPT|REJECT>");
    puts("  15 | INVITE <gid> <uid>              16 | INVITE_LIST");
    puts("  17 | INVITE_PROCESS <gid> <ACCEPT|REJECT>");
    puts("  18 | GROUP_LEAVE <group_id>          19 | GROUP_REMOVE <gid> <uid>");
    puts("[Directories & Files]");
    puts("  20 | PWD                             21 | CWD <dir_id>");
    puts("  22 | LIST [dir_id]                   23 | MKDIR <parent_id> <name>");
    puts("  24 | RENAME_DIR <dir_id> <new_name>  25 | RMDIR <dir_id>");
    puts("  26 | COPY_DIR <src_id> <dst_id>      27 | MOVE_DIR <src_id> <dst_id>");
    puts("  28 | UPLOAD <local_path> [name]      29 | DOWNLOAD <file_id> <local_path>");
    puts("  30 | RENAME <file_id> <new_name>     31 | DELETE <file_id>");
    puts("  32 | COPY <file_id> <dst_dir_id>     33 | MOVE <file_id> <dst_dir_id>");
    puts("Type 'help' for this menu, or enter any raw protocol command directly.");
}

static int dispatch_shortcut_or_raw(ClientSession *sess, const char *input)
{
    if (strcmp(input, "help") == 0 || strcmp(input, "?") == 0) {
        print_menu_help();
        return 0;
    }
    if (strcmp(input, "0") == 0) return client_handle_quit(sess);
    if (strcmp(input, "1") == 0) return client_handle_register(sess);
    if (strcmp(input, "2") == 0) return client_handle_login(sess);
    if (strcmp(input, "3") == 0) return client_handle_whoami(sess);
    if (strcmp(input, "4") == 0) return client_handle_change_password(sess);
    if (strcmp(input, "5") == 0) return client_handle_logout(sess);
    if (strcmp(input, "6") == 0) return client_handle_group_create(sess);
    if (strcmp(input, "7") == 0) return client_handle_group_list(sess, false);
    if (strcmp(input, "8") == 0) return client_handle_group_list(sess, true);
    if (strcmp(input, "9") == 0) return client_handle_group_select(sess);
    if (strcmp(input, "10") == 0) return client_handle_group_info(sess);
    if (strcmp(input, "11") == 0) return client_handle_member_list(sess);
    if (strcmp(input, "12") == 0) return client_handle_group_join(sess);
    if (strcmp(input, "13") == 0) return client_handle_request_list(sess);
    if (strcmp(input, "14") == 0) return client_handle_request_process(sess);
    if (strcmp(input, "15") == 0) return client_handle_invite(sess);
    if (strcmp(input, "16") == 0) return client_handle_invite_list(sess);
    if (strcmp(input, "17") == 0) return client_handle_invite_process(sess);
    if (strcmp(input, "18") == 0) return client_handle_group_leave(sess);
    if (strcmp(input, "19") == 0) return client_handle_group_remove(sess);
    if (strcmp(input, "20") == 0) return client_handle_pwd(sess);
    if (strcmp(input, "21") == 0) return client_handle_cwd(sess);
    if (strcmp(input, "22") == 0) return client_handle_list(sess, NULL);
    if (strcmp(input, "23") == 0) return client_handle_mkdir(sess);
    if (strcmp(input, "24") == 0) return client_handle_rename_dir(sess);
    if (strcmp(input, "25") == 0) return client_handle_rmdir(sess);
    if (strcmp(input, "26") == 0) return client_handle_copy_dir(sess);
    if (strcmp(input, "27") == 0) return client_handle_move_dir(sess);
    if (strcmp(input, "28") == 0) return client_handle_upload(sess, NULL, NULL);
    if (strcmp(input, "29") == 0) return client_handle_download(sess, NULL, NULL);
    if (strcmp(input, "30") == 0) return client_handle_rename_file(sess);
    if (strcmp(input, "31") == 0) return client_handle_delete_file(sess);
    if (strcmp(input, "32") == 0) return client_handle_copy_file(sess);
    if (strcmp(input, "33") == 0) return client_handle_move_file(sess);

    /* Automated PASV handling for raw UPLOAD / DOWNLOAD / LIST commands */
    proto_command_t parsed;
    if (proto_parse_line(input, &parsed) == 0) {
        if (strcmp(parsed.cmd, "UPLOAD") == 0 && parsed.argc >= 1 && parsed.argc <= 2) {
            return client_handle_upload(sess, parsed.argv[0], parsed.argc == 2 ? parsed.argv[1] : NULL);
        }
        if (strcmp(parsed.cmd, "DOWNLOAD") == 0 && parsed.argc == 2) {
            return client_handle_download(sess, parsed.argv[0], parsed.argv[1]);
        }
        if (strcmp(parsed.cmd, "LIST") == 0 && parsed.argc <= 1) {
            return client_handle_list(sess, parsed.argc == 1 ? parsed.argv[0] : NULL);
        }
    }

    char cmd_line[PROTO_MAX_LINE_LEN];
    char resp[PROTO_MAX_LINE_LEN];
    if (strlen(input) + 3 > sizeof(cmd_line)) {
        fprintf(stderr, "Command too long.\n");
        return 0;
    }
    snprintf(cmd_line, sizeof(cmd_line), "%s\r\n", input);
    if (client_send_and_read(sess, cmd_line, resp, sizeof(resp)) <= 0) {
        puts("Server closed connection.");
        return 1;
    }
    printf("<< %s\n", resp);
    int code = client_parse_code(resp);
    if (code == RESP_DISCONNECTED || code == RESP_SESSION_EXPIRED) {
        return 1;
    }
    return 0;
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

    int fd = client_connect_tcp(host, port);
    if (fd < 0) {
        return 1;
    }

    ClientSession sess;
    memset(&sess, 0, sizeof(sess));
    sess.socket_fd = fd;
    snprintf(sess.server_host, sizeof(sess.server_host), "%s", host);
    snprintf(sess.current_dir, sizeof(sess.current_dir), "/");
    net_stream_init(&sess.stream);

    char resp[PROTO_MAX_LINE_LEN];
    int rc = net_read_line_blocking(fd, &sess.stream, resp, sizeof(resp));
    if (rc <= 0) {
        fprintf(stderr, "Server closed connection unexpectedly.\n");
        close(fd);
        return 1;
    }
    printf("<< %s\n", resp);

    print_menu_help();

    char input[PROTO_MAX_LINE_LEN - 4];
    for (;;) {
        if (sess.logged_in) {
            printf("fileshare(%s@g%ld:%s)> ",
                   sess.username, sess.current_group_id, sess.current_dir);
        } else {
            printf("fileshare> ");
        }
        fflush(stdout);

        if (fgets(input, sizeof(input), stdin) == NULL) {
            (void)client_handle_quit(&sess);
            break;
        }
        client_trim(input);
        if (input[0] == '\0') {
            continue;
        }
        if (dispatch_shortcut_or_raw(&sess, input) != 0) {
            break;
        }
    }

    close(fd);
    return 0;
}
