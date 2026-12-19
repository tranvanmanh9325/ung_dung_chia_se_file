#define _POSIX_C_SOURCE 200809L
#include "logger.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;
static FILE *g_log_fp = NULL;
static bool g_echo_stdout = true;
static bool g_logger_initialized = false;

static const char *level_to_str(log_level_t level)
{
    switch (level) {
    case LOG_DEBUG:
        return "DEBUG";
    case LOG_INFO:
        return "INFO";
    case LOG_WARN:
        return "WARN";
    case LOG_ERROR:
        return "ERROR";
    default:
        return "INFO";
    }
}

static void ensure_parent_dirs(const char *filepath)
{
    if (filepath == NULL) {
        return;
    }

    char tmp[1024];
    size_t len = strlen(filepath);
    if (len == 0 || len >= sizeof(tmp)) {
        return;
    }
    memcpy(tmp, filepath, len + 1);

    for (char *p = tmp + 1; *p != '\0'; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return;
            }
            *p = '/';
        }
    }
}

static void sanitize_text(const char *src, char *dst, size_t dst_size)
{
    if (dst == NULL || dst_size == 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < dst_size; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\r' || c == '\n' || c < 0x20 || c == 0x7F) {
            dst[j++] = ' ';
        } else {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
}

int logger_init(const char *filepath, bool echo_stdout)
{
    pthread_mutex_lock(&g_log_mutex);

    if (g_log_fp != NULL) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }

    g_echo_stdout = echo_stdout;
    g_logger_initialized = true;

    if (filepath != NULL && filepath[0] != '\0') {
        ensure_parent_dirs(filepath);
        g_log_fp = fopen(filepath, "a");
        if (g_log_fp == NULL) {
            pthread_mutex_unlock(&g_log_mutex);
            return -1;
        }
    }

    pthread_mutex_unlock(&g_log_mutex);
    return 0;
}

void logger_close(void)
{
    pthread_mutex_lock(&g_log_mutex);
    if (g_log_fp != NULL) {
        fflush(g_log_fp);
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
    g_logger_initialized = false;
    pthread_mutex_unlock(&g_log_mutex);
}

void logger_log(log_level_t level,
                const char *client_addr,
                long user_id,
                const char *action,
                long group_id,
                long target_id,
                int status_code,
                const char *detail)
{
    time_t now = time(NULL);
    struct tm tm_now;
    char ts[32];

    if (localtime_r(&now, &tm_now) != NULL) {
        strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_now);
    } else {
        snprintf(ts, sizeof(ts), "0000-00-00 00:00:00");
    }

    const char *addr = (client_addr != NULL && client_addr[0] != '\0') ? client_addr : "server";
    const char *act = (action != NULL && action[0] != '\0') ? action : "UNKNOWN";
    char clean_detail[512];
    sanitize_text(detail != NULL ? detail : "", clean_detail, sizeof(clean_detail));

    pthread_mutex_lock(&g_log_mutex);
    if (!g_logger_initialized && g_log_fp == NULL) {
        pthread_mutex_unlock(&g_log_mutex);
        return;
    }

    if (g_log_fp != NULL) {
        fprintf(g_log_fp,
                "[%s] [%s] [%s] user_id=%ld action=%s group_id=%ld target_id=%ld status=%d detail=\"%s\"\n",
                ts, level_to_str(level), addr, user_id, act,
                group_id, target_id, status_code, clean_detail);
        fflush(g_log_fp);
    }

    if (g_echo_stdout) {
        fprintf(stdout,
                "[%s] [%s] [%s] user_id=%ld action=%s group_id=%ld target_id=%ld status=%d detail=\"%s\"\n",
                ts, level_to_str(level), addr, user_id, act,
                group_id, target_id, status_code, clean_detail);
        fflush(stdout);
    }

    pthread_mutex_unlock(&g_log_mutex);
}
