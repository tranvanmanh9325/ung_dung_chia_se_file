#include "file_handlers.h"
#include "../util/server_utils.h"
#include "../db/database.h"
#include "../db/repository/entry_repo.h"
#include "../db/repository/group_repo.h"
#include "../main.h"
#include "../../common/constants.h"
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <arpa/inet.h>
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


// File name cannot contain '.', '..', '\r', '\n', '\', '/', '\\'
static bool valid_filename(const char* filename) {
    if (filename == NULL || filename[0] == '\0' ||
        strcmp(filename, ".") == 0 || strcmp(filename, "..") == 0 ||
        strlen(filename) > MAX_ENTRY_NAME_LENGTH) {
        return false;
    }

    return strpbrk(filename, "/\\\r\n") == NULL;
}


void handle_upload_file(
    int client_fd,
    Session** head,
    PGconn* conn,
    long group_id,
    const char* filename,
    long parent_id,
    size_t filesize
) {
    char response[BUFFER_SIZE];
    response[0] = '\0';

    // Reject invalid server state and unauthenticated requests.
    if (head == NULL || conn == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Session* session = get_session(head, client_fd, &session_mutex);

    // Require an authenticated session before accessing group storage.
    if (session == NULL || !session->logged_in || session->user_id <= 0) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Session session_data = *session;
    int data_listener = -1;

    // Validate the destination and confirm the user can upload to it.
    if (!valid_filename(filename) || filesize > (size_t)LLONG_MAX) {
        strcpy(response, "536 File Size Invalid\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (group_id <= 0 || parent_id < 0) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Confirm the target group exists and the user belongs to it.
    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!group_exists) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    bool is_member = false;

    if (check_group_member(conn, group_id, session_data.user_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!is_member) {
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Resolve the destination directory and verify it belongs to the group
    char expected_parent[MAX_PATH_LENGTH];

    int parent_result = get_directory_entry_info(
        conn, group_id, parent_id,
        expected_parent, sizeof(expected_parent)
    );

    if (parent_result < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (parent_result > 0) {
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Convert the root directory marker (0) to a NULL database parent ID.
    char parent_id_text[32];
    const char* parent_id_param = NULL;

    if (parent_id > 0) {
        snprintf(parent_id_text, sizeof(parent_id_text), "%ld", parent_id);
        parent_id_param = parent_id_text;
    }

    // Refuse a file name already used in this directory.
    bool duplicate = false;

    check_duplicate_entry(conn, group_id, parent_id_param, filename, "FILE", &duplicate);

    if (duplicate) {
        strcpy(response, "527 File Already Exists\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Build and validate the on-disk destination path.
    char storage_path[MAX_PATH_LENGTH + MAX_ENTRY_NAME_LENGTH + 4];

    int path_length = snprintf(
        storage_path, sizeof(storage_path),
        "./%s/%s", expected_parent, filename
    );

    if (path_length < 0 || (size_t)path_length >= sizeof(storage_path)) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    struct stat parent_stat;

    if (stat(expected_parent, &parent_stat) < 0 || !S_ISDIR(parent_stat.st_mode)) {
        strcpy(response, "404 Storage Temporarily Unavailable\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Create an empty file
    FILE* reserved_file = fopen(storage_path, "wbx");

    if (reserved_file == NULL) {
        strcpy(response, errno == EEXIST ? "527 File Already Exists\r\n\r\n" : "404 Storage Temporarily Unavailable\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (fclose(reserved_file) != 0) {
        unlink(storage_path);
        strcpy(response, "404 Storage Temporarily Unavailable\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Advertise a temporary data endpoint and receive the file bytes there.
    data_listener = start_passive_listener(client_fd);
    if (data_listener < 0 || announce_passive_endpoint(client_fd, data_listener) < 0) {
        if (data_listener >= 0) close(data_listener);
        unlink(storage_path);
        send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
        return;
    }
    int data_fd = accept_passive_connection(data_listener);
    if (data_fd < 0) {
        unlink(storage_path);
        send_all(client_fd, "402 Transfer Interrupted\r\n\r\n", strlen("402 Transfer Interrupted\r\n\r\n"));
        return;
    }

    // Tell the client the data socket is connected and the server can receive.
    strcpy(response, "260 Transfer Ready\r\n\r\n");
    send_all(client_fd, response, strlen(response));

    // Send the expected byte count before receiving the file in chunks.
    snprintf(response, sizeof(response), "261 Transfer Started %zu\r\n\r\n", filesize);
    send_all(client_fd, response, strlen(response));

    if (recv_file(data_fd, storage_path, filesize) < 0) {
        // Remove the incomplete file if the data connection fails.
        close(data_fd);
        unlink(storage_path);
        strcpy(response, "402 Transfer Interrupted\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    close(data_fd);

    // Add file metadata only after the full file has arrived.
    Entry* entry = NULL;

    insert_entry(
        conn, filename, "FILE", parent_id_param,
        session_data.user_id, group_id, &entry
    );

    if (entry == NULL) {
        unlink(storage_path);
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    free(entry);

    strcpy(response, "252 File Upload Successful\r\n\r\n");
    send_all(client_fd, response, strlen(response));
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
    int data_listener = -1;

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

    if (stat(file_path, &file_stat) < 0 || !S_ISREG(file_stat.st_mode)) {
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

    size_t filesize = (size_t)file_stat.st_size;

    // Notify the client that the server is ready.
    data_listener = start_passive_listener(client_fd);
    if (data_listener < 0 ||announce_passive_endpoint(client_fd, data_listener) < 0) {
        if (data_listener >= 0) close(data_listener);
        send_all(client_fd, "500 Server Error\r\n\r\n", strlen("500 Server Error\r\n\r\n"));
        return;
    }
    int data_fd = accept_passive_connection(data_listener);
    if (data_fd < 0) {
        send_all(client_fd, "402 Transfer Interrupted\r\n\r\n", strlen("402 Transfer Interrupted\r\n\r\n"));
        return;
    }

    strcpy(response, "260 Transfer Ready\r\n\r\n");
    send_all(client_fd, response, strlen(response));

    // Inform the client of the file size.
    snprintf(
        response,
        sizeof(response),
        "261 Transfer Started %zu\r\n\r\n",
        filesize
    );

    send_all(client_fd, response, strlen(response));

    // Send exactly filesize bytes.
    if (send_file(data_fd, file_path, filesize) < 0) {
        close(data_fd);
        strcpy(response, "402 Transfer Interrupted\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }
    close(data_fd);

    // Confirm successful download.
    strcpy(response, "253 File Download Successful\r\n\r\n");
    send_all(client_fd, response, strlen(response));
}

void handle_delete_file(int client_fd)
{
    char response[BUFFER_SIZE];
    response[0] = '\0';

    strcpy(response, "500 Server Error\r\n\r\n");
    send_all(client_fd, response, strlen(response));
}


