#include "auth_handlers.h"
#include "../db/repository/models.h"
#include "../db/repository/user_repo.h"
#include "../util/logger.h"
#include "../../common/constants.h"

#include <arpa/inet.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

/* =====================================================================
 * HÀM PHỤ NỘI BỘ (giúp 5 hàm chính bên dưới ngắn và dễ đọc)
 * ===================================================================== */

static void send_text(int client_fd, const char* msg) {
    send_all(client_fd, msg, strlen(msg));
}

/* Lấy IP của client từ socket để ghi log (nếu lỗi thì ghi "unknown"). */
static void get_peer_ip(int client_fd, char* out, size_t size) {
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);
    if (getpeername(client_fd, (struct sockaddr*)&addr, &len) == 0 &&
        inet_ntop(AF_INET, &addr.sin_addr, out, (socklen_t)size) != NULL) {
        return;
    }
    snprintf(out, size, "unknown");
}

/* Username hợp lệ: không rỗng, không quá MAX_USERNAME_LENGTH, không chứa khoảng trắng. */
static int is_valid_username(const char* username) {
    if (username == NULL || username[0] == '\0') return 0;
    if (strlen(username) > MAX_USERNAME_LENGTH) return 0;
    return (strpbrk(username, " \t\r\n") == NULL);
}

/* Password hợp lệ: không rỗng và không quá MAX_PASSWORD_LENGTH. */
static int is_valid_password(const char* password) {
    if (password == NULL || password[0] == '\0') return 0;
    return (strlen(password) <= MAX_PASSWORD_LENGTH);
}

/* Tìm Session của client_fd (CHỈ gọi khi đã khóa session_mutex). */
static Session* find_session_unlocked(Session* head, int client_fd) {
    for (Session* s = head; s != NULL; s = s->next) {
        if (s->client_fd == client_fd) {
            return s;
        }
    }
    return NULL;
}

/* Kiểm tra user_id có đang đăng nhập ở kết nối nào khác không (CHỈ gọi khi đã khóa mutex). */
static int is_user_logged_in_unlocked(Session* head, long user_id) {
    for (Session* s = head; s != NULL; s = s->next) {
        if (s->logged_in && s->user_id == user_id) {
            return 1;
        }
    }
    return 0;
}

/* Kiểm tra session hợp lệ và người dùng đã đăng nhập.
 * Thành công trả 0 và gán *out_user_id; thất bại tự gửi mã lỗi 452/515 và trả -1. */
static int require_logged_in_user(
    int client_fd,
    Session** head,
    pthread_mutex_t* session_mutex,
    const char* ip,
    const char* action,
    long* out_user_id
) {
    if (head == NULL || session_mutex == NULL) {
        send_text(client_fd, "452 Session Invalid\r\n\r\n");
        return -1;
    }

    pthread_mutex_lock(session_mutex);
    Session* s = find_session_unlocked(*head, client_fd);
    if (s == NULL) {
        pthread_mutex_unlock(session_mutex);
        send_text(client_fd, "452 Session Invalid\r\n\r\n");
        log_activity(-1, ip, action, 0, 0, "FAIL", "session not found");
        return -1;
    }
    if (!s->logged_in || s->user_id <= 0) {
        pthread_mutex_unlock(session_mutex);
        send_text(client_fd, "515 User Not Authenticated\r\n\r\n");
        log_activity(-1, ip, action, 0, 0, "FAIL", "not authenticated");
        return -1;
    }
    *out_user_id = s->user_id;
    pthread_mutex_unlock(session_mutex);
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
    (void)head;
    (void)session_mutex;

    char ip[64];
    get_peer_ip(client_fd, ip, sizeof(ip));

    /* Bước 1: Kiểm tra username và password. */
    if (!is_valid_username(username)) {
        send_text(client_fd, "512 Username Missing\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "FAIL", "missing or invalid username");
        return;
    }
    if (!is_valid_password(password)) {
        send_text(client_fd, "513 Password Missing\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "FAIL", "missing or invalid password");
        return;
    }
    if (conn == NULL) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    /* Bước 2: Kiểm tra trùng username trong DB. */
    bool exists = false;
    if (check_username_exist(conn, username, &exists) < 0) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "ERROR", "db check_username_exist failed");
        return;
    }
    if (exists) {
        send_text(client_fd, "510 User Existed\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "FAIL", username);
        return;
    }

    /* Bước 3: Lưu tài khoản mới (user_repo tự băm mật khẩu bằng libsodium). */
    User new_user = {0};
    if (register_account(conn, username, password, &new_user) < 0) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        log_activity(-1, ip, "REGISTER", 0, 0, "ERROR", "db register_account failed");
        return;
    }

    /* Bước 4: Phản hồi thành công và ghi log (không ghi mật khẩu). */
    send_text(client_fd, "210 Register Successful\r\n\r\n");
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
    char ip[64];
    get_peer_ip(client_fd, ip, sizeof(ip));

    /* Bước 1: Kiểm tra username và password. */
    if (!is_valid_username(username)) {
        send_text(client_fd, "512 Username Missing\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "missing username");
        return;
    }
    if (!is_valid_password(password)) {
        send_text(client_fd, "513 Password Missing\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "missing password");
        return;
    }
    if (head == NULL || session_mutex == NULL || conn == NULL) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

/* Bước 2: Tìm session của kết nối hiện tại (lưu trạng thái trước khi mở khóa). */
    pthread_mutex_lock(session_mutex);
    Session* s = find_session_unlocked(*head, client_fd);
    int exists = (s != NULL);
    int already_in = (s != NULL && s->logged_in);
    pthread_mutex_unlock(session_mutex);

    if (!exists) {
        send_text(client_fd, "452 Session Invalid\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "session not found");
        return;
    }
    if (already_in) {
        send_text(client_fd, "514 Already Authenticated\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", "session already authenticated");
        return;
    }

    /* Bước 3: Kiểm tra mật khẩu trong DB.
     * Làm NGOÀI mutex vì hàm băm Argon2id chạy chậm, tránh chặn các client khác. */
    bool ok = false;
    User user = {0};
    if (check_credentials(conn, username, password, &ok, &user) < 0) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "ERROR", "db check_credentials failed");
        return;
    }
    if (!ok) {
        send_text(client_fd, "511 Authentication Failed\r\n\r\n");
        log_activity(-1, ip, "LOGIN", 0, 0, "FAIL", username);
        return;
    }

    /* Bước 4: Khóa mutex, chặn đăng nhập trùng trên socket khác rồi cập nhật Session. */
    pthread_mutex_lock(session_mutex);
    s = find_session_unlocked(*head, client_fd);
    if (s == NULL) {
        pthread_mutex_unlock(session_mutex);
        send_text(client_fd, "452 Session Invalid\r\n\r\n");
        return;
    }
    if (s->logged_in || is_user_logged_in_unlocked(*head, user.id)) {
        pthread_mutex_unlock(session_mutex);
        send_text(client_fd, "514 Already Authenticated\r\n\r\n");
        log_activity(user.id, ip, "LOGIN", 0, user.id, "FAIL", "already logged in");
        return;
    }

    s->logged_in = 1;
    s->user_id = user.id;
    s->current_group_id = -1;
    s->current_entry_id = 0;
    s->current_dir[0] = '\0';
    pthread_mutex_unlock(session_mutex);

    /* Bước 5: Phản hồi thành công và ghi log. */
    send_text(client_fd, "211 Login Successful\r\n\r\n");
    log_activity(user.id, ip, "LOGIN", 0, user.id, "OK", user.name);
}

/* =====================================================================
 * 3. LẤY THÔNG TIN TÀI KHOẢN HIỆN TẠI: WHOAMI
 * ===================================================================== */
void handle_whoami(
    int client_fd,
    Session** head,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char ip[64];
    get_peer_ip(client_fd, ip, sizeof(ip));

    /* Bước 1: Kiểm tra đã đăng nhập và lấy user_id từ Session. */
    long user_id = -1;
    if (require_logged_in_user(client_fd, head, session_mutex, ip, "WHOAMI", &user_id) < 0) {
        return;
    }
    if (conn == NULL) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    /* Bước 2: Lấy thông tin user từ DB. */
    User user = {0};
    bool found = false;
    if (get_user_by_id(conn, user_id, &user, &found) < 0) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }
    if (!found) {
        send_text(client_fd, "452 Session Invalid\r\n\r\n");
        return;
    }

    /* Bước 3: Trả về đúng định dạng Protocol.md. */
    char response[BUFFER_SIZE];
    snprintf(response, sizeof(response), "213 User Information Retrieved\r\nID|%ld\r\nName|%s\r\nJoined at|%s\r\nLast login at|%s\r\n\r\n",
             user.id, user.name, user.created_at, user.last_login_at);
    send_text(client_fd, response);
    log_activity(user_id, ip, "WHOAMI", 0, user_id, "OK", user.name);
}

/* =====================================================================
 * 4. ĐỔI USERNAME: CHANGE_USERNAME <new_username>
 * ===================================================================== */
void handle_update_username(
    int client_fd,
    Session** head,
    const char* new_username,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char ip[64];
    get_peer_ip(client_fd, ip, sizeof(ip));

    /* Bước 1: Kiểm tra đã đăng nhập và username mới hợp lệ. */
    long user_id = -1;
    if (require_logged_in_user(client_fd, head, session_mutex, ip, "CHANGE_USERNAME", &user_id) < 0) {
        return;
    }
    if (!is_valid_username(new_username)) {
        send_text(client_fd, "512 Username Missing\r\n\r\n");
        log_activity(user_id, ip, "CHANGE_USERNAME", 0, user_id, "FAIL", "invalid username");
        return;
    }
    if (conn == NULL) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    /* Bước 2: Kiểm tra username mới có bị trùng không. */
    bool exists = false;
    if (check_username_exist(conn, new_username, &exists) < 0) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }
    if (exists) {
        send_text(client_fd, "516 Username Already Taken\r\n\r\n");
        log_activity(user_id, ip, "CHANGE_USERNAME", 0, user_id, "FAIL", new_username);
        return;
    }

    /* Bước 3: Cập nhật DB và trả về username mới. */
    bool updated = false;
    if (update_username(conn, user_id, new_username, &updated) < 0 || !updated) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    char response[BUFFER_SIZE];
    snprintf(response, sizeof(response), "214 Username Changed\r\n%s\r\n\r\n", new_username);
    send_text(client_fd, response);
    log_activity(user_id, ip, "CHANGE_USERNAME", 0, user_id, "OK", new_username);
}

/* =====================================================================
 * 5. ĐỔI PASSWORD: CHANGE_PASSWORD <new_password>
 *    (hỗ trợ thêm dạng 2 tham số: CHANGE_PASSWORD <old_password> <new_password>)
 * ===================================================================== */
void handle_change_password(
    int client_fd,
    Session** head,
    const char* old_password,
    const char* new_password,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char ip[64];
    get_peer_ip(client_fd, ip, sizeof(ip));

    /* Bước 1: Kiểm tra đã đăng nhập và password mới hợp lệ. */
    long user_id = -1;
    if (require_logged_in_user(client_fd, head, session_mutex, ip, "CHANGE_PASSWORD", &user_id) < 0) {
        return;
    }
    if (!is_valid_password(new_password)) {
        send_text(client_fd, "513 Password Missing\r\n\r\n");
        log_activity(user_id, ip, "CHANGE_PASSWORD", 0, user_id, "FAIL", "invalid new password");
        return;
    }
    if (conn == NULL) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    /* Bước 2: Nếu có truyền old_password thì kiểm tra đúng trước khi đổi. */
    if (old_password != NULL && old_password[0] != '\0') {
        User user = {0};
        bool found = false;
        if (get_user_by_id(conn, user_id, &user, &found) < 0 || !found) {
            send_text(client_fd, "500 Server Error\r\n\r\n");
            return;
        }

        bool matched = false;
        if (check_credentials(conn, user.name, old_password, &matched, NULL) < 0) {
            send_text(client_fd, "500 Server Error\r\n\r\n");
            return;
        }
        if (!matched) {
            send_text(client_fd, "511 Authentication Failed\r\n\r\n");
            log_activity(user_id, ip, "CHANGE_PASSWORD", 0, user_id, "FAIL", "wrong old password");
            return;
        }
    }

    /* Bước 3: Băm và cập nhật mật khẩu mới trong DB (không ghi mật khẩu vào log). */
    if (change_password(conn, user_id, new_password) < 0) {
        send_text(client_fd, "500 Server Error\r\n\r\n");
        return;
    }

    send_text(client_fd, "215 Password Changed\r\n\r\n");
    log_activity(user_id, ip, "CHANGE_PASSWORD", 0, user_id, "OK", "password updated");
}
