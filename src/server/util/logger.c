#include "logger.h"
#include "../../common/constants.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* File log dùng chung cho cả server.
 * Phải có mutex (ổ khóa) để nhiều client không ghi đè lên cùng 1 dòng. */
static FILE* g_log_fp = NULL;
static pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Chọn đường dẫn file log:
 * Ưu tiên tham số -> biến môi trường LOG_FILE -> mặc định "./logs/server.log". */
static const char* get_log_path(const char* filepath) {
    if (filepath != NULL && filepath[0] != '\0') {
        return filepath;
    }

    const char* env_path = getenv("LOG_FILE");
    if (env_path != NULL && env_path[0] != '\0') {
        return env_path;
    }

    return LOG_FILE_PATH;
}

/* Tạo thư mục cha của file log (ví dụ tạo thư mục "./logs") nếu chưa có. */
static void create_log_dir(const char* filepath) {
    const char* slash = strrchr(filepath, '/');
    if (slash == NULL) {
        return; /* File nằm ngay thư mục hiện tại, không cần tạo thư mục cha. */
    }

    size_t len = (size_t)(slash - filepath);
    char dir[512];
    if (len == 0 || len >= sizeof(dir)) {
        return;
    }

    memcpy(dir, filepath, len);
    dir[len] = '\0';

    /* Nếu thư mục đã tồn tại (EEXIST) thì bỏ qua, không phải lỗi. */
    if (mkdir(dir, 0755) < 0 && errno != EEXIST) {
        perror("[LOGGER] mkdir");
    }
}

/* Đổi ký tự xuống dòng thành dấu cách để 1 bản ghi log luôn nằm gọn trên 1 dòng. */
static void clean_text(const char* src, char* dst, size_t size) {
    if (size == 0) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    size_t i = 0;
    while (src[i] != '\0' && i < size - 1) {
        char c = src[i];
        dst[i] = (c == '\r' || c == '\n' || c == '"') ? ' ' : c;
        i++;
    }
    dst[i] = '\0';
}

/* Mở file log ở chế độ "a" (ghi nối thêm vào cuối file).
 * Hàm này chỉ gọi khi ĐÃ khóa g_log_mutex. */
static int open_log_file_locked(const char* filepath) {
    const char* path = get_log_path(filepath);
    create_log_dir(path);

    FILE* fp = fopen(path, "a");
    if (fp == NULL) {
        fprintf(stderr, "[LOGGER] Khong mo duoc '%s': %s\n", path, strerror(errno));
        return -1;
    }

    if (g_log_fp != NULL) {
        fclose(g_log_fp);
    }
    g_log_fp = fp;
    return 0;
}

int logger_init(const char* filepath) {
    pthread_mutex_lock(&g_log_mutex);
    int rc = open_log_file_locked(filepath);
    pthread_mutex_unlock(&g_log_mutex);
    return rc;
}

void logger_close(void) {
    pthread_mutex_lock(&g_log_mutex);
    if (g_log_fp != NULL) {
        fflush(g_log_fp);
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
    pthread_mutex_unlock(&g_log_mutex);
}

void log_activity(
    long user_id,
    const char* client_ip,
    const char* action,
    long group_id,
    long target_id,
    const char* status,
    const char* detail
) {
    /* Bước 1: Lấy ngày giờ hiện tại dạng "YYYY-MM-DD HH:MM:SS". */
    time_t now = time(NULL);
    struct tm tm_buf;
    char time_str[32];
    if (localtime_r(&now, &tm_buf) != NULL) {
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", &tm_buf);
    } else {
        snprintf(time_str, sizeof(time_str), "0000-00-00 00:00:00");
    }

    /* Bước 2: Làm sạch nội dung detail (không được truyền mật khẩu vào đây!). */
    char clean_detail[256];
    clean_text(detail, clean_detail, sizeof(clean_detail));

    const char* ip_val = (client_ip != NULL && client_ip[0] != '\0') ? client_ip : "-";
    const char* act_val = (action != NULL && action[0] != '\0') ? action : "UNKNOWN";
    const char* st_val = (status != NULL && status[0] != '\0') ? status : "INFO";

    /* Bước 3: Khóa mutex -> mở file nếu chưa mở -> ghi dòng log -> đẩy ngay xuống đĩa. */
    pthread_mutex_lock(&g_log_mutex);

    if (g_log_fp == NULL && open_log_file_locked(NULL) < 0) {
        pthread_mutex_unlock(&g_log_mutex);
        return;
    }

    fprintf(
        g_log_fp,
        "[%s] ip=%s user_id=%ld action=%s group_id=%ld target_id=%ld status=%s detail=\"%s\"\n",
        time_str, ip_val, user_id, act_val, group_id, target_id, st_val, clean_detail
    );
    fflush(g_log_fp); /* Ép ghi ra file ngay, tránh mất log nếu server tắt đột ngột. */

    /* Bước 4: Mở khóa mutex cho thread khác ghi tiếp. */
    pthread_mutex_unlock(&g_log_mutex);
}
