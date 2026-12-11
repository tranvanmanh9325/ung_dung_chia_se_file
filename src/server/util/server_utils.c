#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <errno.h>
#include "../../common/constants.h"
#include "server_utils.h"

int start_server(int port, pthread_mutex_t* log_mutex) {

    int server_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server_fd < 0) {
        perror("socket");
        log_write("ERROR", "Failed to create a socket for the server", log_mutex);
        return -1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        log_write("ERROR", "Failed to bind address to server socket", log_mutex);
        return -1;
    }

    if (listen(server_fd, MAX_CONNECTIONS) < 0) {
        perror("listen");
        log_write("ERROR", "Failed to setup socket for listening to incoming connections", log_mutex);
        return -1;
    }

    log_write("SUCCESS", "Server started...", log_mutex);
    printf("Server started on port %d....", port);
    return server_fd;

}


void add_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    Session *new_session = malloc(sizeof(Session));

    if (new_session == NULL) {
        perror("malloc");
        return;
    }

    new_session->client_fd = client_fd;
    new_session->user_id = -1;
    new_session->logged_in = 0;
    new_session->current_group_id = -1;
    new_session->current_entry_id = 0;
    new_session->current_dir[0] = '\0';
    new_session->next = NULL;

    pthread_mutex_lock(session_mutex);

    new_session->next = *head;
    *head = new_session;

    pthread_mutex_unlock(session_mutex);
}


void remove_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    pthread_mutex_lock(session_mutex);

    Session *current = *head;
    Session *previous = NULL;

    while (current != NULL) {
        if (current->client_fd == client_fd) {

            if (previous == NULL) {
                *head = current->next;
            } else {
                previous->next = current->next;
            }

            free(current);

            pthread_mutex_unlock(session_mutex);
            return;
        }

        previous = current;
        current = current->next;
    }

    pthread_mutex_unlock(session_mutex);
}


Session* get_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    pthread_mutex_lock(session_mutex);

    Session *current = *head;

    while (current != NULL) {
        if (current->client_fd == client_fd) {
            pthread_mutex_unlock(session_mutex);
            return current;
        }

        current = current->next;
    }

    pthread_mutex_unlock(session_mutex);

    return NULL;
}


int send_all(int socket_fd, const void *data, size_t length) {
    const char *ptr = (const char *)data;
    size_t total_sent = 0;

    while (total_sent < length) {
        ssize_t sent = send(socket_fd, ptr + total_sent, length - total_sent, 0);

        if (sent < 0) {
            if (errno == EINTR) continue;
            return -1;
        }

        if (sent == 0) {
            return -1;
        }

        total_sent += sent;
    }

    return 0;
}

int recv_all(int socket_fd, void *buffer, size_t length) {
    char *ptr = (char *)buffer;
    size_t total_received = 0;

    while (total_received < length) {
        ssize_t received = recv(socket_fd, ptr + total_received, length - total_received, 0);

        if (received < 0) {
            if (errno == EINTR) continue;
            return -1;
        }

        if (received == 0) {
            return -1;
        }

        total_received += received;
    }

    return 0;
}

int recv_until_delimiter(
    int socket_fd,
    char* buffer,
    size_t capacity,
    const char *delimiter
) {
    if (buffer == NULL || delimiter == NULL || capacity < 2)
        return -1;

    char *ptr = (char *)buffer;
    size_t total_received = 0;
    size_t delimiter_length = strlen(delimiter);

    if (delimiter_length == 0 || delimiter_length >= capacity)
        return -1;

    while (total_received < capacity - 1) {
        ssize_t received = recv(
            socket_fd,
            ptr + total_received,
            1,
            0
        );

        if (received < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }

        if (received == 0)
            return -1;

        total_received++;

        if (total_received >= delimiter_length &&
            memcmp(ptr + total_received - delimiter_length,
                delimiter, delimiter_length) == 0) {

            total_received -= delimiter_length;
            ptr[total_received] = '\0';

            return 0;
        }
    }

    ptr[total_received] = '\0';
    return -1;
}


void log_write(const char* status, const char* message, pthread_mutex_t* log_mutex) {

    pthread_mutex_lock(log_mutex);

    FILE *file = fopen(LOG_FILE_PATH, "a");
    if (file == NULL) {
        perror("fopen");
        pthread_mutex_unlock(log_mutex);
        return;
    }

    char log[256];
    snprintf(log, sizeof(log), "[%s] %s\n", status, message);
    fprintf(file, "%s", log);
    fclose(file);

    pthread_mutex_unlock(log_mutex);

}