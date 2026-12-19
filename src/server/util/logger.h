#ifndef LOGGER_H
#define LOGGER_H

/*
 * Module ghi log hoạt động của server (thread-safe).
 * Mỗi dòng log ghi lại thời gian, IP, user_id, hành động, group_id,
 * target_id, trạng thái và mô tả ngắn. Tuyệt đối không ghi mật khẩu.
 */

/* Mở file log. Nếu filepath == NULL thì dùng biến môi trường LOG_FILE,
 * nếu không có thì dùng mặc định LOG_FILE_PATH ("./logs/server.log"). */
int logger_init(const char* filepath);

/* Đóng file log khi server dừng. */
void logger_close(void);

/* Ghi 1 dòng log hoạt động (an toàn khi nhiều thread gọi cùng lúc). */
void log_activity(
    long user_id,
    const char* client_ip,
    const char* action,
    long group_id,
    long target_id,
    const char* status,
    const char* detail
);

#endif /* LOGGER_H */
