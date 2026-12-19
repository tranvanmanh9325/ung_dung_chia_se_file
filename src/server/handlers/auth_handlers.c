#include "auth_handlers.h"
#include "../db/repository/models.h"
#include "../db/repository/user_repo.h"
#include "../util/authz.h"
#include "../util/logger.h"
#include "../../common/constants.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* =====================================================================
 * HÀM PHỤ NỘI BỘ (giúp code handler bên dưới ngắn và dễ đọc)
 * ===================================================================== */

/* Username hợp lệ: không rỗng, không quá 64 ký tự, không có dấu cách. */
static int is_valid_username(const char* username) {
    if (username == NULL || username[0] == '\0') return 0;
    if (strlen(username) > MAX_USERNAME_LENGTH) return 0;
    return (strpbrk(username, " \t\r\n") == NULL);
}

/* Password hợp lệ: không rỗng, không quá 32 ký tự. */
static int is_valid_password(const char* password) {
    if (password == NULL || password[0] == '\0') return 0;
    return (strlen(password) <= MAX_PASSWORD_LENGTH);
}

/* Tìm session theo client_fd (CHỈ gọi khi đã khóa session_mutex). */
static Session* find_session_unlocked(Session* head, int client_fd) {
    for (Session* s = head; s != NULL; s = s->next) {
        if (s->client_fd == client_fd) {
            return s;
        }
    }
    return NULL;
}

/* Kiểm tra user_id có đang đăng nhập ở phiên nào khác không (CHỈ gọi khi đã khóa mutex). */
static int is_user_active_unlocked(Session* head, long user_id) {
    for (Session* s = head; s != NULL; s = s->next) {
        if (s->logged_in && s->user_id == user_id) {
            return 1;
        }
    }
    return 0;
}

/* =====================================================================
 * 1. ĐĂNG KÝ: REGISTER <username> <password>
 * ===================================================================== */
void handle_register(
    int client_fd,
    Session** head,
    const char* username,
    const char* password,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char ip[64] = "unknown";
    get_session_ip(head, client_fd, session_mutex, ip, sizeof(ip));

    /* Bước 1: Kiểm tra username và password đầu vào. */
    if (!is_valid_username(username)) {
        send_response(client_fd, "512 Username Missing\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "FAIL", "missing or invalid username");
        return;
    }
    if (!is_valid_password(password)) {
        send_response(client_fd, "513 Password Missing\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "FAIL", "missing or invalid password");
        return;
    }
    if (conn == NULL) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    /* Bước 2: Kiểm tra username đã tồn tại trong DB chưa. */
    bool exists = false;
    if (check_username_exist(conn, username, &exists) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "ERROR", "db check_username_exist failed");
        return;
    }
    if (exists) {
        send_response(client_fd, "510 User Existed\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "FAIL", username);
        return;
    }

    /* Bước 3: Lưu tài khoản mới (user_repo tự băm mật khẩu bằng libsodium Argon2id). */
    User new_user = {0};
    if (register_account(conn, username, password, &new_user) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "ERROR", "db register_account failed");
        return;
    }

    /* Bước 4: Báo thành công và ghi log (KHÔNG ghi mật khẩu). */
    send_response(client_fd, "210 Register Successful\r\n\r\n");
    log_activity(new_user.id, ip, "REGISTER", 0, new_user.id, "OK", new_user.name);
}

/* =====================================================================
 * 2. ĐĂNG NHẬP: LOGIN <username> <password>
 * ===================================================================== */
void handle_login(
    int client_fd,
    Session** head,
    const char* username,
    const char* password,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char ip[64] = "unknown";
    get_session_ip(head, client_fd, session_mutex, ip, sizeof(ip));

    /* Bước 1: Kiểm tra username và password đầu vào. */
    if (!is_valid_username(username)) {
        send_response(client_fd, "512 Username Missing\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "missing username");
        return;
    }
    if (!is_valid_password(password)) {
        send_response(client_fd, "513 Password Missing\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "missing password");
        return;
    }
    if (head == NULL || session_mutex == NULL || conn == NULL) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    /* Bước 2: Kiểm tra session hiện tại có tồn tại và chưa đăng nhập. */
    pthread_mutex_lock(session_mutex);
    Session* s = find_session_unlocked(*head, client_fd);
    int exists = (s != NULL);
    int already_in = (s != NULL && s->logged_in);
    pthread_mutex_unlock(session_mutex);

    if (!exists) {
        send_response(client_fd, "452 Session Invalid\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "session not found");
        return;
    }
    if (already_in) {
        send_response(client_fd, "514 Already Authenticated\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "session already authenticated");
        return;
    }

    /* Bước 3: Kiểm tra mật khẩu trong DB (làm ngoài mutex vì Argon2id chạy chậm). */
    bool ok = false;
    User user = {0};
    if (check_credentials(conn, username, password, &ok, &user) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "ERROR", "db check_credentials failed");
        return;
    }
    if (!ok) {
        send_response(client_fd, "511 Authentication Failed\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", username);
        return;
    }

    /* Bước 4: Khóa mutex, chặn đăng nhập trùng trên máy khác rồi lưu vào Session. */
    pthread_mutex_lock(session_mutex);
    s = find_session_unlocked(*head, client_fd);
    if (s == NULL) {
        pthread_mutex_unlock(session_mutex);
        send_response(client_fd, "452 Session Invalid\r\n\r\n");
        return;
    }
    if (s->logged_in || is_user_active_unlocked(*head, user.id)) {
        pthread_mutex_unlock(session_mutex);
        send_response(client_fd, "514 Already Authenticated\r\n\r\n");
        log_activity(user.id, ip, "LOGIN", 0, user.id, "FAIL", "already logged in");
        return;
    }

    s->logged_in = 1;
    s->user_id = user.id;
    snprintf(s->username, sizeof(s->username), "%s", user.name);
    s->current_group_id = -1;
    s->current_entry_id = 0;
    s->current_dir[0] = '\0';
    s->last_active = time(NULL);
    pthread_mutex_unlock(session_mutex);

    /* Bước 5: Báo đăng nhập thành công và ghi log. */
    send_response(client_fd, "211 Login Successful\r\n\r\n");
    log_activity(user.id, ip, "LOGIN", 0, user.id, "OK", user.name);
}

/* =====================================================================
 * 3. ĐĂNG XUẤT: LOGOUT
 * ===================================================================== */
void handle_logout(
    int client_fd,
    Session** head,
    pthread_mutex_t* session_mutex
) {
    if (head == NULL || session_mutex == NULL) {
        send_response(client_fd, "452 Session Invalid\r\n\r\n");
        return;
    }

    /* Bước 1: Tìm session và đặt lại về trạng thái chưa đăng nhập. */
    long user_id = -1;
    char ip[64] = "unknown";

    pthread_mutex_lock(session_mutex);
    Session* s = find_session_unlocked(*head, client_fd);
    if (s != NULL) {
        snprintf(ip, sizeof(ip), "%s", s->client_ip);
    }
    if (s == NULL || !s->logged_in) {
        pthread_mutex_unlock(session_mutex);
        send_response(client_fd, "452 Session Invalid\r\n\r\n");
        log_activity(-1, ip, "LOGOUT", 0, 0, "FAIL", "not logged in");
        return;
    }

    user_id = s->user_id;
    s->logged_in = 0;
    s->user_id = -1;
    s->username[0] = '\0';
    s->current_group_id = -1;
    s->current_entry_id = 0;
    s->current_dir[0] = '\0';
    s->last_active = time(NULL);
    pthread_mutex_unlock(session_mutex);

    /* Bước 2: Báo thành công và ghi log. */
    send_response(client_fd, "212 Logout Successful\r\n\r\n");
    log_activity(user_id, ip, "LOGOUT", 0, user_id, "OK", "logout");
}

/* =====================================================================
 * 4. XEM THÔNG TIN CÁ NHÂN: WHOAMI
 * ===================================================================== */
void handle_whoami(
    int client_fd,
    Session** head,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    /* Bước 1: Bắt buộc đã đăng nhập và lấy user_id từ Session (không tin client gửi). */
    long user_id = -1;
    if (authz_require_authenticated(client_fd, head, session_mutex, "WHOAMI", &user_id) < 0) {
        return;
    }

    char ip[64] = "unknown";
    get_session_ip(head, client_fd, session_mutex, ip, sizeof(ip));

    /* Bước 2: Truy vấn thông tin user từ DB. */
    User user = {0};
    bool found = false;
    if (get_user_by_id(conn, user_id, &user, &found) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return;
    }
    if (!found) {
        send_response(client_fd, "452 Session Invalid\r\n\r\n");
        return;
    }

    /* Bước 3: Gửi response đúng định dạng Protocol.md. */
    char response[BUFFER_SIZE];
    snprintf(response, sizeof(response),
             "213 User Information Retrieved\r\nID|%ld\r\nName|%s\r\n\r\n",
             user.id, user.name);
    send_response(client_fd, response);
    log_activity(user_id, ip, "WHOAMI", 0, user_id, "OK", user.name);
}

/* =====================================================================
 * 5. ĐỔI USERNAME: CHANGE_USERNAME <new_username>
 * ===================================================================== */
void handle_update_username(
    int client_fd,
    Session** head,
    const char* new_username,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    /* Bước 1: Bắt buộc đã đăng nhập. */
    long user_id = -1;
    if (authz_require_authenticated(client_fd, head, session_mutex, "CHANGE_USERNAME", &user_id) < 0) {
        return;
    }

    char ip[64] = "unknown";
    get_session_ip(head, client_fd, session_mutex, ip, sizeof(ip));

    if (!is_valid_username(new_username)) {
        send_response(client_fd, "512 Username Missing\r\n\r\n");
        log_activity(user_id, ip, "CHANGE_USERNAME", 0, user_id, "FAIL", "invalid username");
        return;
    }

    /* Bước 2: Kiểm tra tên mới đã bị người khác dùng chưa. */
    bool exists = false;
    if (check_username_exist(conn, new_username, &exists) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return;
    }
    if (exists) {
        send_response(client_fd, "516 Username Already Taken\r\n\r\n");
        log_activity(user_id, ip, "CHANGE_USERNAME", 0, user_id, "FAIL", new_username);
        return;
    }

    /* Bước 3: Cập nhật tên mới trong DB và đồng bộ lại Session. */
    bool updated = false;
    if (update_username(conn, user_id, new_username, &updated) < 0 || !updated) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    pthread_mutex_lock(session_mutex);
    Session* s = find_session_unlocked(*head, client_fd);
    if (s != NULL) {
        snprintf(s->username, sizeof(s->username), "%s", new_username);
    }
    pthread_mutex_unlock(session_mutex);

    /* Bước 4: Báo thành công và ghi log. */
    char response[BUFFER_SIZE];
    snprintf(response, sizeof(response), "214 Username Changed\r\n%s\r\n\r\n", new_username);
    send_response(client_fd, response);
    log_activity(user_id, ip, "CHANGE_USERNAME", 0, user_id, "OK", new_username);
}

/* =====================================================================
 * 6. ĐỔI MẬT KHẨU:
 *    - Dạng chuẩn Protocol.md : CHANGE_PASSWORD <new_password>
 *    - Dạng mở rộng           : CHANGE_PASSWORD <old_password> <new_password>
 * ===================================================================== */
void handle_change_password(
    int client_fd,
    Session** head,
    const char* old_password,
    const char* new_password,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    /* Bước 1: Bắt buộc đã đăng nhập. */
    long user_id = -1;
    if (authz_require_authenticated(client_fd, head, session_mutex, "CHANGE_PASSWORD", &user_id) < 0) {
        return;
    }

    char ip[64] = "unknown";
    get_session_ip(head, client_fd, session_mutex, ip, sizeof(ip));

    if (!is_valid_password(new_password)) {
        send_response(client_fd, "513 Password Missing\r\n\r\n");
        log_activity(user_id, ip, "CHANGE_PASSWORD", 0, user_id, "FAIL", "invalid new password");
        return;
    }

    /* Bước 2: Nếu client gửi kèm mật khẩu cũ thì phải kiểm tra đúng trước. */
    if (old_password != NULL && old_password[0] != '\0') {
        User user = {0};
        bool found = false;
        if (get_user_by_id(conn, user_id, &user, &found) < 0 || !found) {
            send_response(client_fd, "500 Server Error\r\n\r\n");
            return;
        }

        bool matched = false;
        if (check_credentials(conn, user.name, old_password, &matched, NULL) < 0) {
            send_response(client_fd, "500 Server Error\r\n\r\n");
            return;
        }
        if (!matched) {
            send_response(client_fd, "511 Authentication Failed\r\n\r\n");
            log_activity(user_id, ip, "CHANGE_PASSWORD", 0, user_id, "FAIL", "wrong old password");
            return;
        }
    }

    /* Bước 3: Băm mật khẩu mới và lưu vào DB (KHÔNG ghi mật khẩu vào log). */
    if (change_password(conn, user_id, new_password) < 0) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    send_response(client_fd, "215 Password Changed\r\n\r\n");
    log_activity(user_id, ip, "CHANGE_PASSWORD", 0, user_id, "OK", "password updated");
}
