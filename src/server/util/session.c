#include "session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void close_fd_safe(int *fd)
{
    if (fd != NULL && *fd >= 0) {
        close(*fd);
        *fd = -1;
    }
}

int session_manager_init(SessionManager *mgr, size_t max_sessions, int idle_timeout_sec)
{
    if (mgr == NULL) {
        return -1;
    }
    memset(mgr, 0, sizeof(*mgr));
    mgr->head = NULL;
    mgr->count = 0;
    mgr->max_sessions = max_sessions;
    mgr->idle_timeout_sec = idle_timeout_sec;
    if (pthread_mutex_init(&mgr->lock, NULL) != 0) {
        return -1;
    }
    return 0;
}

void session_manager_destroy(SessionManager *mgr)
{
    if (mgr == NULL) {
        return;
    }

    pthread_mutex_lock(&mgr->lock);
    Session *cur = mgr->head;
    while (cur != NULL) {
        Session *next = cur->next;
        close_fd_safe(&cur->data_fd);
        close_fd_safe(&cur->pasv_listen_fd);
        close_fd_safe(&cur->control_fd);
        free(cur);
        cur = next;
    }
    mgr->head = NULL;
    mgr->count = 0;
    pthread_mutex_unlock(&mgr->lock);
    pthread_mutex_destroy(&mgr->lock);
}

Session *session_create(SessionManager *mgr, int control_fd, const char *client_addr)
{
    if (mgr == NULL || control_fd < 0) {
        return NULL;
    }

    pthread_mutex_lock(&mgr->lock);
    if (mgr->max_sessions > 0 && mgr->count >= mgr->max_sessions) {
        pthread_mutex_unlock(&mgr->lock);
        return NULL;
    }

    Session *s = calloc(1, sizeof(Session));
    if (s == NULL) {
        pthread_mutex_unlock(&mgr->lock);
        return NULL;
    }

    time_t now = time(NULL);
    s->control_fd = control_fd;
    s->data_fd = -1;
    s->pasv_listen_fd = -1;
    s->user_id = 0;
    s->authenticated = 0;
    s->current_group_id = 0;
    s->current_entry_id = 0;
    snprintf(s->current_directory, sizeof(s->current_directory), "/");
    snprintf(s->client_addr, sizeof(s->client_addr), "%s",
             (client_addr != NULL && client_addr[0] != '\0') ? client_addr : "unknown");
    s->connected_at = now;
    s->login_at = 0;
    s->last_active_at = now;
    net_stream_init(&s->stream);

    s->next = mgr->head;
    mgr->head = s;
    mgr->count++;
    pthread_mutex_unlock(&mgr->lock);
    return s;
}

Session *session_find_by_fd(SessionManager *mgr, int control_fd)
{
    if (mgr == NULL || control_fd < 0) {
        return NULL;
    }

    pthread_mutex_lock(&mgr->lock);
    Session *cur = mgr->head;
    while (cur != NULL) {
        if (cur->control_fd == control_fd) {
            pthread_mutex_unlock(&mgr->lock);
            return cur;
        }
        cur = cur->next;
    }
    pthread_mutex_unlock(&mgr->lock);
    return NULL;
}

Session *session_find_by_user_id(SessionManager *mgr, long user_id)
{
    if (mgr == NULL || user_id <= 0) {
        return NULL;
    }

    pthread_mutex_lock(&mgr->lock);
    Session *cur = mgr->head;
    while (cur != NULL) {
        if (cur->authenticated && cur->user_id == user_id) {
            pthread_mutex_unlock(&mgr->lock);
            return cur;
        }
        cur = cur->next;
    }
    pthread_mutex_unlock(&mgr->lock);
    return NULL;
}

int session_authenticate(SessionManager *mgr, Session *session, long user_id, const char *username)
{
    if (mgr == NULL || session == NULL || user_id <= 0 || username == NULL) {
        return -1;
    }

    pthread_mutex_lock(&mgr->lock);
    if (session->authenticated) {
        pthread_mutex_unlock(&mgr->lock);
        return -1;
    }

    /* Chong dang nhap trung cung 1 tai khoan tai 2 phien dong thoi */
    Session *cur = mgr->head;
    while (cur != NULL) {
        if (cur != session && cur->authenticated && cur->user_id == user_id) {
            pthread_mutex_unlock(&mgr->lock);
            return -1;
        }
        cur = cur->next;
    }

    time_t now = time(NULL);
    session->user_id = user_id;
    snprintf(session->username, sizeof(session->username), "%s", username);
    session->authenticated = 1;
    session->current_group_id = 0;
    session->current_entry_id = 0;
    snprintf(session->current_directory, sizeof(session->current_directory), "/");
    session->login_at = now;
    session->last_active_at = now;

    pthread_mutex_unlock(&mgr->lock);
    return 0;
}

void session_close_data(Session *session)
{
    if (session == NULL) {
        return;
    }
    close_fd_safe(&session->data_fd);
    close_fd_safe(&session->pasv_listen_fd);
}

void session_logout(SessionManager *mgr, Session *session)
{
    if (mgr == NULL || session == NULL) {
        return;
    }

    pthread_mutex_lock(&mgr->lock);
    session->user_id = 0;
    session->username[0] = '\0';
    session->authenticated = 0;
    session->current_group_id = 0;
    session->current_entry_id = 0;
    snprintf(session->current_directory, sizeof(session->current_directory), "/");
    session->login_at = 0;
    session_close_data(session);
    pthread_mutex_unlock(&mgr->lock);
}

void session_clear_group_for_user(SessionManager *mgr, long user_id, long group_id)
{
    if (mgr == NULL || user_id <= 0 || group_id <= 0) {
        return;
    }

    pthread_mutex_lock(&mgr->lock);
    Session *cur = mgr->head;
    while (cur != NULL) {
        if (cur->authenticated && cur->user_id == user_id && cur->current_group_id == group_id) {
            cur->current_group_id = 0;
            cur->current_entry_id = 0;
            snprintf(cur->current_directory, sizeof(cur->current_directory), "/");
        }
        cur = cur->next;
    }
    pthread_mutex_unlock(&mgr->lock);
}

void session_touch(Session *session, time_t now)
{
    if (session == NULL) {
        return;
    }
    session->last_active_at = now;
}

bool session_is_expired(const Session *session, time_t now, int timeout_sec)
{
    if (session == NULL || timeout_sec <= 0) {
        return false;
    }
    return (now - session->last_active_at) >= (time_t)timeout_sec;
}

void session_remove(SessionManager *mgr, int control_fd)
{
    if (mgr == NULL || control_fd < 0) {
        return;
    }

    pthread_mutex_lock(&mgr->lock);
    Session **pp = &mgr->head;
    Session *target = NULL;
    while (*pp != NULL) {
        if ((*pp)->control_fd == control_fd) {
            target = *pp;
            *pp = target->next;
            mgr->count--;
            break;
        }
        pp = &(*pp)->next;
    }
    pthread_mutex_unlock(&mgr->lock);

    if (target != NULL) {
        close_fd_safe(&target->data_fd);
        close_fd_safe(&target->pasv_listen_fd);
        close_fd_safe(&target->control_fd);
        free(target);
    }
}

size_t session_count(SessionManager *mgr)
{
    if (mgr == NULL) {
        return 0;
    }
    pthread_mutex_lock(&mgr->lock);
    size_t c = mgr->count;
    pthread_mutex_unlock(&mgr->lock);
    return c;
}
