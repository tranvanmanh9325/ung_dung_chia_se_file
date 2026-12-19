#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../src/server/util/logger.h"
#include "../../src/server/util/server_utils.h"

/* ================================
 * 1. Test StreamReader (truyền dòng TCP)
 * ================================ */
static void test_stream_fragmented(void) {
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    StreamReader sr;
    stream_reader_init(&sr, sv[0]);

    const char* msg = "LOGIN alice secret\r\n";
    size_t len = strlen(msg);
    for (size_t i = 0; i < len; i++) {
        assert(send(sv[1], msg + i, 1, 0) == 1);
    }

    char line[256];
    assert(stream_read_line(&sr, line, sizeof(line), 2000) == STREAM_OK);
    assert(strcmp(line, "LOGIN alice secret") == 0);

    close(sv[0]);
    close(sv[1]);
    printf("PASS: test_stream_fragmented\n");
}

static void test_stream_sticky_packets(void) {
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    StreamReader sr;
    stream_reader_init(&sr, sv[0]);

    const char* burst = "CMD1 a\r\nCMD2 b\r\nCMD3 c\n";
    assert(send_all(sv[1], burst, strlen(burst)) == 0);

    char line[256];
    assert(stream_read_line(&sr, line, sizeof(line), 2000) == STREAM_OK);
    assert(strcmp(line, "CMD1 a") == 0);
    assert(stream_read_line(&sr, line, sizeof(line), 2000) == STREAM_OK);
    assert(strcmp(line, "CMD2 b") == 0);
    assert(stream_read_line(&sr, line, sizeof(line), 2000) == STREAM_OK);
    assert(strcmp(line, "CMD3 c") == 0);

    close(sv[0]);
    close(sv[1]);
    printf("PASS: test_stream_sticky_packets\n");
}

static void test_stream_overflow_and_recovery(void) {
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    StreamReader sr;
    stream_reader_init(&sr, sv[0]);

    /* Gửi 1 dòng dài hơn LINE_BUF_SIZE (4096) nối liền với 1 lệnh hợp lệ phía sau. */
    size_t big_len = LINE_BUF_SIZE + 200;
    char* big = malloc(big_len + 32);
    assert(big != NULL);
    memset(big, 'A', big_len);
    strcpy(big + big_len, "\r\nWHOAMI\r\n");

    assert(send_all(sv[1], big, strlen(big)) == 0);
    free(big);

    char line[LINE_BUF_SIZE];
    assert(stream_read_line(&sr, line, sizeof(line), 2000) == STREAM_OVERFLOW);
    assert(stream_read_line(&sr, line, sizeof(line), 2000) == STREAM_OK);
    assert(strcmp(line, "WHOAMI") == 0);

    close(sv[0]);
    close(sv[1]);
    printf("PASS: test_stream_overflow_and_recovery\n");
}

static void test_stream_timeout_and_eof(void) {
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    StreamReader sr;
    stream_reader_init(&sr, sv[0]);

    char line[128];
    assert(stream_read_line(&sr, line, sizeof(line), 150) == STREAM_TIMEOUT);

    close(sv[1]);
    assert(stream_read_line(&sr, line, sizeof(line), 150) == STREAM_EOF);

    close(sv[0]);
    printf("PASS: test_stream_timeout_and_eof\n");
}

/* ================================
 * 2. Test Session management
 * ================================ */
static void test_sessions(void) {
    Session* head = NULL;
    pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;

    assert(count_sessions(&head, &mtx) == 0);
    assert(add_session_with_ip(&head, 10, "127.0.0.1", &mtx) == 0);
    assert(add_session_with_ip(&head, 20, "10.0.0.5", &mtx) == 0);
    assert(count_sessions(&head, &mtx) == 2);

    char ip[64];
    get_session_ip(&head, 20, &mtx, ip, sizeof(ip));
    assert(strcmp(ip, "10.0.0.5") == 0);

    Session* s = get_session(&head, 10, &mtx);
    assert(s != NULL);
    assert(s->logged_in == 0);
    s->logged_in = 1;
    s->user_id = 42;
    assert(is_user_logged_in(&head, 42, &mtx) == 1);
    assert(is_user_logged_in(&head, 99, &mtx) == 0);

    /* Giả lập phiên hết hạn. */
    s->last_active -= 10;
    assert(is_session_expired(s, 5) == 1);
    touch_session(&head, 10, &mtx);
    assert(is_session_expired(s, 5) == 0);

    remove_session(&head, 10, &mtx);
    assert(count_sessions(&head, &mtx) == 1);
    assert(is_user_logged_in(&head, 42, &mtx) == 0);

    clear_all_sessions(&head, &mtx);
    assert(count_sessions(&head, &mtx) == 0);
    printf("PASS: test_sessions\n");
}

/* ================================
 * 3. Test Logger đa luồng
 * ================================ */
static void* logger_worker(void* arg) {
    int tid = *(int*)arg;
    for (int i = 0; i < 25; i++) {
        char detail[64];
        snprintf(detail, sizeof(detail), "thread=%d iter=%d", tid, i);
        log_activity(tid, "127.0.0.1", "TEST_LOG", 0, i, "OK", detail);
    }
    return NULL;
}

static void test_logger_multithread(void) {
    const char* path = "/tmp/test_student_logger.log";
    unlink(path);

    assert(logger_init(path) == 0);

    pthread_t threads[4];
    int tids[4] = {1, 2, 3, 4};
    for (int i = 0; i < 4; i++) {
        assert(pthread_create(&threads[i], NULL, logger_worker, &tids[i]) == 0);
    }
    for (int i = 0; i < 4; i++) {
        pthread_join(threads[i], NULL);
    }
    logger_close();

    FILE* fp = fopen(path, "r");
    assert(fp != NULL);

    int line_count = 0;
    char line[512];
    while (fgets(line, sizeof(line), fp) != NULL) {
        assert(strstr(line, "action=TEST_LOG") != NULL);
        assert(strstr(line, "status=OK") != NULL);
        line_count++;
    }
    fclose(fp);
    unlink(path);

    assert(line_count == 100);
    printf("PASS: test_logger_multithread (100 lines intact)\n");
}

int main(void) {
    test_stream_fragmented();
    test_stream_sticky_packets();
    test_stream_overflow_and_recovery();
    test_stream_timeout_and_eof();
    test_sessions();
    test_logger_multithread();
    printf("ALL UNIT TESTS PASSED!\n");
    return 0;
}
