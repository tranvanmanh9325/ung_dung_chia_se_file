#include "client_handler.h"
#include <stdlib.h>
#include "../db/repository/group_repo.h"
#include "../db/repository/models.h"
#include <libpq-fe.h>
#include <string.h>
#include "../util/server_utils.h"
#include "../../common/constants.h"

void handle_see_all_groups(int client_fd, PGconn* conn, void* response) {

    // Find the client's session
    Session* session = get_session(client_fd);

    if (session == NULL) {
        log_write("ERROR", "Session not found for client_fd");
        send_all(client_fd, "500 Server Error\r\n", 18);
        return;
    }

    // Check authentication
    if (!session->logged_in) {
        log_write("WARNING", "Unauthenticated group list request");
        send_all(client_fd, "515 User Not Authenticated\r\n", 28);
        return;
    }

    // Validate parameters
    if (conn == NULL || response == NULL) {
        log_write("ERROR", "Invalid parameter in handle_see_all_groups");
        send_all(client_fd, "500 Server Error\r\n", 18);
        return;
    }

    // Retrieve groups
    Group* groups = NULL;

    int count = get_all_groups_of_user(
        conn,
        session->user_id,
        &groups
    );

    if (count < 0) {
        log_write("ERROR", "Failed to retrieve user groups");
        send_all(client_fd, "500 Server Error\r\n", 18);
        free(groups);
        return;
    }

    // Construct response
    char* buffer = (char*)response;
<<<<<<< HEAD
<<<<<<< HEAD

    buffer += sprintf(buffer, "225 Group Listed\r\n");

    for (int i = 0; i < count; i++) {
        buffer += sprintf(
            buffer,
=======
    size_t capacity = 65536;
    size_t offset = 0;
=======
>>>>>>> 81bc9f8 (Added query for creating new group)

    buffer += sprintf(buffer, "225 Group Listed\r\n");

    for (int i = 0; i < count; i++) {
<<<<<<< HEAD

        written = snprintf(
            buffer + offset,
            capacity - offset,
>>>>>>> cc90612 (Group management initialize codebase)
=======
        buffer += sprintf(
            buffer,
>>>>>>> 81bc9f8 (Added query for creating new group)
            "ID: %ld\r\n"
            "Name: %s\r\n"
            "Dir: %s\r\n"
            "Owner: %ld\r\n"
            "Created: %s\r\n"
            "Updated: %s\r\n"
            "\r\n",
            groups[i].id,
            groups[i].name,
            groups[i].dir_path,
            groups[i].owner_id,
            groups[i].created_at,
            groups[i].updated_at
        );
<<<<<<< HEAD
<<<<<<< HEAD
    }

    if (count == 0) {
        buffer += sprintf(buffer, "\r\n");
    }

    // Send response
    if (!send_all(client_fd, response, (size_t)(buffer - (char*)response))) {
        log_write("ERROR", "Failed to send group list");
    }

    free(groups);
}

void handle_create_group(int client_fd, PGconn *conn, const char *group_name)
{
    // Find the client's session
    Session *session = get_session(client_fd);

    if (session == NULL) {
        send_all(client_fd, "500 Server Error\r\n",
                 sizeof("500 Server Error\r\n") - 1);
        return;
    }

    // Check authentication
    if (!session->logged_in) {
        send_all(client_fd, "515 User Not Authenticated\r\n",
                 sizeof("515 User Not Authenticated\r\n") - 1);
        return;
    }

    // Validate group name
    if (group_name == NULL || group_name[0] == '\0') {
        send_all(client_fd, "550 Group Name Missing\r\n",
                 sizeof("550 Group Name Missing\r\n") - 1);
        return;
    }

    // Reject whitespace-only names
    int has_non_whitespace = 0;

    for (int i = 0; group_name[i] != '\0'; i++) {
        if (!isspace((unsigned char)group_name[i])) {
            has_non_whitespace = 1;
            break;
        }
    }

    if (!has_non_whitespace) {
        send_all(client_fd, "550 Group Name Missing\r\n",
                 sizeof("550 Group Name Missing\r\n") - 1);
        return;
    }

    if (conn == NULL) {
        send_all(client_fd, "500 Server Error\r\n",
                 sizeof("500 Server Error\r\n") - 1);
        return;
    }

    // Create group in database
    long group_id = create_group(conn, group_name, session->user_id);

    if (group_id <= 0) {
        send_all(client_fd, "500 Server Error\r\n",
                 sizeof("500 Server Error\r\n") - 1);
        return;
    }

    // Generate physical directory path
    char physical_path[512];

    snprintf(
        physical_path,
        sizeof(physical_path),
        "%s/%ld",
        SERVER_ROOT_DIR,
        group_id
    );

    // Create physical directory
    if (mkdir(physical_path, 0755) != 0) {
        log_write("ERROR", "Failed to create group directory");

        // Remove the database records if directory creation fails
        delete_group(conn, group_id);

        send_all(client_fd, "500 Server Error\r\n",
                 sizeof("500 Server Error\r\n") - 1);
        return;
    }

    // Send success response
    send_all(client_fd, "220 Creation Successful\r\n",
             sizeof("220 Creation Successful\r\n") - 1);
=======

        if (written < 0 || (size_t)written >= capacity - offset) {
            log_write("ERROR", "Group response buffer overflow");
            free(groups);
            return;
        }

        offset += (size_t)written;
=======
>>>>>>> 81bc9f8 (Added query for creating new group)
    }

    if (count == 0) {
        buffer += sprintf(buffer, "\r\n");
    }

    // Send response
    if (!send_all(client_fd, response, (size_t)(buffer - (char*)response))) {
        log_write("ERROR", "Failed to send group list");
    }

    free(groups);
<<<<<<< HEAD
>>>>>>> cc90612 (Group management initialize codebase)
=======
}

void handle_create_group(int client_fd, PGconn* conn, void* output) {

    // Find the client's session
    Session* session = get_session(client_fd);

    
>>>>>>> 81bc9f8 (Added query for creating new group)
}