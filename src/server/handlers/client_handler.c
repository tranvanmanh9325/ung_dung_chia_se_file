#include "client_handler.h"
#include "auth_handlers.h"
#include "file_handlers.h"
#include "group_handlers.h"
#include "../db/database.h"
#include "../main.h"
#include "../util/authz.h"
#include "../util/logger.h"
#include "../util/server_utils.h"
#include "../../common/constants.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Không in mật khẩu ra màn hình server. */
static int is_sensitive_command(const char* command) {
    return (strcmp(command, "REGISTER") == 0 ||
            strcmp(command, "LOGIN") == 0 ||
            strcmp(command, "CHANGE_PASSWORD") == 0);
}

/* Tìm user_id hiện tại của client (nếu đã đăng nhập), ngược lại trả -1. */
static long get_logged_in_user_id(int client_fd) {
    long uid = -1;
    pthread_mutex_lock(&session_mutex);
    for (Session* s = head; s != NULL; s = s->next) {
        if (s->client_fd == client_fd && s->logged_in) {
            uid = s->user_id;
            break;
        }
    }
    pthread_mutex_unlock(&session_mutex);
    return uid;
}

/* =====================================================================
 * NHÓM A: Xử lý các lệnh đăng ký / đăng nhập / tài khoản / thoát.
 * Trả về:
 *   -1 = client muốn ngắt kết nối (QUIT/EXIT)
 *    1 = đã xử lý xong lệnh
 *    0 = không phải lệnh auth, chuyển xuống hàm nhóm/file
 * ===================================================================== */
static int handle_auth_command(
    int client_fd,
    const char* command,
    const char* buf,
    const char* ip,
    PGconn* conn
) {
    if (strcmp(command, "QUIT") == 0 || strcmp(command, "EXIT") == 0) {
        send_response(client_fd, "201 User Disconnected\r\n\r\n");
        return -1;
    }

    if (strcmp(command, "REGISTER") == 0) {
        char cmd[32], user[MAX_USERNAME_LENGTH + 1], pass[MAX_PASSWORD_LENGTH + 1], extra;
        int n = sscanf(buf, "%31s %64s %32s %c", cmd, user, pass, &extra);
        if (n == 1) {
            send_response(client_fd, "512 Username Missing\r\n\r\n");
            log_activity(-1, ip, "REGISTER", 0, 0, "FAIL", "missing username");
        } else if (n == 2) {
            send_response(client_fd, "513 Password Missing\r\n\r\n");
            log_activity(-1, ip, "REGISTER", 0, 0, "FAIL", "missing password");
        } else if (n == 3) {
            handle_register(client_fd, &head, user, pass, conn, &session_mutex);
        } else {
            send_response(client_fd, "500 Server Error\r\n\r\n");
        }
        return 1;
    }

    if (strcmp(command, "LOGIN") == 0) {
        char cmd[32], user[MAX_USERNAME_LENGTH + 1], pass[MAX_PASSWORD_LENGTH + 1], extra;
        int n = sscanf(buf, "%31s %64s %32s %c", cmd, user, pass, &extra);
        if (n == 1) {
            send_response(client_fd, "512 Username Missing\r\n\r\n");
            log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "missing username");
        } else if (n == 2) {
            send_response(client_fd, "513 Password Missing\r\n\r\n");
            log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "missing password");
        } else if (n == 3) {
            handle_login(client_fd, &head, user, pass, conn, &session_mutex);
        } else {
            send_response(client_fd, "500 Server Error\r\n\r\n");
        }
        return 1;
    }

    if (strcmp(command, "LOGOUT") == 0) {
        char cmd[32], extra;
        if (sscanf(buf, "%31s %c", cmd, &extra) != 1) {
            send_response(client_fd, "500 Server Error\r\n\r\n");
        } else {
            handle_logout(client_fd, &head, &session_mutex);
        }
        return 1;
    }

    if (strcmp(command, "WHOAMI") == 0) {
        char cmd[32], extra;
        if (sscanf(buf, "%31s %c", cmd, &extra) != 1) {
            send_response(client_fd, "500 Server Error\r\n\r\n");
        } else {
            handle_whoami(client_fd, &head, conn, &session_mutex);
        }
        return 1;
    }

    if (strcmp(command, "CHANGE_USERNAME") == 0) {
        char cmd[32], new_name[MAX_USERNAME_LENGTH + 1], extra;
        int n = sscanf(buf, "%31s %64s %c", cmd, new_name, &extra);
        if (n == 1) {
            send_response(client_fd, "512 Username Missing\r\n\r\n");
        } else if (n == 2) {
            handle_update_username(client_fd, &head, new_name, conn, &session_mutex);
        } else {
            send_response(client_fd, "500 Server Error\r\n\r\n");
        }
        return 1;
    }

    if (strcmp(command, "CHANGE_PASSWORD") == 0) {
        char cmd[32], arg1[MAX_PASSWORD_LENGTH + 1], arg2[MAX_PASSWORD_LENGTH + 1], extra;
        int n = sscanf(buf, "%31s %32s %32s %c", cmd, arg1, arg2, &extra);
        if (n == 1) {
            send_response(client_fd, "513 Password Missing\r\n\r\n");
        } else if (n == 2) {
            handle_change_password(client_fd, &head, NULL, arg1, conn, &session_mutex);
        } else if (n == 3) {
            handle_change_password(client_fd, &head, arg1, arg2, conn, &session_mutex);
        } else {
            send_response(client_fd, "500 Server Error\r\n\r\n");
        }
        return 1;
    }

    return 0;
}

/* =====================================================================
 * NHÓM B: Chuyển lệnh nhóm / yêu cầu / lời mời / file qua cổng authz.
 * Mọi lệnh ở đây đều đi qua authz_check_command() trước khi gọi handler.
 * ===================================================================== */
static void handle_group_and_file_command(
    int client_fd,
    const char* command,
    const char* buf,
    const char* ip,
    PGconn* conn
) {
    char cmd[32], extra;
    long uid = -1;

    if (strcmp(command, "GROUP_LIST") == 0) {
        if (sscanf(buf, "%31s %c", cmd, &extra) != 1) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, 0, &uid) < 0) return;
        handle_see_all_groups(client_fd, &head, conn, &session_mutex);
        log_activity(uid, ip, command, 0, 0, "INFO", "dispatched");
        return;
    }

    if (strcmp(command, "GROUP_CREATE") == 0) {
        char group_name[MAX_GROUP_NAME_LENGTH];
        int n = sscanf(buf, "%31s %63s %c", cmd, group_name, &extra);
        if (n == 1) {
            send_response(client_fd, "550 Group Name Missing\r\n\r\n");
            return;
        }
        if (n != 2) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, 0, &uid) < 0) return;
        handle_create_group(client_fd, &head, conn, group_name, &session_mutex);
        log_activity(uid, ip, command, 0, 0, "INFO", group_name);
        return;
    }

    if (strcmp(command, "GROUP_LEAVE") == 0) {
        long group_id;
        if (sscanf(buf, "%31s %ld %c", cmd, &group_id, &extra) != 2) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, group_id, &uid) < 0) return;
        handle_leave_group(client_fd, &head, group_id, conn, &session_mutex);
        log_activity(uid, ip, command, group_id, 0, "INFO", "dispatched");
        return;
    }

    if (strcmp(command, "MEMBER_LIST") == 0) {
        long group_id;
        if (sscanf(buf, "%31s %ld %c", cmd, &group_id, &extra) != 2) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, group_id, &uid) < 0) return;
        handle_list_all_members(client_fd, &head, group_id, conn, &session_mutex);
        log_activity(uid, ip, command, group_id, 0, "INFO", "dispatched");
        return;
    }

    if (strcmp(command, "SEARCH_GROUP") == 0) {
        char keyword[MAX_GROUP_NAME_LENGTH];
        if (sscanf(buf, "%31s %63s %c", cmd, keyword, &extra) != 2) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, 0, &uid) < 0) return;
        handle_search_group(client_fd, &head, conn, keyword, &session_mutex);
        log_activity(uid, ip, command, 0, 0, "INFO", keyword);
        return;
    }

    if (strcmp(command, "GROUP_JOIN") == 0) {
        long group_id;
        if (sscanf(buf, "%31s %ld %c", cmd, &group_id, &extra) != 2) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, 0, &uid) < 0) return;
        handle_create_request(client_fd, &head, group_id, conn, &session_mutex);
        log_activity(uid, ip, command, group_id, 0, "INFO", "dispatched");
        return;
    }

    if (strcmp(command, "REQUEST_PROCESS") == 0) {
        long group_id, target_user_id;
        char action[16];
        if (sscanf(buf, "%31s %ld %ld %15s %c", cmd, &group_id, &target_user_id, action, &extra) != 4) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, group_id, &uid) < 0) return;
        handle_process_request(client_fd, &head, group_id, target_user_id, action, conn, &session_mutex);
        log_activity(uid, ip, command, group_id, target_user_id, "INFO", action);
        return;
    }

    if (strcmp(command, "REQUEST_LIST") == 0) {
        long group_id;
        if (sscanf(buf, "%31s %ld", cmd, &group_id) != 2) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, group_id, &uid) < 0) return;
        handle_list_requests(client_fd, &head, group_id, conn, &session_mutex);
        log_activity(uid, ip, command, group_id, 0, "INFO", "dispatched");
        return;
    }

    if (strcmp(command, "INVITE") == 0) {
        long group_id, invitee_id;
        if (sscanf(buf, "%31s %ld %ld %c", cmd, &group_id, &invitee_id, &extra) != 3) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, group_id, &uid) < 0) return;
        handle_create_invite(client_fd, &head, group_id, invitee_id, conn, &session_mutex);
        log_activity(uid, ip, command, group_id, invitee_id, "INFO", "dispatched");
        return;
    }

    if (strcmp(command, "INVITE_PROCESS") == 0) {
        long group_id;
        char action[16];
        if (sscanf(buf, "%31s %ld %15s %c", cmd, &group_id, action, &extra) != 3) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, 0, &uid) < 0) return;
        handle_process_invite(client_fd, &head, group_id, action, conn, &session_mutex);
        log_activity(uid, ip, command, group_id, 0, "INFO", action);
        return;
    }

    if (strcmp(command, "INVITE_LIST") == 0) {
        if (sscanf(buf, "%31s %c", cmd, &extra) != 1) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, 0, &uid) < 0) return;
        handle_list_invites(client_fd, &head, conn, &session_mutex);
        log_activity(uid, ip, command, 0, 0, "INFO", "dispatched");
        return;
    }

    if (strcmp(command, "UPLOAD") == 0) {
        char filename[MAX_ENTRY_NAME_LENGTH + 1];
        long group_id, parent_id;
        size_t filesize;
        if (sscanf(buf, "%31s %ld %ld %256s %zu %c", cmd, &group_id, &parent_id, filename, &filesize, &extra) != 5) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, group_id, &uid) < 0) return;
        handle_upload_file(client_fd, &head, conn, group_id, filename, parent_id, filesize);
        log_activity(uid, ip, command, group_id, parent_id, "INFO", filename);
        return;
    }

    if (strcmp(command, "DOWNLOAD") == 0) {
        long entry_id;
        if (sscanf(buf, "%31s %ld %c", cmd, &entry_id, &extra) != 2) goto bad_args;
        if (authz_check_command(client_fd, &head, &session_mutex, conn, command, 0, &uid) < 0) return;
        handle_download_file(client_fd, &head, conn, entry_id);
        log_activity(uid, ip, command, 0, entry_id, "INFO", "dispatched");
        return;
    }

bad_args:
    send_response(client_fd, "500 Server Error\r\n\r\n");
}

/* =====================================================================
 * VÒNG LẶP CHÍNH XỬ LÝ 1 CLIENT
 * ===================================================================== */
void* handle_client(void* arg) {
    int client_fd = *(int*)arg;
    char buf[LINE_BUF_SIZE];
    char ip[64] = "unknown";
    get_session_ip(&head, client_fd, &session_mutex, ip, sizeof(ip));

    /* Bước 1: Mở kết nối PostgreSQL riêng cho thread này.
     * Lưu ý: Không gọi close(client_fd) ở đây vì client_worker sẽ đóng. */
    PGconn* conn = db_connect();
    if (conn == NULL) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        log_activity(-1, ip, "DB_CONNECT", 0, 0, "ERROR", "db_connect failed");
        return NULL;
    }

    /* Bước 2: Khởi tạo StreamReader để đọc từng dòng lệnh TCP an toàn. */
    StreamReader sr;
    stream_reader_init(&sr, client_fd);

    /* Bước 3: Lặp nhận lệnh -> kiểm tra quyền -> gọi handler tương ứng. */
    while (g_server_running) {
        int timeout_ms = get_session_timeout_seconds() * 1000;
        int rc = stream_read_line(&sr, buf, sizeof(buf), timeout_ms);

        if (rc == STREAM_TIMEOUT) {
            send_response(client_fd, "450 Session Expired\r\n\r\n");
            log_activity(get_logged_in_user_id(client_fd), ip, "SESSION_EXPIRED", 0, 0, "TIMEOUT", "idle timeout");
            break;
        }
        if (rc == STREAM_OVERFLOW) {
            send_response(client_fd, "500 Server Error\r\n\r\n");
            log_activity(-1, ip, "LINE_OVERFLOW", 0, 0, "FAIL", "command too long");
            continue;
        }
        if (rc == STREAM_EOF) break;
        if (buf[0] == '\0') continue; /* Bỏ qua dòng trống. */

        char command[32];
        if (sscanf(buf, "%31s", command) != 1) {
            send_response(client_fd, "500 Server Error\r\n\r\n");
            continue;
        }

        if (is_sensitive_command(command)) {
            printf("[SERVER] Received command: %s ***\n", command);
        } else {
            printf("[SERVER] Received command: %s\n", buf);
        }
        fflush(stdout);

        touch_session(&head, client_fd, &session_mutex);

        int auth_rc = handle_auth_command(client_fd, command, buf, ip, conn);
        if (auth_rc < 0) break;      /* Client gửi QUIT/EXIT. */
        if (auth_rc == 1) continue;  /* Đã xử lý xong lệnh auth. */

        handle_group_and_file_command(client_fd, command, buf, ip, conn);
    }

    /* Bước 4: Ngắt kết nối DB khi rời khỏi client. */
    db_disconnect(conn);
    return NULL;
}
