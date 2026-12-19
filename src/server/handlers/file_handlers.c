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
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static int announce_passive_endpoint(int client_fd, int listener_fd) {
    struct sockaddr_in control_address = {0};
    struct sockaddr_in data_address = {0};
    socklen_t address_length = sizeof(control_address);

    if (getsockname(client_fd, (struct sockaddr *)&control_address,
                    &address_length) < 0) {
        return -1;
    }

    address_length = sizeof(data_address);
    if (getsockname(listener_fd, (struct sockaddr *)&data_address,
                    &address_length) < 0) {
        return -1;
    }

    unsigned int ip = ntohl(control_address.sin_addr.s_addr);
    unsigned int port = ntohs(data_address.sin_port);
    char response[128];
    int response_length = snprintf(
        response,
        sizeof(response),
        "264 Passive Data Connection Ready\r\n%u|%u|%u|%u|%u|%u\r\n\r\n",
        (ip >> 24) & 255,
        (ip >> 16) & 255,
        (ip >> 8) & 255,
        ip & 255,
        port / 256,
        port % 256
    );

    if (response_length < 0 || (size_t)response_length >= sizeof(response)) {
        return -1;
    }

    return send_all(client_fd, response, (size_t)response_length);
}


static int set_transfer_timeout(int fd, int option)
{
    const struct timeval timeout = { .tv_sec = 60 };
    return setsockopt(fd, SOL_SOCKET, option, &timeout, sizeof(timeout));
}

static bool transfer_timeout(int err)
{
    return err == EAGAIN || err == EWOULDBLOCK || err == ETIMEDOUT;
}

static const char *open_passive_data(int control, int option, int *data)
{
    int listener = start_passive_listener(control);
    if (listener < 0) return "500 Server Error";
    if (announce_passive_endpoint(control, listener) < 0) {
        close(listener);
        return "500 Server Error";
    }
    int fd = accept_passive_connection(listener);
    if (fd < 0) return transfer_timeout(errno) ? "406 Transfer Timeout" : "402 Transfer Interrupted";
    if (set_transfer_timeout(fd, option) < 0) {
        close(fd);
        return "500 Server Error";
    }
    *data = fd;
    return NULL;
}

static int transfer_ready(int control, size_t size)
{
    char reply[64];
    snprintf(reply, sizeof(reply), "261 Transfer Started %zu", size);
    if (fs_send_status(control, "260 Transfer Ready") < 0) return -1;
    return fs_send_status(control, reply);
}

static const char *upload_target(PGconn *conn, long group, long parent_id,
                                  const char *name, char *parent, char *path)
{
    int rc = get_directory_entry_info(conn, group, parent_id, parent, MAX_PATH_LENGTH);
    if (rc < 0) return "500 Server Error";
    if (rc > 0) return "515 Group Access Denied";

    bool taken;
    if (entry_name_taken(conn, group, parent_id, name, &taken) != 0) return "500 Server Error";
    if (taken) return "527 File Already Exists";
    int n = snprintf(path, MAX_PATH_LENGTH, "%s/%s", parent, name);
    if (n < 0 || n >= MAX_PATH_LENGTH || !fs_path_is_safe(parent)) return "500 Server Error";
    struct stat st;
    if (lstat(path, &st) == 0) return "527 File Already Exists";
    if (errno != ENOENT) return "500 Server Error";
    return NULL;
}

static const char *receive_upload(int control, const char *temp, size_t size)
{
    int data;
    const char *reply = open_passive_data(control, SO_RCVTIMEO, &data);
    if (reply) return reply;
    int rc = transfer_ready(control, size);
    if (!rc) rc = recv_file(data, temp, size);
    int err = errno;
    if (rc < 0) shutdown(data, SHUT_RD);
    close(data);
    if (!rc) return NULL;
    if (err == ENOSPC) return "540 Insufficient Storage";
    if (transfer_timeout(err)) return "406 Transfer Timeout";
    return "402 Transfer Interrupted";
}

static const char *prepare_upload(PGconn *conn, long group, long parent_id,
                                  const char *name, size_t size, char *temp, size_t cap)
{
    char parent[MAX_PATH_LENGTH], path[MAX_PATH_LENGTH];
    const char *reply = upload_target(conn, group, parent_id, name, parent, path);
    if (reply) return reply;
    struct statvfs space;
    if (statvfs(parent, &space) < 0 || space.f_frsize == 0)
        return "404 Storage Temporarily Unavailable";
    uintmax_t required = (uintmax_t)size + 16 * 1024 * 1024;
    if (space.f_bavail < required / space.f_frsize + (required % space.f_frsize != 0))
        return "540 Insufficient Storage";
    if (fs_temp_name(group, "upload", temp, cap) < 0)
        return "404 Storage Temporarily Unavailable";
    int fd = open(temp, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0)
        return errno == ENOSPC ? "540 Insufficient Storage" : "404 Storage Temporarily Unavailable";
    if (close(fd) == 0) return NULL;
    int err = errno;
    unlink(temp);
    return err == ENOSPC ? "540 Insufficient Storage" : "404 Storage Temporarily Unavailable";
}

static const char *publish_upload(PGconn *conn, long group, long parent_id, long user,
                                  const char *name, const char *temp)
{
    char parent[MAX_PATH_LENGTH], path[MAX_PATH_LENGTH];
    const char *reply = upload_target(conn, group, parent_id, name, parent, path);
    if (reply) return reply;
    if (fs_rename_new(temp, path) < 0) {
        if (errno == EEXIST) return "527 File Already Exists";
        if (errno == ENOSPC) return "540 Insufficient Storage";
        return "500 Server Error";
    }
    int rc = entry_create(conn, group, parent_id, name, "FILE", user, NULL);
    if (!rc) return NULL;
    /* Chỉ xoá file vừa công bố khi metadata không lưu được. */
    if (unlink(path) < 0) perror("upload rollback");
    return rc == ENTRY_UNIQUE ? "527 File Already Exists" : "500 Server Error";
}

void handle_upload_file(int fd, Session **head, PGconn *conn, long group,
                        const char *name, long parent_id, size_t size)
{
    if (!head || !conn) {
        fs_send_status(fd, "500 Server Error");
        return;
    }
    Session *session = get_session(head, fd, &session_mutex);
    if (!session || !session->logged_in || session->user_id <= 0) {
        fs_send_status(fd, "515 User Not Authenticated");
        return;
    }
    long user = session->user_id;
    if (!fs_user_name(name) || size > (size_t)LLONG_MAX) {
        fs_send_status(fd, "536 File Size Invalid");
        return;
    }
    if (group <= 0 || parent_id < 0) {
        fs_send_status(fd, "551 Group Not Found");
        return;
    }
    bool ok;
    if (check_group_exists(conn, group, &ok) < 0) {
        fs_send_status(fd, "500 Server Error");
        return;
    }
    if (!ok) {
        fs_send_status(fd, "551 Group Not Found");
        return;
    }
    if (check_group_member(conn, group, user, &ok) < 0) {
        fs_send_status(fd, "500 Server Error");
        return;
    }
    if (!ok) {
        fs_send_status(fd, "515 Group Access Denied");
        return;
    }

    char temp[128];
    pthread_mutex_lock(&fs_tree_mutex);
    const char *reply = prepare_upload(conn, group, parent_id, name, size, temp, sizeof(temp));
    pthread_mutex_unlock(&fs_tree_mutex);
    if (reply) {
        fs_send_status(fd, reply);
        return;
    }

    reply = receive_upload(fd, temp, size);
    if (!reply) {
        /* Kiểm tra tên đích và chốt file dưới cùng mutex với RENAME. */
        pthread_mutex_lock(&fs_tree_mutex);
        reply = publish_upload(conn, group, parent_id, user, name, temp);
        pthread_mutex_unlock(&fs_tree_mutex);
    }
    if (reply) {
        if (unlink(temp) < 0 && errno != ENOENT) perror("upload cleanup");
    } else {
        reply = "252 File Upload Successful";
    }
    fs_send_status(fd, reply);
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

    int data;
    const char *reply = open_passive_data(client_fd, SO_SNDTIMEO, &data);
    if (reply) {
        fs_send_status(client_fd, reply);
        return;
    }
    int sent = transfer_ready(client_fd, filesize);
    if (!sent) sent = send_file(data, file_path, filesize);
    int err = errno;
    close(data);
    if (sent == 0) reply = "253 File Download Successful";
    else if (transfer_timeout(err)) reply = "406 Transfer Timeout";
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


