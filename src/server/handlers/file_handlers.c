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

#define UPLOAD_LOG(fmt, ...) \
    printf("[UPLOAD] " fmt "\n", ##__VA_ARGS__)

#define DOWNLOAD_LOG(fmt, ...) \
    printf("[DOWNLOAD] " fmt "\n", ##__VA_ARGS__)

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

    printf("[UPLOAD] Handler entered\n");
    fflush(stdout);
    char response[BUFFER_SIZE];
    response[0] = '\0';

    UPLOAD_LOG("========== UPLOAD START ==========");
    UPLOAD_LOG("Client FD: %d", client_fd);
    UPLOAD_LOG("Group ID: %ld", group_id);
    UPLOAD_LOG("Parent ID: %ld", parent_id);
    UPLOAD_LOG("Filename: %s", filename ? filename : "(null)");
    UPLOAD_LOG("File size: %zu bytes", filesize);

    if (head == NULL || conn == NULL) {
        UPLOAD_LOG("ERROR: Invalid session head or database connection");

        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Session* session = get_session(head, client_fd, &session_mutex);

    if (session == NULL || !session->logged_in || session->user_id <= 0) {
        UPLOAD_LOG("ERROR: User not authenticated");

        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Session session_data = *session;

    UPLOAD_LOG("Authenticated user ID: %ld", session_data.user_id);

    if (!valid_filename(filename) || filesize > (size_t)LLONG_MAX) {
        UPLOAD_LOG("ERROR: Invalid filename or file size");

        strcpy(response, "536 File Size Invalid\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (group_id <= 0 || parent_id < 0) {
        UPLOAD_LOG("ERROR: Invalid group ID or parent ID");

        strcpy(response, "551 Group Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    bool group_exists = false;

    UPLOAD_LOG("Checking group existence...");

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        UPLOAD_LOG("ERROR: Database group existence check failed");

        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!group_exists) {
        UPLOAD_LOG("ERROR: Group %ld not found", group_id);

        strcpy(response, "551 Group Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    UPLOAD_LOG("Group exists");

    bool is_member = false;

    UPLOAD_LOG("Checking group membership...");

    if (check_group_member(conn, group_id, session_data.user_id, &is_member) < 0) {
        UPLOAD_LOG("ERROR: Database membership check failed");

        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!is_member) {
        UPLOAD_LOG("ERROR: Group access denied");

        strcpy(response, "515 Group Access Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    UPLOAD_LOG("Group membership confirmed");

    char expected_parent[MAX_PATH_LENGTH];

    UPLOAD_LOG("Retrieving parent directory information...");

    int parent_result = get_directory_entry_info(
        conn, group_id, parent_id,
        expected_parent, sizeof(expected_parent)
    );

    if (parent_result < 0) {
        UPLOAD_LOG("ERROR: Database parent directory lookup failed");

        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (parent_result > 0) {
        UPLOAD_LOG("ERROR: Parent directory access denied");

        strcpy(response, "515 Group Access Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    UPLOAD_LOG("Parent directory: %s", expected_parent);

    char parent_id_text[32];
    const char* parent_id_param = NULL;

    if (parent_id > 0) {
        snprintf(parent_id_text, sizeof(parent_id_text), "%ld", parent_id);
        parent_id_param = parent_id_text;
    }

    bool duplicate = false;

    UPLOAD_LOG("Checking duplicate entry...");

    check_duplicate_entry(
        conn, group_id, parent_id_param,
        filename, "FILE", &duplicate
    );

    if (duplicate) {
        UPLOAD_LOG("ERROR: Duplicate file entry");

        strcpy(response, "527 File Already Exists\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    char storage_path[MAX_PATH_LENGTH + MAX_ENTRY_NAME_LENGTH + 4];

    int path_length = snprintf(
        storage_path, sizeof(storage_path),
        "./%s/%s", expected_parent, filename
    );

    if (path_length < 0 || (size_t)path_length >= sizeof(storage_path)) {
        UPLOAD_LOG("ERROR: Storage path too long");

        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    UPLOAD_LOG("Storage path: %s", storage_path);

    struct stat parent_stat;

    if (stat(expected_parent, &parent_stat) < 0 ||
        !S_ISDIR(parent_stat.st_mode)) {

        UPLOAD_LOG("ERROR: Parent directory unavailable");

        strcpy(response, "404 Storage Temporarily Unavailable\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    UPLOAD_LOG("Reserving file...");

    FILE* reserved_file = fopen(storage_path, "wbx");

    if (reserved_file == NULL) {
        UPLOAD_LOG("ERROR: fopen failed: %s", strerror(errno));

        strcpy(response, errno == EEXIST
            ? "527 File Already Exists\r\n\r\n"
            : "404 Storage Temporarily Unavailable\r\n\r\n");

        send_all(client_fd, response, strlen(response));
        return;
    }

    if (fclose(reserved_file) != 0) {
        UPLOAD_LOG("ERROR: fclose failed");

        unlink(storage_path);

        strcpy(response, "404 Storage Temporarily Unavailable\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    UPLOAD_LOG("File reserved successfully");

    strcpy(response, "260 Transfer Ready\r\n\r\n");
    send_all(client_fd, response, strlen(response));

    UPLOAD_LOG("Sent 260 Transfer Ready");

    snprintf(response, sizeof(response),
         "261 Transfer Started %zu\r\n\r\n", filesize);
    send_all(client_fd, response, strlen(response));

    UPLOAD_LOG("Sent 261 Transfer Started");
    UPLOAD_LOG("Waiting to receive %zu bytes...", filesize);
    printf("[UPLOAD] Receiving %ld bytes\n", filesize);
    fflush(stdout);
    if (recv_file(client_fd, storage_path, filesize) < 0) {
        UPLOAD_LOG("ERROR: File reception failed");

        unlink(storage_path);

        strcpy(response, "402 Transfer Interrupted\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    UPLOAD_LOG("Received %zu bytes successfully", filesize);
    UPLOAD_LOG("Inserting database entry...");

    Entry* entry = NULL;

    insert_entry(
        conn, filename, "FILE", parent_id_param,
        session_data.user_id, group_id, &entry
    );

    if (entry == NULL) {
        UPLOAD_LOG("ERROR: Database entry insertion failed");

        unlink(storage_path);

        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    free(entry);

    UPLOAD_LOG("Database entry inserted successfully");

    strcpy(response, "252 File Upload Successful\r\n\r\n");
    send_all(client_fd, response, strlen(response));

    UPLOAD_LOG("========== UPLOAD SUCCESS ==========");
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

    if (stat(file_path, &file_stat) < 0 ||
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

    // Notify the client that the server is ready.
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
    if (send_file(client_fd, file_path, filesize) < 0) {
        strcpy(response, "402 Transfer Interrupted\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // End of file data.
    send_all(client_fd, "\r\n", 2);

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
