#include "main.h"
#include "../common/constants.h"
#include "handlers/client_handler.h"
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
    handle_client(&client_fd);

    remove_session(&head, client_fd, &session_mutex);
    close(client_fd);
    return NULL;
}

int main(void) {
    const char *port = getenv("SERVER_PORT");
    int server_fd = start_server(port && *port ? atoi(port) : PORT);
    if (server_fd < 0) {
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

        int* arg = malloc(sizeof(arg));
        *arg = client_fd;

        if (count_sessions(&head, &session_mutex) >= MAX_CONNECTIONS) {
            printf("[SERVER Max connections reached.\n");
            continue;
        }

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
    return 0;
}
