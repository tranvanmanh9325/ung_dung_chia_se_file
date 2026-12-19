#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../src/server/util/session.h"

static void test_session_lifecycle(void)
{
    SessionManager mgr;
    assert(session_manager_init(&mgr, 3, 2) == 0);

    int sv1[2], sv2[2], sv3[2], sv4[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv1) == 0);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv2) == 0);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv3) == 0);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv4) == 0);

    Session *s1 = session_create(&mgr, sv1[0], "127.0.0.1:1001");
    Session *s2 = session_create(&mgr, sv2[0], "127.0.0.1:1002");
    Session *s3 = session_create(&mgr, sv3[0], "127.0.0.1:1003");
    assert(s1 != NULL && s2 != NULL && s3 != NULL);
    assert(session_count(&mgr) == 3);

    /* Vuot qua max_sessions = 3 */
    assert(session_create(&mgr, sv4[0], "127.0.0.1:1004") == NULL);
    close(sv4[0]);

    assert(session_find_by_fd(&mgr, sv2[0]) == s2);

    /* Xac thuc & chan dang nhap trung */
    assert(session_authenticate(&mgr, s1, 10, "alice") == 0);
    assert(session_authenticate(&mgr, s1, 10, "alice") == -1);
    assert(session_authenticate(&mgr, s2, 10, "alice") == -1);
    assert(session_authenticate(&mgr, s2, 20, "bob") == 0);
    assert(session_find_by_user_id(&mgr, 20) == s2);

    /* Dang xuat cho phep phien khac dang nhap lai tai khoan alice */
    s1->current_group_id = 5;
    session_logout(&mgr, s1);
    assert(s1->authenticated == 0);
    assert(s1->user_id == 0);
    assert(s1->current_group_id == 0);
    assert(strcmp(s1->current_directory, "/") == 0);
    assert(session_authenticate(&mgr, s3, 10, "alice") == 0);

    /* Kiem tra het han phien */
    time_t base = s3->last_active_at;
    assert(session_is_expired(s3, base + 1, 2) == false);
    assert(session_is_expired(s3, base + 2, 2) == true);

    session_remove(&mgr, sv2[0]);
    assert(session_count(&mgr) == 2);
    assert(session_find_by_fd(&mgr, sv2[0]) == NULL);

    session_manager_destroy(&mgr);
    close(sv1[1]);
    close(sv2[1]);
    close(sv3[1]);
    close(sv4[1]);
}

typedef struct {
    SessionManager *mgr;
    int tid;
} thread_arg_t;

static void *concurrent_session_worker(void *arg)
{
    thread_arg_t *a = (thread_arg_t *)arg;
    for (int i = 0; i < 20; ++i) {
        int sv[2];
        assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
        Session *s = session_create(a->mgr, sv[0], "127.0.0.1:9999");
        assert(s != NULL);
        assert(session_find_by_fd(a->mgr, sv[0]) == s);
        session_remove(a->mgr, sv[0]);
        close(sv[1]);
    }
    return NULL;
}

static void test_concurrent_sessions(void)
{
    SessionManager mgr;
    assert(session_manager_init(&mgr, 64, 60) == 0);

    pthread_t threads[4];
    thread_arg_t args[4];
    for (int i = 0; i < 4; ++i) {
        args[i].mgr = &mgr;
        args[i].tid = i;
        assert(pthread_create(&threads[i], NULL, concurrent_session_worker, &args[i]) == 0);
    }
    for (int i = 0; i < 4; ++i) {
        pthread_join(threads[i], NULL);
    }

    assert(session_count(&mgr) == 0);
    session_manager_destroy(&mgr);
}

int main(void)
{
    test_session_lifecycle();
    test_concurrent_sessions();
    puts("PASS: test_session");
    return 0;
}
