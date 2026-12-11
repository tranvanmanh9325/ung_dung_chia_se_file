#include "client_handler.h"
#include "../util/server_utils.h"
#include "../../common/constants.h"
#include "../db/database.h"
#include "../main.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void* handle_client(void* arg) {
    int client_fd = *(int*) arg;
    char buf[1024];

    // Setup DB connector to client thread
    PGconn* conn = db_connect();

    while (1) {
        int recv_result = recv_until_delimiter(client_fd, buf, sizeof(buf), "\r\n");

        if (recv_result < 0) {
            send_all(client_fd, "500 Server Error\r\n\r\n", 21);
            continue;
        }

        // Group-related commands
        if (strncmp(buf, "GROUP_LIST", 10) == 0) {
            char cmd[32];
            if (sscanf(buf, "%s", cmd) != 1) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
                continue;
            }
            char res[BUFFER_SIZE];
            handle_see_all_groups(client_fd, &head, conn, res, &session_mutex);
            send_all(client_fd, res, strlen(res));
            continue;
        } else if (strncmp(buf, "GROUP_CREATE", 12) == 0) {
            char cmd[32], group_name[MAX_GROUP_NAME_LENGTH];
            if (sscanf(buf, "%s %s", cmd, group_name) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
                continue;
            }
            char res[BUFFER_SIZE];
            handle_create_group(client_fd, &head, conn, group_name, res, &session_mutex);
            send_all(client_fd, res, strlen(res));
            continue;
        } else if (strncmp(buf, "GROUP_LEAVE", 11) == 0) {
            char cmd[32];
            long group_id;
            if (sscanf(buf, "%s %ld", cmd, group_id) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
                continue;
            }
            char res[BUFFER_SIZE];
            handle_leave_group(client_fd, &head, group_id, conn, res, &session_mutex);
            send_all(client_fd, res, strlen(res));
            continue;
        } else if (strncmp(buf, "MEMBER_LIST", 11) == 0) {
            char cmd[32];
            long group_id;
            if (sscanf(buf, "%s %ld", cmd, group_id) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
                continue;
            }

            char res[BUFFER_SIZE];
            handle_list_all_members(client_fd, &head, group_id, conn, res, &session_mutex);
            send_all(client_fd, res, strlen(res));
            continue;
        } else if (strncmp(buf, "SEARCH_GROUP", 12) == 0) {
            
        }

        // Request related commands
        if (strncmp(buf, "GROUP_JOIN", 10) == 0) {
            char cmd[32];
            long group_id;
            if (sscanf(buf, "%s %ld", cmd, group_id) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
            }
            char res[BUFFER_SIZE];
            handle_create_request(client_fd, &head, group_id, conn, res, &session_mutex);
            send_all(client_fd, res, strlen(res));
            continue;
        } else if (strncmp(buf, "REQUEST_PROCESS", 15) == 0) {
            char cmd[32];
            long group_id;
            long user_id;
            char action[16];

            if (sscanf(buf, "%31s %ld %ld %15s", cmd, &group_id, &user_id, action) != 4) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
                continue;
            }

            char res[BUFFER_SIZE];

            handle_process_request(client_fd, &head, group_id, user_id, action, conn, res, &session_mutex);

            send_all(client_fd, res, strlen(res));
            continue;
        }

        // Invite related commands
        if (strncmp(buf, "INVITE", 6) == 0) {
            char cmd[32];
            long group_id, user_id;
            if (sscanf(buf, "%s %ld %ld", cmd, group_id, user_id) != 3) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
            }
            char res[BUFFER_SIZE];
            handle_create_invite(client_fd, &head, group_id, user_id, conn, res, &session_mutex);
            send_all(client_fd, res, strlen(res));
            continue;
        } else if (strncmp(buf, "INVITE_PROCESS", 6) == 0) {
            char cmd[32], action[16];
            long group_id;
            if (sscanf(buf, "%s %ld %s", cmd, group_id, action) != 3) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
            }
            char res[BUFFER_SIZE];
            handle_process_invite(client_fd, &head, group_id, action, conn, res, &session_mutex);
            send_all(client_fd, res, strlen(res));
            continue;
        } else if (strncmp(buf, "INVITE_LIST", 11) == 0) {
            char cmd[32];
            if (sscanf(buf, "%s", cmd) != 1) {
                send_all(client_fd, "500 Server Error\r\n\r\n", 21);
            }
            char res[BUFFER_SIZE];
            handle_list_invites(client_fd, &head, conn, res, &session_mutex);
            send_all(client_fd, res, strlen(res));
            continue;
        }
    }
 
}
