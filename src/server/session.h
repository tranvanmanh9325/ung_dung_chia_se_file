#ifndef FILESHARE_SESSION_H
#define FILESHARE_SESSION_H

#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "../common/net_io.h"

#ifndef PATH_MAX
#define PATH_MAX 1024
#endif

typedef struct Session {
    int control_fd;
    int data_fd;
    int pasv_listen_fd;

    long user_id;
    char username[65];
    int authenticated;

    long current_group_id;
    char current_directory[PATH_MAX];

    char client_addr[64];
    time_t connected_at;
    time_t login_at;
    time_t last_active_at;

    net_stream_t stream;
    struct Session *next;
} Session;

typedef struct {
    Session *head;
    size_t count;
    size_t max_sessions;
    int idle_timeout_sec;
    pthread_mutex_t lock;
} SessionManager;

int session_manager_init(SessionManager *mgr, size_t max_sessions, int idle_timeout_sec);
void session_manager_destroy(SessionManager *mgr);

Session *session_create(SessionManager *mgr, int control_fd, const char *client_addr);
Session *session_find_by_fd(SessionManager *mgr, int control_fd);
Session *session_find_by_user_id(SessionManager *mgr, long user_id);

/**
 * Gan thong tin dang nhap cho phien.
 * Tra ve 0 neu thanh cong, -1 neu phien da dang nhap hoac user_id dang online o phien khac.
 */
int session_authenticate(SessionManager *mgr, Session *session, long user_id, const char *username);

/**
 * Dang xuat phien hien tai nhung van giu ket noi control_fd.
 */
void session_logout(SessionManager *mgr, Session *session);

/**
 * Dong data_fd va pasv_listen_fd neu dang mo.
 */
void session_close_data(Session *session);

void session_touch(Session *session, time_t now);
bool session_is_expired(const Session *session, time_t now, int timeout_sec);

/**
 * Dong socket, xoa Session khoi linked list va giai phong bo nho.
 */
void session_remove(SessionManager *mgr, int control_fd);
size_t session_count(SessionManager *mgr);

#endif /* FILESHARE_SESSION_H */
