#ifndef FILESHARE_LOGGER_H
#define FILESHARE_LOGGER_H

#include <stdbool.h>

typedef enum {
    LOG_DEBUG = 0,
    LOG_INFO,
    LOG_WARN,
    LOG_ERROR
} log_level_t;

/**
 * Khoi tao module ghi log thread-safe.
 * Tu dong tao thu muc cha neu chua ton tai (vi du "logs/").
 * Neu filepath la NULL hoac rong, chi in ra stdout (neu echo_stdout = true).
 * Tra ve 0 neu thanh cong, -1 neu mo file that bai.
 */
int logger_init(const char *filepath, bool echo_stdout);

/**
 * Dong file log va giai phong tai nguyen.
 */
void logger_close(void);

/**
 * Ghi mot dong log hoat dong theo dinh dang chuan:
 * [YYYY-MM-DD HH:MM:SS] [LEVEL] [IP:PORT] user_id=<id> action=<cmd> group_id=<gid> target_id=<tid> status=<code> detail="<msg>"
 */
void logger_log(log_level_t level,
                const char *client_addr,
                long user_id,
                const char *action,
                long group_id,
                long target_id,
                int status_code,
                const char *detail);

#endif /* FILESHARE_LOGGER_H */
