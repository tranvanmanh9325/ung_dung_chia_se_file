#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../../src/server/util/logger.h"

static void *log_worker(void *arg)
{
    long tid = *(long *)arg;
    for (int i = 0; i < 50; ++i) {
        logger_log(LOG_INFO, "127.0.0.1:5000", tid, "UPLOAD", 1, i, 252, "Chunk ok");
    }
    return NULL;
}

int main(void)
{
    const char *log_path = "/tmp/test_fileshare_logger/server.log";
    unlink(log_path);

    assert(logger_init(log_path, false) == 0);
    logger_log(LOG_INFO, "127.0.0.1:4321", 42, "LOGIN", 7, 99, 211, "Login \"ok\"\nline2");

    pthread_t th[4];
    long tids[4] = { 1, 2, 3, 4 };
    for (int i = 0; i < 4; ++i) {
        assert(pthread_create(&th[i], NULL, log_worker, &tids[i]) == 0);
    }
    for (int i = 0; i < 4; ++i) {
        pthread_join(th[i], NULL);
    }

    logger_close();

    FILE *fp = fopen(log_path, "r");
    assert(fp != NULL);

    char line[1024];
    int count = 0;
    bool found_sample = false;
    while (fgets(line, sizeof(line), fp) != NULL) {
        assert(line[0] == '[');
        assert(strstr(line, "user_id=") != NULL);
        assert(strstr(line, "action=") != NULL);
        assert(strstr(line, "group_id=") != NULL);
        assert(strstr(line, "target_id=") != NULL);
        assert(strstr(line, "status=") != NULL);
        if (strstr(line, "user_id=42 action=LOGIN group_id=7 target_id=99 status=211") != NULL) {
            found_sample = true;
        }
        count++;
    }
    fclose(fp);
    unlink(log_path);

    assert(found_sample);
    assert(count == 201);
    puts("PASS: test_logger");
    return 0;
}
