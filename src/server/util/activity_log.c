#include "activity_log.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static FILE *log_file;
static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;

static void close_file(void)
{
    if (log_file != NULL && fclose(log_file) == EOF) {
        perror("activity log close");
    }
    log_file = NULL;
}

int activity_log_open(const char *path)
{
    pthread_mutex_lock(&log_lock);
    close_file();
    log_file = path != NULL ? fopen(path, "a") : NULL;
    int rc = log_file != NULL ? 0 : -1;
    pthread_mutex_unlock(&log_lock);
    return rc;
}

void activity_log_write(long user_id, const char *action, long target_id, long group_id, int status)
{
    pthread_mutex_lock(&log_lock);
    if (log_file != NULL) {
        time_t now = time(NULL);
        struct tm local;
        char timestamp[32];
        if (localtime_r(&now, &local) == NULL ||
            strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &local) == 0) {
            strcpy(timestamp, "0000-00-00 00:00:00");
        }
        if (action == NULL) {
            action = "-";
        }
        if (fprintf(log_file, "%s user=%ld action=%.*s target=%ld group=%ld status=%d\n",
                    timestamp, user_id, (int)strcspn(action, "\r\n"), action,
                    target_id, group_id, status) < 0 || fflush(log_file) == EOF) {
            perror("activity log write");
        }
    }
    pthread_mutex_unlock(&log_lock);
}

void activity_log_close(void)
{
    pthread_mutex_lock(&log_lock);
    close_file();
    pthread_mutex_unlock(&log_lock);
}
