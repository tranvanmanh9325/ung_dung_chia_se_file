#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H

#include <pthread.h>
#include <sodium.h>
#include <stddef.h>
#include <time.h>

/* Kích thước bộ đệm đọc dòng TCP (xử lý dính gói và tách gói). */
#define LINE_BUF_SIZE 4096

/* Mã trả về cho stream_read_line(). */
#define STREAM_OK       0
#define STREAM_EOF     -1
#define STREAM_TIMEOUT -2
#define STREAM_OVERFLOW -3

/* Thời gian chờ phiên không hoạt động mặc định (30 phút = 1800 giây). */
#define DEFAULT_SESSION_TIMEOUT_SECONDS 1800

typedef struct {
    int fd;
    char buf[LINE_BUF_SIZE];
    size_t len;
} StreamReader;

typedef struct Session {
    int client_fd;
    long user_id;
    int logged_in;
    int current_group_id;
    int current_entry_id;
    char current_dir[1024];

    /* Các trường bổ sung cho quản lý tài khoản, phiên và ghi log. */
    char username[65];
    char client_ip[64];
    time_t created_at;
    time_t last_active;

    struct Session* next;
} Session;

// Server start helper
int start_server(int port);

// Hash a password with libsodium's password hashing (Argon2id).
int hash_password(const char* raw_password, char* hash);

// Session management
int add_session(Session** head, int client_fd, pthread_mutex_t* session_mutex);
int add_session_with_ip(Session** head, int client_fd, const char* client_ip, pthread_mutex_t* session_mutex);
void remove_session(Session** head, int client_fd, pthread_mutex_t* session_mutex);
Session* get_session(Session** head, int client_fd, pthread_mutex_t* session_mutex);
int count_sessions(Session** head, pthread_mutex_t* session_mutex);
int is_user_logged_in(Session** head, long user_id, pthread_mutex_t* session_mutex);
void touch_session(Session** head, int client_fd, pthread_mutex_t* session_mutex);
int is_session_expired(const Session* session, int timeout_seconds);
int get_session_timeout_seconds(void);
void get_session_ip(Session** head, int client_fd, pthread_mutex_t* session_mutex, char* out_ip, size_t out_size);
void clear_all_sessions(Session** head, pthread_mutex_t* session_mutex);

// Data transfer & line framing
int send_all(int socket_fd, const void* data, size_t length);
int recv_all(int socket_fd, void* buffer, size_t length);
int send_response(int client_fd, const char* response);
int recv_until_terminator(int socket_fd, char* buffer, size_t capacity, const char* delimiter);

void stream_reader_init(StreamReader* sr, int fd);
int stream_read_line(StreamReader* sr, char* out, size_t out_size, int timeout_ms);

// File transfer
int start_passive_listener(int client_fd);
int accept_passive_connection(int data_listener_fd);
int send_file(int socket_fd, const char* filepath, size_t size);
int recv_file(int socket_fd, const char* filepath, size_t size);

// Log writing
void write_log(
    const char* action,
    long user_id,
    long group_id,
    long target_id,
    const char* status,
    const char* detail
);

#endif
