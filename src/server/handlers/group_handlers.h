#ifndef GROUP_HANDLERS_H
#define GROUP_HANDLERS_H

#include <libpq-fe.h>
#include <pthread.h>
#include "../util/server_utils.h"

/* Group/request/invite handlers send their response directly to client_fd. */
void handle_see_all_groups(int client_fd, Session** head, PGconn* conn, pthread_mutex_t* session_mutex);
void handle_create_group(int client_fd, Session** head, PGconn* conn, const char* group_name, pthread_mutex_t* session_mutex);
void handle_search_group(int client_fd, Session** head, PGconn* conn, const char* keyword, pthread_mutex_t* session_mutex);
void handle_leave_group(int client_fd, Session** head, long group_id, PGconn* conn, pthread_mutex_t* session_mutex);

void handle_list_all_members(int client_fd, Session** head, long group_id, PGconn* conn, pthread_mutex_t* session_mutex);

void handle_create_request(int client_fd, Session** head, long group_id, PGconn* conn, pthread_mutex_t* session_mutex);
void handle_list_requests(int client_fd, Session** head, long group_id, PGconn* conn, pthread_mutex_t* session_mutex);
void handle_process_request(int client_fd, Session** head, long group_id, long requester_id, const char* action, PGconn* conn, pthread_mutex_t* session_mutex);

void handle_create_invite(int client_fd, Session** head, long group_id, long invitee_id, PGconn* conn, pthread_mutex_t* session_mutex);
void handle_list_invites(int client_fd, Session** head, PGconn* conn, pthread_mutex_t* session_mutex);
void handle_process_invite(int client_fd, Session** head, long group_id, const char* action, PGconn* conn, pthread_mutex_t* session_mutex);

#endif
