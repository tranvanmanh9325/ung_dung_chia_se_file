#ifndef ACTIVITY_LOG_H
#define ACTIVITY_LOG_H

int activity_log_open(const char *path);
void activity_log_write(long user_id, const char *action, long target_id, long group_id, int status);
void activity_log_close(void);

#endif
