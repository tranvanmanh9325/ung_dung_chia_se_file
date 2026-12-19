#include "main.h"
#include "../common/constants.h"
#include "db/repository/user_repo.h"
#include "handlers/client_handler.h"
#include "util/logger.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* Danh sách liên kết lưu tất cả các phiên (Session) đang kết nối. */
Session* head = NULL;
pthread_mutex_t session_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Cờ = 1 khi server đang chạy, đổi về 0 khi bấm Ctrl+C (SIGINT/SIGTERM). */
volatile sig_atomic_t g_server_running = 1;

static void on_shutdown_signal(int sig) {
    (void)sig;
    g_server_running = 0;
}

/* Cài đặt xử lý tín hiệu hệ điều hành. */
static void setup_signals(void) {
    /* Bỏ qua SIGPIPE để khi gửi vào socket đã đóng server không bị tắt đột ngột. */
    signal(SIGPIPE, SIG_IGN);

    /* Không dùng SA_RESTART để poll() thoát ngay khi người dùng bấm Ctrl+C. */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_shutdown_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
}

/* Đọc cổng từ biến môi trường SERVER_PORT nếu có, mặc định là PORT (8001). */
static int get_server_port(void) {
    const char* env_port = getenv("SERVER_PORT");
    if (env_port != NULL && env_port[0] != '\0') {
        char* end = NULL;
        long val = strtol(env_port, &end, 10);
        if (end != env_port && *end == '\0' && val > 0 && val <= 65535) {
            return (int)val;
        }
    }
    return PORT;
}

/* Hàm chạy trên luồng (thread) riêng cho mỗi client. */
static void* client_worker(void* arg) {
    int client_fd = *(int*)arg;
    free(arg);

    char ip[64] = "unknown";
    get_session_ip(&head, client_fd, &session_mutex, ip, sizeof(ip));
    printf("[SERVER] Client connected: %s (fd=%d)\n", ip, client_fd);
    fflush(stdout);

    /* Phục vụ toàn bộ lệnh của client này cho tới khi ngắt kết nối. */
    handle_client(&client_fd);

    /* Lấy user_id lần cuối trước khi xóa session để ghi log DISCONNECT. */
    long user_id = -1;
    pthread_mutex_lock(&session_mutex);
    for (Session* s = head; s != NULL; s = s->next) {
        if (s->client_fd == client_fd) {
            if (s->logged_in) user_id = s->user_id;
            snprintf(ip, sizeof(ip), "%s", s->client_ip);
            break;
        }
    }
    pthread_mutex_unlock(&session_mutex);

    remove_session(&head, client_fd, &session_mutex);
    close(client_fd);

    log_activity(user_id, ip, "DISCONNECT", 0, 0, "OK", "client disconnected");
    printf("[SERVER] Client closed (fd=%d)\n", client_fd);
    fflush(stdout);
    return NULL;
}

/* Chấp nhận 1 kết nối mới, tạo Session và sinh 1 thread riêng để phục vụ. */
static void accept_and_spawn_client(int server_fd) {
    /* Bước 1: Gọi accept() để nhận kết nối TCP mới và lấy địa chỉ IP client. */
    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);
    int client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &addr_len);
    if (client_fd < 0) {
        if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
            perror("accept");
        }
        return;
    }

    char ip[64] = "unknown";
    if (inet_ntop(AF_INET, &client_addr.sin_addr, ip, sizeof(ip)) == NULL) {
        snprintf(ip, sizeof(ip), "unknown");
    }

    /* Bước 2: Nếu vượt quá MAX_CONNECTIONS thì từ chối lịch sự bằng mã 405. */
    if (count_sessions(&head, &session_mutex) >= MAX_CONNECTIONS) {
        send_response(client_fd, "405 Connection Limit Reached\r\n\r\n");
        log_activity(-1, ip, "CONNECTION_LIMIT", 0, 0, "DENIED", "max connections reached");
        close(client_fd);
        return;
    }

    /* Bước 3: Cấp phát biến fd riêng cho thread con (tránh race condition). */
    int* arg = malloc(sizeof(int));
    if (arg == NULL) {
        send_response(client_fd, "500 Server Error\r\n\r\n");
        close(client_fd);
        return;
    }
    *arg = client_fd;

    /* Bước 4: Thêm Session mới vào danh sách liên kết và ghi log CONNECT. */
    if (add_session_with_ip(&head, client_fd, ip, &session_mutex) < 0) {
        free(arg);
        send_response(client_fd, "500 Server Error\r\n\r\n");
        close(client_fd);
        return;
    }
    log_activity(-1, ip, "CONNECT", 0, client_fd, "OK", "client connected");

    /* Bước 5: Tạo thread tách rời (detach) để hệ điều hành tự dọn khi thread kết thúc. */
    pthread_t thread;
    int err = pthread_create(&thread, NULL, client_worker, arg);
    if (err != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(err));
        remove_session(&head, client_fd, &session_mutex);
        free(arg);
        close(client_fd);
        log_activity(-1, ip, "CONNECT", 0, client_fd, "ERROR", "pthread_create failed");
        return;
    }
    pthread_detach(thread);
}

int main(void) {
    /* Bước 1: Thiết lập tín hiệu, file log và thư viện băm mật khẩu libsodium. */
    setup_signals();
    logger_init(NULL);
    if (user_repo_init() < 0) {
        fprintf(stderr, "[SERVER] Failed to initialize libsodium.\n");
        logger_close();
        return 1;
    }

    /* Bước 2: Mở socket TCP và lắng nghe ở cổng đã chọn. */
    int port = get_server_port();
    int server_fd = start_server(port);
    if (server_fd < 0) {
        log_activity(-1, "server", "SERVER_START", 0, port, "ERROR", "start_server failed");
        logger_close();
        return 1;
    }

    char detail[64];
    snprintf(detail, sizeof(detail), "listening on port %d", port);
    log_activity(-1, "server", "SERVER_START", 0, port, "OK", detail);

    /* Bước 3: Vòng lặp chính chờ kết nối mới bằng poll() (timeout 500ms để dễ tắt server). */
    while (g_server_running) {
        struct pollfd pfd;
        pfd.fd = server_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        int pr = poll(&pfd, 1, 500);
        if (pr <= 0) continue;

        accept_and_spawn_client(server_fd);
    }

    /* Bước 4: Đóng socket, giải phóng bộ nhớ và đóng file log gọn gàng. */
    printf("\n[SERVER] Shutting down...\n");
    fflush(stdout);
    close(server_fd);
    clear_all_sessions(&head, &session_mutex);
    log_activity(-1, "server", "SERVER_STOP", 0, port, "OK", "graceful shutdown");
    logger_close();
    return 0;
}
