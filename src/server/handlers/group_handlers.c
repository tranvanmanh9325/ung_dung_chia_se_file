#include "client_handler.h"
#include "../util/server_utils.h"
#include "../db/repository/group_repo.h"
#include "../db/repository/models.h"
#include "../../common/constants.h"
#include <stdlib.h>
#include <string.h>
#include <libpq-fe.h>
#include <pthread.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>

void handle_see_all_groups(
    int client_fd,
    Session** head,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex,
    pthread_mutex_t* log_mutex
) {
    response[0] = '\0';

    // Get user session
    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        log_write("ERROR", "Session Not Found (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        log_write("ERROR", "User not authenticated (515)", log_mutex);
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    // Get groups
    Group* groups = NULL;
    int count = get_all_groups_of_user(conn, user_id, &groups);

    if (count < 0) {
        log_write("ERROR", "Unknown Server Error (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (count == 0) {
        log_write("SUCCESS", "Group Listed (225)", log_mutex);
        strcpy(response, "225 Group Listed\r\n\r\n");
        free(groups);
        return;
    }

    // Response header
    strcpy(response, "225 Group Listed\r\n");

    // Append group information
    for (int i = 0; i < count; i++) {
        char group_block[512];

        snprintf(
            group_block,
            sizeof(group_block),
            "ID: %ld\n"
            "Name: %s\n"
            "Directory: %s\n"
            "Owner ID: %ld\n"
            "Created At: %s\n"
            "Updated At: %s\n"
            "\r\n",
            groups[i].id,
            groups[i].name,
            groups[i].dir_path,
            groups[i].owner_id,
            groups[i].created_at,
            groups[i].updated_at
        );

        strcat(response, group_block);
    }

    // Final response terminator
    strcat(response, "\r\n");

    free(groups);

    log_write("SUCCESS", "Group Listed (225)", log_mutex);
}


void handle_create_group(
    int client_fd,
    Session** head,
    PGconn *conn,
    const char *group_name,
    char* response,
    pthread_mutex_t* session_mutex,
    pthread_mutex_t* log_mutex
) {
    response[0] = '\0';

    // Get user session
    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        log_write("ERROR", "Session Not Found (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        log_write("ERROR", "User not authenticated (515)", log_mutex);
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    // 2. Validate group name
    if (group_name == NULL || strlen(group_name) == 0) {
        log_write("ERROR", "Group creation failed: missing group name", log_mutex);
        strcpy(response, "550 Group Name Missing\r\n\r\n");
        return;
    }

    // 3. Execute SQL query
    long new_group_id = create_group(conn, group_name, user_id);

    if (new_group_id == -1) {
        log_write("ERROR", "Group Creation Failed (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // 4. Ensure the storage root directory exists
    struct stat st;

    if (stat(FILE_STORAGE_ROOT, &st) < 0) {
        if (errno != ENOENT || mkdir(FILE_STORAGE_ROOT, 0755) < 0) {
            log_write("ERROR", "Failed to create storage root directory", log_mutex);

            // Roll back the database record
            if (delete_group(conn, new_group_id, user_id) < 0) {
                log_write("ERROR", "Failed to roll back group creation", log_mutex);
            }

            strcpy(response, "500 Server Error\r\n\r\n");
            return;
        }
    } else if (!S_ISDIR(st.st_mode)) {
        log_write("ERROR", "Storage root path is not a directory", log_mutex);

        if (delete_group(conn, new_group_id, user_id) < 0) {
            log_write("ERROR", "Failed to roll back group creation", log_mutex);
        }

        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Create the group's directory using its ID
    char group_dir[512];

    int path_length = snprintf(
        group_dir,
        sizeof(group_dir),
        "%s/%ld",
        FILE_STORAGE_ROOT,
        new_group_id
    );

    if (path_length < 0 || (size_t)path_length >= sizeof(group_dir)) {
        log_write("ERROR", "Group directory path is too long", log_mutex);

        if (delete_group(conn, new_group_id, user_id) < 0) {
            log_write("ERROR", "Failed to roll back group creation", log_mutex);
        }

        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (mkdir(group_dir, 0755) < 0) {
        log_write("ERROR", "Failed to create group directory", log_mutex);

        // Roll back the database record
        if (delete_group(conn, new_group_id, user_id) < 0) {
            log_write("ERROR", "Failed to roll back group creation", log_mutex);
        }

        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Build response
    strcpy(response, "220 Creation Successful\r\n");

    char response_body[64];

    snprintf(
        response_body,
        sizeof(response_body),
        "%ld\r\n",
        new_group_id
    );

    strcat(response, response_body);
    strcat(response, "\r\n");

    log_write("SUCCESS", "Group Created Successfully (220)", log_mutex);
}


// Handle case user wants to leave group
void handle_leave_group(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex,
    pthread_mutex_t* log_mutex
) {
    response[0] = '\0';

    // Check user session
    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        log_write("ERROR", "Session Not Found (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        log_write("ERROR", "User not authenticated (515)", log_mutex);
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    // Check whether the group exists
    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        log_write("ERROR", "Failed to check group existence (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!group_exists) {
        log_write("ERROR", "Group Not Found (551)", log_mutex);
        strcpy(response, "551 Group Not Found\r\n\r\n");
        return;
    }

    // Check whether the user is a member
    bool is_member = false;

    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        log_write("ERROR", "Failed to check group membership (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!is_member) {
        log_write("ERROR", "Group Access Denied (515)", log_mutex);
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        return;
    }

    // Check whether the user is the group owner
    bool is_owner = false;

    if (check_group_owner(conn, group_id, user_id, &is_owner) < 0) {
        log_write("ERROR", "Failed to check group ownership (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (is_owner) {
        log_write("ERROR", "Cannot Leave Owned Group (520)", log_mutex);
        strcpy(response, "520 Cannot Leave Owned Group\r\n\r\n");
        return;
    }

    // Remove user from group
    if (remove_user_from_group(conn, user_id, group_id) < 0) {
        log_write("ERROR", "Failed to remove user from group (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    log_write("INFO", "Group Left (227)", log_mutex);
    strcpy(response, "227 Group Left\r\n\r\n");
}



void handle_list_all_members(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex,
    pthread_mutex_t* log_mutex
) {
    response[0] = '\0';

    // Check user session
    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        log_write("ERROR", "Session Not Found (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        log_write("ERROR", "User not authenticated (515)", log_mutex);
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    // Check whether the group exists
    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        log_write("ERROR", "Failed to check group existence (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!group_exists) {
        log_write("ERROR", "Group Not Found (551)", log_mutex);
        strcpy(response, "551 Group Not Found\r\n\r\n");
        return;
    }

    // Check whether the user is a group member
    bool is_member = false;

    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        log_write("ERROR", "Failed to check group membership (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!is_member) {
        log_write("ERROR", "Group Access Denied (515)", log_mutex);
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        return;
    }

    // Retrieve all group members
    User* members = NULL;

    if (get_all_group_members(conn, group_id, &members) < 0) {
        log_write("ERROR", "Failed to retrieve group members (500)", log_mutex);
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Build response header
    strcpy(response, "230 Member Listed\r\n");

    // Append each member to the response
    for (int i = 0; members[i].id != 0; i++) {
        bool is_owner = false;

        if (check_group_owner(conn, group_id, members[i].id, &is_owner) < 0) {
            log_write("ERROR", "Failed to check member ownership (500)", log_mutex);
            free(members);
            strcpy(response, "500 Server Error\r\n\r\n");
            return;
        }

        sprintf(
            response + strlen(response),
            "%ld %s %s\r\n",
            members[i].id,
            members[i].name,
            is_owner ? "TRUE" : "FALSE"
        );
    }

    // End response body
    strcat(response, "\r\n");

    free(members);

    log_write("INFO", "Member Listed (230)", log_mutex);
}


