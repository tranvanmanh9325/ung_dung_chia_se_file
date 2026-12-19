#include "client_handler.h"
#include "file_handlers.h"
#include "../util/server_utils.h"
#include "../../common/constants.h"
#include "group_handlers.h"
#include "fs_commands.h"
#include "auth_handlers.h"
#include "../db/database.h"
#include "../main.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void* handle_client(void* arg) {
    int client_fd = *(int*) arg;
    char buf[1024];

    // Setup DB connector to client thread
    PGconn* conn = db_connect();
    if (conn == NULL) {
        send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
        close(client_fd);
        db_disconnect(conn);
        return NULL;
    }

    while (1) {
        int recv_result = recv_until_terminator(client_fd, buf, sizeof(buf), "\r\n");
        printf("[SERVER] Received command: %s\n", buf);
        fflush(stdout);

        if (recv_result < 0) {
            break;
        }

        char command[32];
        if (sscanf(buf, "%31s", command) != 1) {
            send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
            continue;
        }

        // Authentication and account commands.
        if (strcmp(command, "REGISTER") == 0 || strcmp(command, "LOGIN") == 0) {
            char username[65] = {0};
            char password[256] = {0};
            char extra;
            int parsed = sscanf(buf, "%31s %64s %255s %c", command,
                                username, password, &extra);
            if (parsed < 3) {
                const char *error = parsed < 2
                    ? "512 Username Missing\r\n\r\n"
                    : "513 Password Missing\r\n\r\n";
                send_all(client_fd, error, strlen(error));
            } else if (strcmp(command, "REGISTER") == 0) {
                handle_register(client_fd, &head, username, password, conn, &session_mutex);
            } else {
                handle_login(client_fd, &head, username, password, conn, &session_mutex);
            }
            continue;
        }
        if (strcmp(command, "LOGOUT") == 0) {
            handle_logout(client_fd, &head, &session_mutex);
            continue;
        }

        // User profile commands.
        if (strcmp(command, "WHOAMI") == 0) {
            handle_whoami(client_fd, &head, conn, &session_mutex);
            continue;
        }
        if (strcmp(command, "CHANGE_USERNAME") == 0) {
            char username[65] = {0};
            char extra;
            int parsed = sscanf(buf, "%31s %64s %c", command, username, &extra);
            handle_update_username(client_fd, &head,
                                   parsed >= 2 ? username : "", conn, &session_mutex);
            continue;
        }
        if (strcmp(command, "CHANGE_PASSWORD") == 0) {
            char password[256] = {0};
            char extra;
            int parsed = sscanf(buf, "%31s %255s %c", command, password, &extra);
            handle_change_password(client_fd, &head,
                                   parsed >= 2 ? password : "", conn, &session_mutex);
            continue;
        }

        // Group-related commands
        if (strcmp(command, "GROUP_LIST") == 0) {
            char extra;
            if (sscanf(buf, "%31s %c", command, &extra) != 1) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            handle_see_all_groups(client_fd, &head, conn, &session_mutex);
            continue;
        } else if (strcmp(command, "GROUP_CREATE") == 0) {
            char cmd[32], group_name[MAX_GROUP_NAME_LENGTH];
            char extra;
            int parsed = sscanf(buf, "%31s %63s %c", cmd, group_name, &extra);
            if (parsed != 2) {
                const char* error = parsed == 1
                    ? "550 Group Name Missing\r\n\r\n"
                    : "500 Server Error\r\n\r\n";
                printf("[SERVER] Group creation: Wrong number of arguments.\n");
                send_all(client_fd, error, strlen(error));
                continue;
            }
            handle_create_group(client_fd, &head, conn, group_name, &session_mutex);
            continue;
        } else if (strcmp(command, "GROUP_LEAVE") == 0) {
            char cmd[32];
            long group_id;
            char extra;
            if (sscanf(buf, "%31s %ld %c", cmd, &group_id, &extra) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            handle_leave_group(client_fd, &head, group_id, conn, &session_mutex);
            continue;
        } else if (strcmp(command, "MEMBER_LIST") == 0) {
            char cmd[32];
            long group_id;
            char extra;
            if (sscanf(buf, "%31s %ld %c", cmd, &group_id, &extra) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }

            handle_list_all_members(client_fd, &head, group_id, conn, &session_mutex);
            continue;
        } else if (strcmp(command, "SEARCH_GROUP") == 0) {
            char cmd[32], keyword[MAX_GROUP_NAME_LENGTH];
            char extra;
            if (sscanf(buf, "%31s %63s %c", cmd, keyword, &extra) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            handle_search_group(client_fd, &head, conn, keyword, &session_mutex);
            continue;
        }

        // Request related commands
        if (strcmp(command, "GROUP_JOIN") == 0) {
            char cmd[32];
            long group_id;
            char extra;
            if (sscanf(buf, "%31s %ld %c", cmd, &group_id, &extra) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            handle_create_request(client_fd, &head, group_id, conn, &session_mutex);
            continue;
        } else if (strcmp(command, "REQUEST_PROCESS") == 0) {
            char cmd[32];
            long group_id;
            long user_id;
            char action[16];
            char extra;

            if (sscanf(buf, "%31s %ld %ld %15s %c", cmd, &group_id, &user_id, action, &extra) != 4) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }

            handle_process_request(client_fd, &head, group_id, user_id, action, conn, &session_mutex);

            continue;
        } else if (strcmp(command, "REQUEST_LIST") == 0) {
            char cmd[32];
            long group_id;

            if (sscanf(buf, "%31s %ld", cmd, &group_id) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }

            handle_list_requests(client_fd, &head, group_id, conn, &session_mutex);
            continue;
        }

        // Invite related commands
        if (strcmp(command, "INVITE") == 0) {
            char cmd[32];
            long group_id, user_id;
            char extra;
            if (sscanf(buf, "%31s %ld %ld %c", cmd, &group_id, &user_id, &extra) != 3) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            handle_create_invite(client_fd, &head, group_id, user_id, conn, &session_mutex);
            continue;
        } else if (strcmp(command, "INVITE_PROCESS") == 0) {
            char cmd[32], action[16];
            long group_id;
            char extra;
            if (sscanf(buf, "%31s %ld %15s %c", cmd, &group_id, action, &extra) != 3) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            handle_process_invite(client_fd, &head, group_id, action, conn, &session_mutex);
            continue;
        } else if (strcmp(command, "INVITE_LIST") == 0) {
            char cmd[32];
            char extra;
            if (sscanf(buf, "%31s %c", cmd, &extra) != 1) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            handle_list_invites(client_fd, &head, conn, &session_mutex);
            continue;
        }

        // Directory, member, file, and directory-tree operations
        if (try_dispatch_fs_cmd(client_fd, &head, conn, &session_mutex, command, buf)) {
            continue;
        }

        // File transfer commands
        if (strcmp(command, "UPLOAD") == 0) {
            
            char cmd[32];
            char filename[MAX_ENTRY_NAME_LENGTH + 1];
            long group_id, parent_id;
            size_t filesize;
            char extra;

            if (sscanf(buf, "%31s %ld %ld %256s %zu %c", cmd,
                    &group_id, &parent_id,
                    filename, &filesize, &extra) != 5) {

                send_all(client_fd, "500 Server Error\r\n\r\n",
                        strlen("500 Server Error\r\n\r\n"));
                continue;
            }

            printf("[SERVER] UPLOAD dispatched\n");
            fflush(stdout);
            handle_upload_file(client_fd, &head, conn, group_id, filename,
                                parent_id, filesize);
            continue;
        } else if (strcmp(command, "DOWNLOAD") == 0) {
            char cmd[32];
            long entry_id;
            char extra;

            if (sscanf(buf, "%31s %ld %c", cmd, &entry_id, &extra) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }

            handle_download_file(client_fd, &head, conn, entry_id);
            continue;
        } else {
            send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
            continue;
        }

        send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
    }

    db_disconnect(conn);
    return NULL;
}
