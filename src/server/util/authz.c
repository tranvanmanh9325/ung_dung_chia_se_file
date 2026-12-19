#include "authz.h"
#include "logger.h"
#include "../db/repository/group_repo.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* Phân loại từng lệnh vào 1 trong 4 mức quyền. */
AccessLevel authz_get_command_level(const char* command) {
    if (command == NULL) return ACCESS_AUTH_ONLY;

    /* NHÓM 1: Công khai - chưa đăng nhập vẫn gọi được. */
    if (strcmp(command, "REGISTER") == 0 ||
        strcmp(command, "LOGIN") == 0 ||
        strcmp(command, "QUIT") == 0 ||
        strcmp(command, "EXIT") == 0) {
        return ACCESS_PUBLIC;
    }

    /* NHÓM 2: Chỉ trưởng nhóm mới được gọi. */
    if (strcmp(command, "REQUEST_LIST") == 0 ||
        strcmp(command, "REQUEST_PROCESS") == 0 ||
        strcmp(command, "INVITE") == 0) {
        return ACCESS_GROUP_OWNER;
    }

    /* NHÓM 3: Phải là thành viên trong nhóm. */
    if (strcmp(command, "MEMBER_LIST") == 0 ||
        strcmp(command, "GROUP_LEAVE") == 0 ||
        strcmp(command, "UPLOAD") == 0) {
        return ACCESS_GROUP_MEMBER;
    }

    /* NHÓM 4: Chỉ cần đã đăng nhập (mặc định an toàn). */
    return ACCESS_AUTH_ONLY;
}

/* Kiểm tra nhóm có tồn tại trong DB hay không (dùng chung cho member và owner). */
static int require_group_exists(
    int client_fd,
    PGconn* conn,
    long user_id,
    const char* client_ip,
    long group_id
) {
    if (conn == NULL || group_id <= 0) {
        send_response(client_fd, "551 Group Not Found\r\n\r\n");
        return -1;
    }

    bool exists = false;
    if (check_group_exists(conn, group_id, &exists) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return -1;
    }

    if (!exists) {
        send_response(client_fd, "551 Group Not Found\r\n\r\n");
        log_activity(user_id, client_ip, "ACCESS_DENIED", group_id, 0, "DENIED", "group not found");
        return -1;
    }
    return 0;
}

int authz_require_authenticated(
    int client_fd,
    Session** head,
    pthread_mutex_t* session_mutex,
    const char* action,
    long* out_user_id
) {
    if (head == NULL || session_mutex == NULL) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return -1;
    }

    /* Copy thông tin phiên ra biến cục bộ rồi mở khóa mutex ngay. */
    int found = 0;
    int logged_in = 0;
    int expired = 0;
    long user_id = -1;
    char client_ip[64] = "unknown";
    int timeout_sec = get_session_timeout_seconds();

    pthread_mutex_lock(session_mutex);
    for (Session* s = *head; s != NULL; s = s->next) {
        if (s->client_fd == client_fd) {
            found = 1;
            logged_in = s->logged_in;
            user_id = s->user_id;
            expired = is_session_expired(s, timeout_sec);
            snprintf(client_ip, sizeof(client_ip), "%s", s->client_ip);
            break;
        }
    }
    pthread_mutex_unlock(session_mutex);

    const char* label = (action != NULL) ? action : "auth check";

    if (!found) {
        send_response(client_fd, "452 Session Invalid\r\n\r\n");
        log_activity(-1, client_ip, "ACCESS_DENIED", 0, 0, "DENIED", label);
        return -1;
    }
    if (expired) {
        send_response(client_fd, "450 Session Expired\r\n\r\n");
        log_activity(user_id, client_ip, "SESSION_EXPIRED", 0, 0, "DENIED", label);
        return -1;
    }
    if (!logged_in || user_id <= 0) {
        send_response(client_fd, "515 User Not Authenticated\r\n\r\n");
        log_activity(-1, client_ip, "ACCESS_DENIED", 0, 0, "DENIED", label);
        return -1;
    }

    if (out_user_id != NULL) {
        *out_user_id = user_id;
    }
    return 0;
}

int authz_require_group_member(
    int client_fd,
    PGconn* conn,
    long user_id,
    const char* client_ip,
    long group_id,
    const char* action
) {
    if (require_group_exists(client_fd, conn, user_id, client_ip, group_id) < 0) {
        return -1;
    }

    bool is_member = false;
    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return -1;
    }

    if (!is_member) {
        send_response(client_fd, "515 Group Access Denied\r\n\r\n");
        log_activity(user_id, client_ip, "ACCESS_DENIED", group_id, 0, "DENIED",
                     action != NULL ? action : "not group member");
        return -1;
    }
    return 0;
}

int authz_require_group_owner(
    int client_fd,
    PGconn* conn,
    long user_id,
    const char* client_ip,
    long group_id,
    const char* action
) {
    if (require_group_exists(client_fd, conn, user_id, client_ip, group_id) < 0) {
        return -1;
    }

    bool is_owner = false;
    if (check_group_owner(conn, group_id, user_id, &is_owner) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return -1;
    }

    if (!is_owner) {
        send_response(client_fd, "516 Not Group Owner\r\n\r\n");
        log_activity(user_id, client_ip, "ACCESS_DENIED", group_id, 0, "DENIED",
                     action != NULL ? action : "not group owner");
        return -1;
    }
    return 0;
}

int authz_check_command(
    int client_fd,
    Session** head,
    pthread_mutex_t* session_mutex,
    PGconn* conn,
    const char* command,
    long group_id,
    long* out_user_id
) {
    AccessLevel level = authz_get_command_level(command);
    if (level == ACCESS_PUBLIC) {
        return 0; /* Ai cũng được gọi. */
    }

    /* Bước 1: Bắt buộc đã đăng nhập và phiên còn hạn. */
    long user_id = -1;
    if (authz_require_authenticated(client_fd, head, session_mutex, command, &user_id) < 0) {
        return -1;
    }

    /* Bước 2: Nếu là lệnh nhóm thì kiểm tra thêm vai trò thành viên / trưởng nhóm. */
    char client_ip[64] = "unknown";
    get_session_ip(head, client_fd, session_mutex, client_ip, sizeof(client_ip));

    if (level == ACCESS_GROUP_MEMBER) {
        if (authz_require_group_member(client_fd, conn, user_id, client_ip, group_id, command) < 0) {
            return -1;
        }
    } else if (level == ACCESS_GROUP_OWNER) {
        if (authz_require_group_owner(client_fd, conn, user_id, client_ip, group_id, command) < 0) {
            return -1;
        }
    }

    if (out_user_id != NULL) {
        *out_user_id = user_id;
    }
    return 0;
}
