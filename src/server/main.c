#include "main.h"
#include "../common/constants.h"
#include "handlers/client_handler.h"
#include "util/logger.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

Session* head = NULL;
pthread_mutex_t session_mutex = PTHREAD_MUTEX_INITIALIZER;

// 1 worker = 1 thread
static void* client_worker(void* arg) {
    int client_fd = *(int*)arg;
    free(arg);

    printf("[SERVER] Connection found from socket no. %d\n", client_fd);
    log_activity(-1, "server", "CONNECT", 0, client_fd, "OK", "connected");

    handle_client(&client_fd);

    log_activity(-1, "server", "DISCONNECT", 0, client_fd, "OK", "disconnected");
    remove_session(&head, client_fd, &session_mutex);
    close(client_fd);
    return NULL;
}

int main(void) {
    logger_init(NULL);

    const char *port = getenv("SERVER_PORT");
    int server_fd = start_server(port && *port ? atoi(port) : PORT);
    if (server_fd < 0) {
        logger_close();
        return 1;
    }

    while (1) {
        int client_fd = accept(server_fd, NULL, NULL);

        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            continue;
        }

        if (count_sessions(&head, &session_mutex) >= MAX_CONNECTIONS) {
            const char* msg = "405 Connection Limit Reached\r\n\r\n";
            printf("[SERVER] Max connections reached.\n");
            send_all(client_fd, msg, strlen(msg));
            log_activity(-1, "server", "CONNECT", 0, 0, "FAIL", "max connections");
            close(client_fd);
            continue;
        }

        int* arg = malloc(sizeof(int));
        if (arg == NULL) {
            perror("malloc");
            close(client_fd);
            continue;
        }
        *arg = client_fd;

        if (add_session(&head, client_fd, &session_mutex) < 0) {
            close(client_fd);
            free(arg);
            continue;
        }

        pthread_t thread;
        int thread_error = pthread_create(&thread, NULL, client_worker, arg);
        if (thread_error != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(thread_error));
            remove_session(&head, client_fd, &session_mutex);
            free(arg);
            close(client_fd);
            continue;
        }
        pthread_detach(thread);
    }

    close(server_fd);
    logger_close();
    return 0;
}
