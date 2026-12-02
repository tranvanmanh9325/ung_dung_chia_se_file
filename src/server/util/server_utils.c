
#include "server_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

// Head of the session linked list
static Session* session_head = NULL;

int start_server(int port) {
    int server_fd;
    int opt = 1;
    struct sockaddr_in address;

    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd < 0) {
        perror("socket");
        return -1;
    }

    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
                   &opt, sizeof(opt)) < 0) {
        perror("setsockopt SO_REUSEADDR");
        close(server_fd);
        return -1;
    }

#ifdef SO_REUSEPORT
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEPORT,
                   &opt, sizeof(opt)) < 0) {
        perror("setsockopt SO_REUSEPORT");
        close(server_fd);
        return -1;
    }
#endif

    memset(&address, 0, sizeof(address));

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr*)&address,
             sizeof(address)) < 0) {
        perror("bind");
        close(server_fd);
        return -1;
    }

    if (listen(server_fd, 3) < 0) {
        perror("listen");
        close(server_fd);
        return -1;
    }

    return server_fd;
}

void add_session(Session* session) {
    if (session == NULL) {
        return;
    }

    // Avoid adding the same client socket twice
    if (get_session(session->client_fd) != NULL) {
        return;
    }

    session->next = session_head;
    session_head = session;
}


void remove_session(int client_fd) {
    Session** current = &session_head;

    while (*current != NULL) {
        if ((*current)->client_fd == client_fd) {
            Session* to_remove = *current;

            *current = to_remove->next;

            free(to_remove);
            return;
        }

        current = &((*current)->next);
    }
}


Session* get_session(int client_fd) {
    Session* current = session_head;

    while (current != NULL) {
        if (current->client_fd == client_fd) {
            return current;
        }

        current = current->next;
    }

    return NULL;
}

int send_all(int socket_fd, const void* data, size_t length) {
    const char* ptr = (const char*)data;
    size_t total_sent = 0;

    while (total_sent < length) {
        ssize_t sent = send(
            socket_fd,
            ptr + total_sent,
            length - total_sent,
            0
        );

        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }

            return 0;
        }

        if (sent == 0) {
            return 0;
        }

        total_sent += (size_t)sent;
    }

    return 1;
}


int recv_all(int socket_fd, void* buffer, size_t length) {
    char* ptr = (char*)buffer;
    size_t total_received = 0;

    while (total_received < length) {
        ssize_t received = recv(
            socket_fd,
            ptr + total_received,
            length - total_received,
            0
        );

        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }

            return 0;
        }

        if (received == 0) {
            return 0;
        }

        total_received += (size_t)received;
    }

    return 1;
}

void log_write(const char* status, const char* message) {
    time_t current_time = time(NULL);
    struct tm* local_time = localtime(&current_time);

    char timestamp[32];

    if (local_time != NULL) {
        strftime(
            timestamp,
            sizeof(timestamp),
            "%Y-%m-%d %H:%M:%S",
            local_time
        );
    } else {
        snprintf(timestamp, sizeof(timestamp), "Unknown time");
    }

    fprintf(
        stderr,
        "[%s] [%s] %s\n",
        timestamp,
        status != NULL ? status : "INFO",
        message != NULL ? message : ""
    );

    fflush(stderr);
}