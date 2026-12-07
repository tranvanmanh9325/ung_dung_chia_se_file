#define _XOPEN_SOURCE 700
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../../src/server/util/activity_log.h"

static void expect_line(FILE *file, const char *fields)
{
    char line[160];
    struct tm local = {0};
    assert(fgets(line, sizeof(line), file) != NULL);
    assert(strptime(line, "%Y-%m-%d %H:%M:%S", &local) == line + 19);
    assert(strcmp(line + 19, fields) == 0);
}

static void *write_lines(void *arg)
{
    (void)arg;
    for (int i = 0; i < 16; ++i) {
        activity_log_write(5, "LOGIN", 5, 0, 211);
    }
    return NULL;
}

int main(void)
{
    char dir[] = "/tmp/fileshare_activity_XXXXXX";
    assert(mkdtemp(dir) != NULL);
    assert(chdir(dir) == 0);
    activity_log_write(5, "LOGIN", 5, 0, 211);
    assert(activity_log_open("missing/x.log") == -1);

    char path[] = "log_XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    assert(close(fd) == 0);
    assert(activity_log_open(path) == 0);
    activity_log_write(0, NULL, 0, 0, 511);

    FILE *file = fopen(path, "r");
    assert(file != NULL);
    expect_line(file, " user=0 action=- target=0 group=0 status=511\n");
    assert(fclose(file) == 0);

    assert(activity_log_open(path) == 0);
    pthread_t a, b;
    assert(pthread_create(&a, NULL, write_lines, NULL) == 0);
    assert(pthread_create(&b, NULL, write_lines, NULL) == 0);
    assert(pthread_join(a, NULL) == 0);
    assert(pthread_join(b, NULL) == 0);
    activity_log_write(5, "MKDIR", 9, 4, 240);
    activity_log_close();
    activity_log_write(5, "LOGOUT", 5, 0, 212);

    file = fopen(path, "r");
    assert(file != NULL);
    expect_line(file, " user=0 action=- target=0 group=0 status=511\n");
    for (int i = 0; i < 32; ++i) {
        expect_line(file, " user=5 action=LOGIN target=5 group=0 status=211\n");
    }
    expect_line(file, " user=5 action=MKDIR target=9 group=4 status=240\n");
    assert(fgetc(file) == EOF && feof(file));
    assert(fclose(file) == 0);
    assert(unlink(path) == 0);
    assert(chdir("/tmp") == 0);
    assert(rmdir(dir) == 0);
    puts("PASS: test_activity_log");
    return 0;
}
