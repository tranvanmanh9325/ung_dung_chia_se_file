#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H

#include <pthread.h>

typedef struct Session {
    int client_fd;
    long user_id;
    int logged_in;
    int current_group_id;
    int current_entry_id;
    char current_dir[1024];

    struct Session* next;
} Session;

// Server start helper
int start_server(int port, pthread_mutex_t* log_mutex);

// Session management
void add_session(Session** head, int client_fd, pthread_mutex_t* session_mutex);
void remove_session(Session** head, int client_fd, pthread_mutex_t* session_mutex);
Session* get_session(Session** head, int client_fd, pthread_mutex_t* session_mutex);

// Data transfer
int send_all(int socket_fd, const void* data, size_t length);
int recv_all(int socket_fd, void* buffer, size_t length);
int recv_until_delimiter(int socket_fd, char* buffer, size_t capacity, const char* delimiter);

// Logging
void log_write(const char* status, const char* message, pthread_mutex_t* log_mutex);

#endif