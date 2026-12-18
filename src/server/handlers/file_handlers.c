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
#include <unistd.h>

static bool valid_filename(const char* filename)
{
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

    char expected_parent[MAX_PATH_LENGTH];
    int parent_result = get_directory_entry_info(conn, group_id, parent_id,
                                                 expected_parent, sizeof(expected_parent));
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

    char parent_id_text[32];
    const char* parent_id_param = NULL;

    if (parent_id > 0) {
        snprintf(parent_id_text, sizeof(parent_id_text), "%ld", parent_id);
        parent_id_param = parent_id_text;
    }

    bool duplicate = false;
    check_duplicate_entry(conn, group_id, parent_id_param,
                          filename, "FILE", &duplicate);

    if (duplicate) {
        strcpy(response, "527 File Already Exists\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    char storage_path[MAX_PATH_LENGTH + MAX_ENTRY_NAME_LENGTH + 4];
    int path_length = snprintf(storage_path, sizeof(storage_path), "./%s/%s",
                               expected_parent, filename);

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

    FILE* reserved_file = fopen(storage_path, "wbx");

    if (reserved_file == NULL) {
        strcpy(response, errno == EEXIST
            ? "527 File Already Exists\r\n\r\n"
            : "404 Storage Temporarily Unavailable\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (fclose(reserved_file) != 0) {
        unlink(storage_path);
        strcpy(response, "404 Storage Temporarily Unavailable\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "260 Transfer Ready\r\n\r\n");
    send_all(client_fd, response, strlen(response));

    strcpy(response, "261 Transfer Started\r\n\r\n");
    send_all(client_fd, response, strlen(response));

    if (recv_file(client_fd, storage_path, filesize) < 0) {
        unlink(storage_path);
        strcpy(response, "402 Transfer Interrupted\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Entry* entry = NULL;
    insert_entry(conn, filename, "FILE", parent_id_param, session_data.user_id,
                 group_id, &entry);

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

    Session session_data = *session;

    if (entry_id <= 0) {
        strcpy(response, "525 File Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long group_id = 0;
    char file_path[MAX_PATH_LENGTH];
    int file_result = get_file_entry_info(conn, entry_id, &group_id,
                                          file_path, sizeof(file_path));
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

    struct stat file_stat;

    if (stat(file_path, &file_stat) < 0 || !S_ISREG(file_stat.st_mode)) {
        strcpy(response, "525 File Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (file_stat.st_size < 0 || (uintmax_t)file_stat.st_size > (uintmax_t)SIZE_MAX) {
        strcpy(response, "525 File Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "260 Transfer Ready\r\n\r\n");
    send_all(client_fd, response, strlen(response));

    strcpy(response, "261 Transfer Started\r\n\r\n");
    send_all(client_fd, response, strlen(response));

    if (send_file(client_fd, file_path, (size_t)file_stat.st_size) < 0) {
        strcpy(response, "402 Transfer Interrupted\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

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
