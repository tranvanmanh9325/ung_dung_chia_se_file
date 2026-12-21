#define _XOPEN_SOURCE 700
#include "file_handlers.h"
#include "../util/server_utils.h"
#include "../db/database.h"
#include "../db/repository/entry_repo.h"
#include "../db/repository/entry_tree_repo.h"
#include "../db/repository/group_repo.h"
#include "../util/fs_utils.h"
#include "../main.h"
#include "../../common/constants.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static pthread_mutex_t passive_mutex = PTHREAD_MUTEX_INITIALIZER;

static int announce_passive_endpoint(int client_fd, int listener_fd) {
    struct sockaddr_in data_address = {0};
    socklen_t address_length = sizeof(data_address);
    if (getsockname(listener_fd, (struct sockaddr *)&data_address, &address_length) < 0) {
        return -1;
    }

    unsigned int port = ntohs(data_address.sin_port);
    char response[128];
    int response_length = snprintf(
        response,
        sizeof(response),
        "264 Passive Data Connection Ready\r\n%u\r\n\r\n",
        port
    );

    return send_all(client_fd, response, (size_t)response_length);
}


void handle_upload_file(int client_fd, Session **head, PGconn *conn, long group, const char *name, long parent_id, size_t size)
{
    char response[128];
    char parent_path[MAX_PATH_LENGTH];
    char file_path[MAX_PATH_LENGTH];

    printf("[UPLOAD] group=%ld parent=%ld name=%s size=%zu\n",
           group, parent_id, name != NULL ? name : "(null)", size);

    if (head == NULL || conn == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Session *session = get_session(head, client_fd, &session_mutex);
    if (session == NULL || !session->logged_in || session->user_id <= 0) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!fs_user_name(name) || size > (size_t)LLONG_MAX) {
        strcpy(response, "536 File Size Invalid\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }
    if (group <= 0 || parent_id < 0) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    bool exists = false;
    bool is_member = false;
    if (check_group_exists(conn, group, &exists) < 0 ||
        check_group_member(conn, group, session->user_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }
    if (!exists) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }
    if (!is_member) {
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    int parent_result = get_directory_entry_info(
        conn, group, parent_id, parent_path, sizeof(parent_path));
    if (parent_result != 0 || !fs_path_is_safe(parent_path)) {
        strcpy(response, parent_result > 0
            ? "515 Group Access Denied\r\n\r\n"
            : "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    int path_length = snprintf(file_path, sizeof(file_path), "%s/%s",
                               parent_path, name);
    if (path_length < 0 || (size_t)path_length >= sizeof(file_path)) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    bool name_taken = false;
    if (entry_name_taken(conn, group, parent_id, name, &name_taken) != 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }
    if (name_taken) {
        strcpy(response, "527 File Already Exists\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    char temp_path[MAX_PATH_LENGTH];
    pthread_mutex_lock(&fs_tree_mutex);
    int temp_result = fs_temp_name(group, "upload", temp_path, sizeof(temp_path));
    pthread_mutex_unlock(&fs_tree_mutex);
    if (temp_result < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    printf("[UPLOAD] Opening passive listener\n");
    pthread_mutex_lock(&passive_mutex);
    int listener_fd = start_passive_listener(client_fd);
    pthread_mutex_unlock(&passive_mutex);
    if (listener_fd < 0 || announce_passive_endpoint(client_fd, listener_fd) < 0) {
        if (listener_fd >= 0) close(listener_fd);
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        printf("[UPLOAD] Could not open passive listener: %s\n", strerror(errno));
        return;
    }

    printf("[UPLOAD] Waiting for data connection\n");
    const struct timeval accept_timeout = { .tv_sec = 60 };
    setsockopt(listener_fd, SOL_SOCKET, SO_RCVTIMEO, &accept_timeout, sizeof(accept_timeout));
    int data_fd = accept(listener_fd, NULL, NULL);
    int accept_error = errno;
    close(listener_fd);
    if (data_fd < 0) {
        strcpy(response, accept_error == EAGAIN || accept_error == EWOULDBLOCK
            ? "406 Transfer Timeout\r\n\r\n" : "402 Transfer Interrupted\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        printf("[UPLOAD] Data connection failed: %s\n", strerror(errno));
        return;
    }

    const struct timeval timeout = { .tv_sec = 60 };
    if (setsockopt(data_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        close(data_fd);
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    int response_length = snprintf(
        response, sizeof(response),
        "260 Transfer Ready\r\n\r\n261 Transfer Started %zu\r\n\r\n", size);
    if (response_length < 0 || (size_t)response_length >= sizeof(response) ||
        send_all(client_fd, response, (size_t)response_length) < 0) {
        close(data_fd);
        return;
    }

    printf("[UPLOAD] Receiving file bytes\n");
    if (recv_file(data_fd, temp_path, size) < 0) {
        int receive_error = errno;
        close(data_fd);
        unlink(temp_path);
        strcpy(response, receive_error == ENOSPC ? "540 Insufficient Storage\r\n\r\n"
            : receive_error == EAGAIN || receive_error == EWOULDBLOCK
            ? "406 Transfer Timeout\r\n\r\n" : "402 Transfer Interrupted\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        printf("[UPLOAD] Receive failed: %s\n", strerror(errno));
        return;
    }
    close(data_fd);

    name_taken = false;
    int entry_result = -1;
    pthread_mutex_lock(&fs_tree_mutex);
    if (entry_name_taken(conn, group, parent_id, name, &name_taken) == 0 && !name_taken) {
        if (fs_rename_new(temp_path, file_path) != 0) {
            name_taken = errno == EEXIST;
        } else {
            entry_result = entry_create(conn, group, parent_id, name, "FILE",
                                        session->user_id, NULL);
            if (entry_result != 0) unlink(file_path);
        }
    }
    pthread_mutex_unlock(&fs_tree_mutex);
    if (entry_result != 0) {
        unlink(temp_path);
        strcpy(response, name_taken || entry_result == ENTRY_UNIQUE
            ? "527 File Already Exists\r\n\r\n" : "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        printf("[UPLOAD] Could not save file entry\n");
        return;
    }

    strcpy(response, "252 File Upload Successful\r\n\r\n");
    send_all(client_fd, response, strlen(response));
    printf("[UPLOAD] Complete\n");
}

void handle_download_file(
    int client_fd,
    Session** head,
    PGconn* conn,
    long entry_id
) {
    char response[BUFFER_SIZE];
    response[0] = '\0';

    if (head == NULL || conn == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Session* session = get_session(head, client_fd, &session_mutex);

    if (session == NULL || !session->logged_in || session->user_id <= 0) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Session session_data = *session;

    if (entry_id <= 0) {
        strcpy(response, "525 File Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long group_id = 0;
    char file_path[MAX_PATH_LENGTH];

    int file_result = get_file_entry_info(
        conn,
        entry_id,
        &group_id,
        file_path,
        sizeof(file_path)
    );

    if (file_result < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (file_result > 0) {
        strcpy(response, "525 File Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    bool is_member = false;

    if (check_group_member(
            conn,
            group_id,
            session_data.user_id,
            &is_member
        ) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!is_member) {
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Retrieve file information from the server's filesystem.
    struct stat file_stat;

    if (!fs_path_is_safe(file_path) || stat(file_path, &file_stat) < 0 ||
        !S_ISREG(file_stat.st_mode)) {
        strcpy(response, "525 File Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Validate the file size before converting to size_t.
    if (file_stat.st_size < 0 ||
        (uintmax_t)file_stat.st_size > (uintmax_t)SIZE_MAX) {
        strcpy(response, "525 File Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Get the actual file size.
    size_t filesize = (size_t)file_stat.st_size;

    pthread_mutex_lock(&passive_mutex);
    int listener_fd = start_passive_listener(client_fd);
    pthread_mutex_unlock(&passive_mutex);
    if (listener_fd < 0) {
        fs_send_status(client_fd, "500 Server Error");
        return;
    }
    if (announce_passive_endpoint(client_fd, listener_fd) < 0) {
        close(listener_fd);
        fs_send_status(client_fd, "500 Server Error");
        return;
    }

    const struct timeval accept_timeout = { .tv_sec = 60 };
    setsockopt(listener_fd, SOL_SOCKET, SO_RCVTIMEO, &accept_timeout, sizeof(accept_timeout));
    int data_fd = accept(listener_fd, NULL, NULL);
    int accept_error = errno;
    close(listener_fd);
    if (data_fd < 0) {
        fs_send_status(client_fd, accept_error == EAGAIN || accept_error == EWOULDBLOCK
            ? "406 Transfer Timeout" : "402 Transfer Interrupted");
        return;
    }

    const struct timeval send_timeout = { .tv_sec = 60 };
    if (setsockopt(data_fd, SOL_SOCKET, SO_SNDTIMEO,
                   &send_timeout, sizeof(send_timeout)) < 0) {
        close(data_fd);
        fs_send_status(client_fd, "500 Server Error");
        return;
    }
    int response_length = snprintf(response, sizeof(response),
                                   "260 Transfer Ready\r\n\r\n"
                                   "261 Transfer Started %zu\r\n\r\n", filesize);
    int sent = response_length < 0 || (size_t)response_length >= sizeof(response)
        ? -1 : send_all(client_fd, response, (size_t)response_length);
    if (!sent) sent = send_file(data_fd, file_path, filesize);
    int err = errno;
    close(data_fd);
    const char *reply;
    if (sent == 0) reply = "253 File Download Successful";
    else if (err == EAGAIN || err == EWOULDBLOCK || err == ETIMEDOUT)
        reply = "406 Transfer Timeout";
    else reply = "402 Transfer Interrupted";
    fs_send_status(client_fd, reply);
}

void handle_delete_file(int client_fd)
{
    char response[BUFFER_SIZE];
    response[0] = '\0';

    strcpy(response, "500 Server Error\r\n\r\n");
    send_all(client_fd, response, strlen(response));
}


