#include "client_handler.h"
#include "auth_handlers.h"
#include "file_handlers.h"
#include "../util/logger.h"
#include "../util/server_utils.h"
#include "../../common/constants.h"
#include "group_handlers.h"
#include "fs_commands.h"
#include "../db/database.h"
#include "../main.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Gửi chuỗi phản hồi gọn hơn thay vì lặp lại strlen(). */
static void send_text(int client_fd, const char* msg) {
    send_all(client_fd, msg, strlen(msg));
}

/* Lấy user_id hiện tại của client_fd (-1 nếu chưa đăng nhập). */
static long get_current_user_id(int client_fd) {
    long uid = -1;
    pthread_mutex_lock(&session_mutex);
    for (Session* s = head; s != NULL; s = s->next) {
        if (s->client_fd == client_fd) {
            if (s->logged_in) uid = s->user_id;
            break;
        }
    }
    pthread_mutex_unlock(&session_mutex);
    return uid;
}

/* Ghi log ngắn gọn cho các lệnh (không dùng cho lệnh chứa mật khẩu). */
static void log_cmd(int client_fd, const char* action, long group_id,
                    long target_id, const char* status, const char* detail) {
    log_activity(get_current_user_id(client_fd), "client", action,
                 group_id, target_id, status, detail);
}

/* Đăng xuất: tìm session của client_fd rồi xóa trạng thái đăng nhập. */
static void handle_logout_local(int client_fd) {
    long uid = -1;
    int logged_out = 0;

    /* Bước 1: Khóa mutex, tìm session và reset các trường về mặc định. */
    pthread_mutex_lock(&session_mutex);
    for (Session* s = head; s != NULL; s = s->next) {
        if (s->client_fd == client_fd) {
            if (s->logged_in) {
                uid = s->user_id;
                s->logged_in = 0;
                s->user_id = -1;
                s->current_group_id = -1;
                s->current_entry_id = 0;
                s->current_dir[0] = '\0';
                logged_out = 1;
            }
            break;
        }
    }
    pthread_mutex_unlock(&session_mutex);

    /* Bước 2: Gửi phản hồi và ghi log. */
    if (!logged_out) {
        send_text(client_fd, "452 Session Invalid\r\n\r\n");
        log_activity(-1, "client", "LOGOUT", 0, 0, "FAIL", "not logged in");
        return;
    }
    send_text(client_fd, "212 Logout Successful\r\n\r\n");
    log_activity(uid, "client", "LOGOUT", 0, uid, "OK", "logout");
}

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

        // Auth stub
        if (strcmp(command, "LOGIN") == 0) {
            /* Cú pháp: LOGIN <username> <password> */
            char cmd[32], username[MAX_USERNAME_LENGTH + 1], password[MAX_PASSWORD_LENGTH + 1], extra;
            int n = sscanf(buf, "%31s %64s %32s %c", cmd, username, password, &extra);
            if (n == 1)      send_text(client_fd, "512 Username Missing\r\n\r\n");
            else if (n == 2) send_text(client_fd, "513 Password Missing\r\n\r\n");
            else if (n == 3) handle_login(client_fd, &head, username, password, conn, &session_mutex);
            else             send_text(client_fd, "500 Server Error\r\n\r\n");
            continue;
        } else if (strcmp(command, "REGISTER") == 0) {
            /* Cú pháp: REGISTER <username> <password> */
            char cmd[32], username[MAX_USERNAME_LENGTH + 1], password[MAX_PASSWORD_LENGTH + 1], extra;
            int n = sscanf(buf, "%31s %64s %32s %c", cmd, username, password, &extra);
            if (n == 1)      send_text(client_fd, "512 Username Missing\r\n\r\n");
            else if (n == 2) send_text(client_fd, "513 Password Missing\r\n\r\n");
            else if (n == 3) handle_register(client_fd, &head, username, password, conn, &session_mutex);
            else             send_text(client_fd, "500 Server Error\r\n\r\n");
            continue;
        } else if (strcmp(command, "LOGOUT") == 0) {
            /* Cú pháp: LOGOUT (không có tham số) */
            char cmd[32], extra;
            if (sscanf(buf, "%31s %c", cmd, &extra) != 1) {
                send_text(client_fd, "500 Server Error\r\n\r\n");
            } else {
                handle_logout_local(client_fd);
            }
            continue;
        } else if (strcmp(command, "QUIT") == 0) {
            /* Cú pháp: QUIT (không có tham số) */
            char cmd[32], extra;
            if (sscanf(buf, "%31s %c", cmd, &extra) != 1) {
                send_text(client_fd, "500 Server Error\r\n\r\n");
                continue;
            }
            log_cmd(client_fd, "QUIT", 0, 0, "OK", "quit");
            send_text(client_fd, "201 User Disconnected\r\n\r\n");
            break;
        }

        // User stub
        if (strcmp(command, "WHOAMI") == 0) {
            /* Cú pháp: WHOAMI (không có tham số) */
            char cmd[32], extra;
            if (sscanf(buf, "%31s %c", cmd, &extra) != 1) {
                send_text(client_fd, "500 Server Error\r\n\r\n");
            } else {
                handle_whoami(client_fd, &head, conn, &session_mutex);
            }
            continue;
        } else if (strcmp(command, "CHANGE_USERNAME") == 0) {
            /* Cú pháp: CHANGE_USERNAME <new_username> */
            char cmd[32], new_username[MAX_USERNAME_LENGTH + 1], extra;
            int n = sscanf(buf, "%31s %64s %c", cmd, new_username, &extra);
            if (n == 1)      send_text(client_fd, "512 Username Missing\r\n\r\n");
            else if (n == 2) handle_update_username(client_fd, &head, new_username, conn, &session_mutex);
            else             send_text(client_fd, "500 Server Error\r\n\r\n");
            continue;
        } else if (strcmp(command, "CHANGE_PASSWORD") == 0) {
            /* Cú pháp: CHANGE_PASSWORD <new_password> hoặc <old_password> <new_password> */
            char cmd[32], arg1[MAX_PASSWORD_LENGTH + 1], arg2[MAX_PASSWORD_LENGTH + 1], extra;
            int n = sscanf(buf, "%31s %32s %32s %c", cmd, arg1, arg2, &extra);
            if (n == 1)      send_text(client_fd, "513 Password Missing\r\n\r\n");
            else if (n == 2) handle_change_password(client_fd, &head, NULL, arg1, conn, &session_mutex);
            else if (n == 3) handle_change_password(client_fd, &head, arg1, arg2, conn, &session_mutex);
            else             send_text(client_fd, "500 Server Error\r\n\r\n");
            continue;
        }

        // Group-related commands
        if (strcmp(command, "GROUP_LIST") == 0) {
            char extra;
            if (sscanf(buf, "%31s %c", command, &extra) != 1) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            log_cmd(client_fd, "GROUP_LIST", 0, 0, "INFO", "list groups");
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
            log_cmd(client_fd, "GROUP_CREATE", 0, 0, "INFO", group_name);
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
            log_cmd(client_fd, "GROUP_LEAVE", group_id, 0, "INFO", "leave group");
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
            log_cmd(client_fd, "MEMBER_LIST", group_id, 0, "INFO", "list members");
            handle_list_all_members(client_fd, &head, group_id, conn, &session_mutex);
            continue;
        } else if (strcmp(command, "SEARCH_GROUP") == 0) {
            char cmd[32], keyword[MAX_GROUP_NAME_LENGTH];
            char extra;
            if (sscanf(buf, "%31s %63s %c", cmd, keyword, &extra) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            log_cmd(client_fd, "SEARCH_GROUP", 0, 0, "INFO", keyword);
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
            log_cmd(client_fd, "GROUP_JOIN", group_id, 0, "INFO", "join request");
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
            log_cmd(client_fd, "REQUEST_PROCESS", group_id, user_id, "INFO", action);
            handle_process_request(client_fd, &head, group_id, user_id, action, conn, &session_mutex);

            continue;
        } else if (strcmp(command, "REQUEST_LIST") == 0) {
            char cmd[32];
            long group_id;
            if (sscanf(buf, "%31s %ld", cmd, &group_id) != 2) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            log_cmd(client_fd, "REQUEST_LIST", group_id, 0, "INFO", "list requests");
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
            log_cmd(client_fd, "INVITE", group_id, user_id, "INFO", "invite user");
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
            log_cmd(client_fd, "INVITE_PROCESS", group_id, 0, "INFO", action);
            handle_process_invite(client_fd, &head, group_id, action, conn, &session_mutex);
            continue;
        } else if (strcmp(command, "INVITE_LIST") == 0) {
            char cmd[32];
            char extra;
            if (sscanf(buf, "%31s %c", cmd, &extra) != 1) {
                send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
                continue;
            }
            log_cmd(client_fd, "INVITE_LIST", 0, 0, "INFO", "list invites");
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

            log_cmd(client_fd, "UPLOAD", group_id, parent_id, "INFO", filename);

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

            log_cmd(client_fd, "DOWNLOAD", 0, entry_id, "INFO", "download file");

            handle_download_file(client_fd, &head, conn, entry_id);
            continue;
        } else {
            log_cmd(client_fd, "UNKNOWN", 0, 0, "FAIL", command);
            send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
            continue;
        }

        send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
    }

    db_disconnect(conn);
    return NULL;
}
