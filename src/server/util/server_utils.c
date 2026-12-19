#include "server_utils.h"
#include "logger.h"
#include "../../common/constants.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* =====================================================================
 * PHẦN 1: BĂM MẬT KHẨU & KHỞI ĐỘNG SOCKET SERVER
 * ===================================================================== */

int hash_password(const char *raw_password, char *hash) {
    if (raw_password == NULL || hash == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (sodium_init() < 0) {
        return -1;
    }
    return crypto_pwhash_str(
        hash,
        raw_password,
        strlen(raw_password),
        crypto_pwhash_OPSLIMIT_INTERACTIVE,
        crypto_pwhash_MEMLIMIT_INTERACTIVE
    );
}

int start_server(int port) {
    /* Bước 1: Tạo socket TCP. */
    int server_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server_fd < 0) {
        perror("socket");
        return -1;
    }

    /* Bước 2: Cho phép dùng lại cổng ngay sau khi tắt server (tránh lỗi Address already in use). */
    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(server_fd);
        return -1;
    }

    /* Bước 3: Gắn địa chỉ IP và cổng cho socket. */
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY; /* Nhận kết nối từ mọi IP. */
    addr.sin_port = htons((uint16_t)port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(server_fd);
        return -1;
    }

    /* Bước 4: Bắt đầu lắng nghe kết nối đến. */
    if (listen(server_fd, MAX_CONNECTIONS) < 0) {
        perror("listen");
        close(server_fd);
        return -1;
    }

    printf("Server started on port %d....\n", port);
    fflush(stdout);
    return server_fd;
}

int start_passive_listener(int client_fd) {
    (void)client_fd;
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = 0; /* Hệ điều hành tự chọn cổng trống. */

    int data_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (data_fd < 0) return -1;

    int reuse = 1;
    if (setsockopt(data_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        close(data_fd);
        return -1;
    }
    if (bind(data_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(data_fd);
        return -1;
    }
    if (listen(data_fd, 1) < 0) {
        close(data_fd);
        return -1;
    }
    return data_fd;
}

int accept_passive_connection(int listener_fd) {
    int data_fd;
    do {
        data_fd = accept(listener_fd, NULL, NULL);
    } while (data_fd < 0 && errno == EINTR);

    close(listener_fd);
    return data_fd;
}

/* =====================================================================
 * PHẦN 2: QUẢN LÝ PHIÊN (SESSION) BẰNG DANH SÁCH LIÊN KẾT
 * Mỗi client kết nối tới server sẽ có 1 nút Session trong danh sách.
 * Luôn khóa session_mutex trước khi đọc/sửa danh sách để tránh xung đột.
 * ===================================================================== */

int add_session_with_ip(
    Session **head,
    int client_fd,
    const char *client_ip,
    pthread_mutex_t *session_mutex
) {
    if (head == NULL || session_mutex == NULL) return -1;

    Session *node = calloc(1, sizeof(Session));
    if (node == NULL) {
        perror("calloc");
        return -1;
    }

    time_t now = time(NULL);
    node->client_fd = client_fd;
    node->user_id = -1;
    node->logged_in = 0;
    node->current_group_id = -1;
    node->current_entry_id = 0;
    node->created_at = now;
    node->last_active = now;

    const char *ip = (client_ip != NULL && client_ip[0] != '\0') ? client_ip : "unknown";
    snprintf(node->client_ip, sizeof(node->client_ip), "%s", ip);

    /* Thêm nút mới vào đầu danh sách liên kết. */
    pthread_mutex_lock(session_mutex);
    node->next = *head;
    *head = node;
    pthread_mutex_unlock(session_mutex);
    return 0;
}

int add_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    return add_session_with_ip(head, client_fd, "unknown", session_mutex);
}

void remove_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    if (head == NULL || session_mutex == NULL) return;

    pthread_mutex_lock(session_mutex);

    Session *cur = *head;
    Session *prev = NULL;
    while (cur != NULL) {
        if (cur->client_fd == client_fd) {
            if (prev == NULL) {
                *head = cur->next; /* Nút cần xóa ở đầu danh sách. */
            } else {
                prev->next = cur->next;
            }
            free(cur);
            break;
        }
        prev = cur;
        cur = cur->next;
    }

    pthread_mutex_unlock(session_mutex);
}

Session* get_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    if (head == NULL || session_mutex == NULL) return NULL;

    pthread_mutex_lock(session_mutex);

    Session *cur = *head;
    while (cur != NULL) {
        if (cur->client_fd == client_fd) {
            pthread_mutex_unlock(session_mutex);
            return cur;
        }
        cur = cur->next;
    }

    pthread_mutex_unlock(session_mutex);
    return NULL;
}

int count_sessions(Session** head, pthread_mutex_t* session_mutex) {
    if (head == NULL || session_mutex == NULL) return 0;

    int count = 0;
    pthread_mutex_lock(session_mutex);
    for (Session *cur = *head; cur != NULL; cur = cur->next) {
        count++;
    }
    pthread_mutex_unlock(session_mutex);
    return count;
}

int is_user_logged_in(Session** head, long user_id, pthread_mutex_t* session_mutex) {
    if (head == NULL || session_mutex == NULL || user_id <= 0) return 0;

    int found = 0;
    pthread_mutex_lock(session_mutex);
    for (Session *cur = *head; cur != NULL; cur = cur->next) {
        if (cur->logged_in && cur->user_id == user_id) {
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(session_mutex);
    return found;
}

void touch_session(Session** head, int client_fd, pthread_mutex_t* session_mutex) {
    if (head == NULL || session_mutex == NULL) return;

    pthread_mutex_lock(session_mutex);
    for (Session *cur = *head; cur != NULL; cur = cur->next) {
        if (cur->client_fd == client_fd) {
            cur->last_active = time(NULL);
            break;
        }
    }
    pthread_mutex_unlock(session_mutex);
}

int is_session_expired(const Session* session, int timeout_seconds) {
    if (session == NULL || timeout_seconds <= 0) return 0;
    return (time(NULL) - session->last_active) >= (time_t)timeout_seconds;
}

int get_session_timeout_seconds(void) {
    const char* env_val = getenv("SESSION_TIMEOUT");
    if (env_val != NULL && env_val[0] != '\0') {
        char* end = NULL;
        long val = strtol(env_val, &end, 10);
        if (end != env_val && *end == '\0' && val > 0 && val <= 86400) {
            return (int)val;
        }
    }
    return DEFAULT_SESSION_TIMEOUT_SECONDS;
}

void get_session_ip(
    Session** head,
    int client_fd,
    pthread_mutex_t* session_mutex,
    char* out_ip,
    size_t out_size
) {
    if (out_ip == NULL || out_size == 0) return;

    snprintf(out_ip, out_size, "unknown");
    if (head == NULL || session_mutex == NULL) return;

    pthread_mutex_lock(session_mutex);
    for (Session *cur = *head; cur != NULL; cur = cur->next) {
        if (cur->client_fd == client_fd) {
            snprintf(out_ip, out_size, "%s", cur->client_ip);
            break;
        }
    }
    pthread_mutex_unlock(session_mutex);
}

void clear_all_sessions(Session** head, pthread_mutex_t* session_mutex) {
    if (head == NULL || session_mutex == NULL) return;

    pthread_mutex_lock(session_mutex);
    Session *cur = *head;
    while (cur != NULL) {
        Session *next = cur->next;
        free(cur);
        cur = next;
    }
    *head = NULL;
    pthread_mutex_unlock(session_mutex);
}

/* =====================================================================
 * PHẦN 3: GỬI/NHẬN ĐỦ BYTE & XỬ LÝ TRUYỀN DÒNG TCP (STREAM READER)
 * Vì TCP là luồng byte, 1 lệnh có thể bị TÁCH thành nhiều gói nhỏ,
 * hoặc nhiều lệnh có thể bị DÍNH vào chung 1 gói.
 * ===================================================================== */

/* Gửi lặp lại cho tới khi gửi hết đúng `length` byte. */
int send_all(int socket_fd, const void *data, size_t length) {
    const char *ptr = (const char *)data;
    size_t sent_total = 0;

    while (sent_total < length) {
        ssize_t n = send(socket_fd, ptr + sent_total, length - sent_total, 0);
        if (n < 0 && errno == EINTR) continue; /* Bị tín hiệu cắt ngang -> gửi lại. */
        if (n <= 0) return -1;
        sent_total += (size_t)n;
    }
    return 0;
}

/* Nhận lặp lại cho tới khi nhận đủ đúng `length` byte. */
int recv_all(int socket_fd, void *buffer, size_t length) {
    char *ptr = (char *)buffer;
    size_t recv_total = 0;

    while (recv_total < length) {
        ssize_t n = recv(socket_fd, ptr + recv_total, length - recv_total, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        recv_total += (size_t)n;
    }
    return 0;
}

int send_response(int client_fd, const char *response) {
    if (response == NULL) return -1;
    return send_all(client_fd, response, strlen(response));
}

void stream_reader_init(StreamReader *sr, int fd) {
    if (sr == NULL) return;
    sr->fd = fd;
    sr->len = 0;
}

/* Hàm phụ 1: Chờ socket có dữ liệu bằng poll().
 * Trả về: 1 = có dữ liệu để đọc, 0 = hết giờ chờ (timeout), -1 = lỗi. */
static int wait_readable(int fd, int timeout_ms) {
    for (;;) {
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        int pr = poll(&pfd, 1, timeout_ms);
        if (pr < 0 && errno == EINTR) continue;
        if (pr == 0) return 0;
        if (pr < 0) return -1;
        return 1;
    }
}

/* Hàm phụ 2: Khi 1 dòng dài quá bộ đệm LINE_BUF_SIZE, đọc bỏ phần còn lại
 * của dòng đó cho tới khi gặp '\n', nhưng vẫn giữ lại dữ liệu của dòng sau. */
static int drain_long_line(StreamReader *sr, int timeout_ms) {
    char discard[1024];
    sr->len = 0;

    for (;;) {
        int ready = wait_readable(sr->fd, timeout_ms);
        if (ready == 0) return STREAM_TIMEOUT;
        if (ready < 0) return STREAM_EOF;

        ssize_t n = recv(sr->fd, discard, sizeof(discard), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return STREAM_EOF;

        char *nl = memchr(discard, '\n', (size_t)n);
        if (nl != NULL) {
            /* Giữ lại các byte nằm SAU '\n' để lệnh kế tiếp không bị mất. */
            size_t after = (size_t)n - (size_t)(nl - discard) - 1;
            if (after > sizeof(sr->buf)) after = sizeof(sr->buf);
            if (after > 0) {
                memcpy(sr->buf, nl + 1, after);
                sr->len = after;
            }
            return STREAM_OVERFLOW;
        }
    }
}

/* Đọc đúng 1 dòng lệnh kết thúc bằng '\n' (tự cắt bỏ '\r' nếu là "\r\n"). */
int stream_read_line(StreamReader *sr, char *out, size_t out_size, int timeout_ms) {
    if (sr == NULL || out == NULL || out_size < 2) return STREAM_EOF;

    for (;;) {
        /* Bước 1: Kiểm tra trong bộ đệm sr->buf đã có dấu xuống dòng '\n' chưa. */
        char *nl = memchr(sr->buf, '\n', sr->len);
        if (nl != NULL) {
            size_t pos = (size_t)(nl - sr->buf);
            size_t line_len = (pos > 0 && sr->buf[pos - 1] == '\r') ? (pos - 1) : pos;
            size_t consumed = pos + 1;
            size_t remaining = sr->len - consumed;

            if (line_len >= out_size) {
                /* Dòng quá dài so với mảng `out` -> bỏ dòng này, giữ phần dư phía sau. */
                memmove(sr->buf, sr->buf + consumed, remaining);
                sr->len = remaining;
                out[0] = '\0';
                return STREAM_OVERFLOW;
            }

            /* Chép dòng lệnh ra ngoài và dồn phần dư (lệnh dính gói) về đầu buffer. */
            memcpy(out, sr->buf, line_len);
            out[line_len] = '\0';
            memmove(sr->buf, sr->buf + consumed, remaining);
            sr->len = remaining;
            return STREAM_OK;
        }

        /* Bước 2: Bộ đệm đã đầy mà vẫn chưa gặp '\n' -> dòng quá dài, xả bỏ dòng này. */
        if (sr->len == sizeof(sr->buf)) {
            out[0] = '\0';
            return drain_long_line(sr, timeout_ms);
        }

        /* Bước 3: Chưa đủ 1 dòng -> chờ dữ liệu mới từ socket rồi đọc nối vào cuối buffer. */
        int ready = wait_readable(sr->fd, timeout_ms);
        if (ready == 0) return STREAM_TIMEOUT;
        if (ready < 0) return STREAM_EOF;

        ssize_t n = recv(sr->fd, sr->buf + sr->len, sizeof(sr->buf) - sr->len, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return STREAM_EOF;

        sr->len += (size_t)n;
    }
}

int recv_until_terminator(
    int socket_fd,
    char* buffer,
    size_t capacity,
    const char *delimiter
) {
    if (buffer == NULL || delimiter == NULL || capacity < 2) return -1;

    size_t delim_len = strlen(delimiter);
    if (delim_len == 0 || delim_len >= capacity) return -1;

    size_t total = 0;
    while (total < capacity - 1) {
        ssize_t n = recv(socket_fd, buffer + total, 1, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;

        total++;
        if (total >= delim_len &&
            memcmp(buffer + total - delim_len, delimiter, delim_len) == 0) {
            buffer[total - delim_len] = '\0';
            return 0;
        }
    }

    buffer[total] = '\0';
    return -1;
}

/* =====================================================================
 * PHẦN 4: TRUYỀN FILE THEO TỪNG KHỐI (CHUNK) & GHI LOG
 * ===================================================================== */

int send_file(int socket_fd, const char *filepath, size_t size) {
    if (filepath == NULL) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(filepath, "rb");
    if (file == NULL) return -1;

    unsigned char buffer[BUFFER_SIZE * 4];
    size_t remaining = size;
    int result = 0;

    while (remaining > 0) {
        size_t chunk = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        size_t bytes_read = fread(buffer, 1, chunk, file);
        if (bytes_read != chunk) {
            if (ferror(file) == 0) errno = EIO;
            result = -1;
            break;
        }
        if (send_all(socket_fd, buffer, bytes_read) < 0) {
            result = -1;
            break;
        }
        remaining -= bytes_read;
    }

    if (fclose(file) != 0) result = -1;
    return result;
}

int recv_file(int socket_fd, const char *filepath, size_t size) {
    if (filepath == NULL) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(filepath, "wb");
    if (file == NULL) return -1;

    unsigned char buffer[BUFFER_SIZE * 4];
    size_t remaining = size;
    int result = 0;

    while (remaining > 0) {
        size_t chunk = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        if (recv_all(socket_fd, buffer, chunk) < 0) {
            result = -1;
            break;
        }
        if (fwrite(buffer, 1, chunk, file) != chunk) {
            result = -1;
            break;
        }
        remaining -= chunk;
    }

    if (fclose(file) != 0) result = -1;
    return result;
}

void write_log(
    const char *action,
    long user_id,
    long group_id,
    long target_id,
    const char *status,
    const char *detail
) {
    log_activity(user_id, "server", action, group_id, target_id, status, detail);
}
