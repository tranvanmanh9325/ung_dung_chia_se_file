#include "main.h"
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
    int server_fd = start_server(PORT);
    if (server_fd < 0) {
        return EXIT_FAILURE;
    }

    int exit_status = EXIT_SUCCESS;
    while (1) {
        int client_fd = accept(server_fd, NULL, NULL);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            exit_status = EXIT_FAILURE;
            break;
        }

        int* client_fd_arg = malloc(sizeof(*client_fd_arg));
        if (client_fd_arg == NULL) {
            perror("malloc");
            close(client_fd);
            continue;
        }
        *client_fd_arg = client_fd;

        if (add_session(&head, client_fd, &session_mutex) < 0) {
            close(client_fd);
            free(client_fd_arg);
            continue;
        }

        pthread_t thread;
        int thread_error = pthread_create(&thread, NULL, client_worker, client_fd_arg);
        if (thread_error != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(thread_error));
            remove_session(&head, client_fd, &session_mutex);
            free(client_fd_arg);
            close(client_fd);
            continue;
        }
        pthread_detach(thread);
    }

    close(server_fd);
    return exit_status;
}
