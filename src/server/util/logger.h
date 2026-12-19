#ifndef FILESHARE_LOGGER_H
#define FILESHARE_LOGGER_H

#include <stdbool.h>

typedef enum {
    LOG_DEBUG = 0,
    LOG_INFO,
    LOG_WARN,
    LOG_ERROR
} log_level_t;

int logger_init(const char *filepath, bool echo_stdout);
void logger_close(void);
void logger_log(log_level_t level,
                const char *client_addr,
                long user_id,
                const char *action,
                long group_id,
                long target_id,
                int status_code,
                const char *detail);

#endif /* FILESHARE_LOGGER_H */
