#include "client_handler.h"
#include <stdlib.h>
#include "../db/repository/group_repo.h"
#include "../db/repository/models.h"
#include <libpq-fe.h>
#include <string.h>
#include "../util/server_utils.h"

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

    buffer += sprintf(buffer, "225 Group Listed\r\n");

    for (int i = 0; i < count; i++) {
        buffer += sprintf(
            buffer,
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

void handle_create_group(int client_fd, PGconn* conn, void* output) {

    // Find the client's session
    Session* session = get_session(client_fd);

    
}