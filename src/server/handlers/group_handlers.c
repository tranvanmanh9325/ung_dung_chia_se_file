#include "group_handlers.h"
#include "../util/server_utils.h"
#include "../db/repository/group_repo.h"
#include "../db/repository/request_repo.h"
#include "../db/repository/invite_repo.h"
#include "../db/repository/user_repo.h"
#include "../db/repository/models.h"
#include "../../common/constants.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <libpq-fe.h>
#include <pthread.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <stdbool.h>
#include <unistd.h>

// ================================
// GROUP RELATED HANDLERS
// ================================
void handle_see_all_groups(
    int client_fd,
    Session** head,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        printf("[SERVER] Session is null.\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long user_id = session->user_id;

    Group* groups = NULL;
    int count = 0;
    int result = get_all_groups_of_user(conn, user_id, &groups, &count);

    if (result < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        printf("[SERVER] DB function get_all_groups_of_user() failed.\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "225 Group Listed\r\n");
    size_t used = strlen(response);

    for (int i = 0; i < count; i++) {
        int written = snprintf(
            response + used,
            sizeof(response) - used,
            "%ld|%s|%ld|%s\r\n",
            groups[i].id,
            groups[i].name,
            groups[i].owner_id,
            groups[i].created_at
        );
        if (written < 0 || (size_t)written >= sizeof(response) - used) {
            free(groups);
            strcpy(response, "500 Server Error\r\n\r\n");
            send_all(client_fd, response, strlen(response));
            return;
        }
        used += (size_t)written;
    }

    int written = snprintf(response + used, sizeof(response) - used, "\r\n");
    if (written < 0 || (size_t)written >= sizeof(response) - used) {
        free(groups);
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    free(groups);

    send_all(client_fd, response, strlen(response));
}


void handle_create_group(
    int client_fd,
    Session** head,
    PGconn* conn,
    const char* group_name,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        printf("[SERVER] Get session returned null.\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        printf("[SERVER] User cannot perform this function without being logged in.\n");
        return;
    }

    long user_id = session->user_id;

    if (group_name == NULL || strlen(group_name) == 0) {
        strcpy(response, "550 Group Name Missing\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long new_group_id = create_group(conn, group_name, user_id);

    if (new_group_id == -1) {
        printf("[SERVER] DB function create_group() failed.\n");
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Create root/ if it does not exist.
    struct stat st;

    if (stat(FILE_STORAGE_ROOT, &st) < 0) {
        // If the mkdir fails, rollback
        if (mkdir(FILE_STORAGE_ROOT, 0755) < 0 && errno != EEXIST) {
            delete_group(conn, new_group_id, user_id);

            strcpy(response, "500 Server Error\r\n\r\n");
            send_all(client_fd, response, strlen(response));
            return;
        }
    }

    // Create root/<group_id>/.
    char group_dir[512];

    snprintf(
        group_dir,
        sizeof(group_dir),
        "%s/%ld",
        FILE_STORAGE_ROOT,
        new_group_id
    );

    if (mkdir(group_dir, 0755) < 0) {
        delete_group(conn, new_group_id, user_id);

        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Group created successfully.
    snprintf(
        response,
        sizeof(response),
        "220 Creation Successful\r\n%ld\r\n\r\n",
        new_group_id
    );

    send_all(client_fd, response, strlen(response));
}

void handle_search_group(
    int client_fd,
    Session** head,
    PGconn* conn,
    const char* keyword,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    Group* groups = NULL;
    int count = 0;

    if (search_groups(conn, keyword, &groups, &count) != 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "229 Search Success\r\n");
    size_t used = strlen(response);

    for (int i = 0; i < count; i++) {
        int written = snprintf(
            response + used,
            sizeof(response) - used,
            "%ld|%s|%ld|%s\r\n",
            groups[i].id,
            groups[i].name,
            groups[i].owner_id,
            groups[i].created_at
        );
        if (written < 0 || (size_t)written >= sizeof(response) - used) {
            free(groups);
            strcpy(response, "500 Server Error\r\n\r\n");
            send_all(client_fd, response, strlen(response));
            return;
        }
        used += (size_t)written;
    }

    int written = snprintf(response + used, sizeof(response) - used, "\r\n");
    if (written < 0 || (size_t)written >= sizeof(response) - used) {
        free(groups);
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    free(groups);

    send_all(client_fd, response, strlen(response));
}


void handle_leave_group(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long user_id = session->user_id;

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

    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!is_member) {
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    bool is_owner = false;

    if (check_group_owner(conn, group_id, user_id, &is_owner) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (is_owner) {
        strcpy(response, "520 Cannot Leave Owned Group\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (remove_user_from_group(conn, user_id, group_id) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "227 Group Left\r\n\r\n");

    send_all(client_fd, response, strlen(response));
}


void handle_list_all_members(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long user_id = session->user_id;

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

    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!is_member) {
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    User* members = NULL;
    int count = 0;

    if (get_all_group_members(conn, group_id, &members, &count) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Success
    strcpy(response, "230 Member Listed\r\n");

    for (int i = 0; i < count; i++) {
        bool is_owner = false;

        if (check_group_owner(conn, group_id, members[i].id, &is_owner) < 0) {
            free(members);
            strcpy(response, "500 Server Error\r\n\r\n");
            send_all(client_fd, response, strlen(response));
            return;
        }

        size_t used = strlen(response);
        int written = snprintf(
            response + used,
            sizeof(response) - used,
            "%ld|%s|%s\r\n",
            members[i].id,
            members[i].name,
            is_owner ? "OWNER" : "MEMBER"
        );
        if (written < 0 || (size_t)written >= sizeof(response) - used) {
            free(members);
            strcpy(response, "500 Server Error\r\n\r\n");
            send_all(client_fd, response, strlen(response));
            return;
        }
    }

    size_t used = strlen(response);
    int written = snprintf(response + used, sizeof(response) - used, "\r\n");
    if (written < 0 || (size_t)written >= sizeof(response) - used) {
        free(members);
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    free(members);

    send_all(client_fd, response, strlen(response));
}


// ================================
// REQUEST RELATED HANDLERS
// ================================
void handle_create_request(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long user_id = session->user_id;

    // Check whether the group exists.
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

    // Check whether the user is already a member.
    bool is_member = false;

    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (is_member) {
        strcpy(response, "552 Group Already Joined\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Check whether a pending request already exists.
    bool request_exists = false;

    if (check_request_exists(conn, user_id, group_id, &request_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (request_exists) {
        strcpy(response, "553 Group Request Existed\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Create the join request.
    long request_id = create_request(conn, user_id, group_id);

    if (request_id == 0) {
        strcpy(response, "553 Group Request Existed\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (request_id < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "221 Request Sent\r\n\r\n");

    send_all(client_fd, response, strlen(response));
}

void handle_list_requests(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long user_id = session->user_id;

    // Check whether the group exists.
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

    // Check whether the user is the group owner.
    bool is_owner = false;

    if (check_group_owner(conn, group_id, user_id, &is_owner) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!is_owner) {
        strcpy(response, "516 Permission Denied\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Retrieve all pending requests.
    Request* requests = NULL;

    int count = get_all_pending_requests(conn, group_id, &requests);

    if (count < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Send the response header.
    strcpy(response, "222 Request List Successful\r\n");
    send_all(client_fd, response, strlen(response));

    // Send each request.
    for (int i = 0; i < count; i++) {
        snprintf(
            response,
            sizeof(response),
            "%ld|%ld|%ld|%s|%s\r\n",
            requests[i].id,
            requests[i].requester_id,
            requests[i].group_id,
            requests[i].status,
            requests[i].created_at
        );

        send_all(client_fd, response, strlen(response));
    }

    // End the response.
    strcpy(response, "\r\n");
    send_all(client_fd, response, strlen(response));

    free(requests);
}

void handle_process_request(
    int client_fd,
    Session** head,
    long group_id,
    long requester_id,
    const char* action,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    // Validate the action.
    if (action == NULL ||
        (strcmp(action, "ACCEPT") != 0 &&
         strcmp(action, "REJECT") != 0)) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "451 Session Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long owner_id = session->user_id;

    // Validate the requester ID.
    if (requester_id <= 0) {
        strcpy(response, "517 Group Request Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Check whether the group exists.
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

    // Check whether the current user is the group owner.
    bool is_owner = false;

    if (check_group_owner(conn, group_id, owner_id, &is_owner) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!is_owner) {
        strcpy(response, "516 Not Group Owner\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Process the request using the group ID and requester ID.
    int result = process_request(
        conn,
        group_id,
        requester_id,
        action
    );

    if (result == 1) {
        strcpy(response, "517 Group Request Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (result < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "223 Request Processed\r\n\r\n");

    send_all(client_fd, response, strlen(response));
}

// ================================
// INVITE RELATED HANDLERS
// ================================
void handle_create_invite(
    int client_fd,
    Session** head,
    long group_id,
    long invitee_id,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "451 Session Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long owner_id = session->user_id;

    // Validate the group ID and invitee ID.
    if (group_id <= 0 || invitee_id <= 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Check whether the group exists.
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

    // Check whether the current user is the group owner.
    bool is_owner = false;

    if (check_group_owner(conn, group_id, owner_id, &is_owner) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!is_owner) {
        strcpy(response, "516 Not Group Owner\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Prevent the user from inviting themselves.
    if (owner_id == invitee_id) {
        strcpy(response, "522 Cannot Invite Self\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Check whether the invitee exists.
    bool user_exists = false;

    if (check_user_exists(conn, invitee_id, &user_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!user_exists) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Check whether the invitee is already a group member.
    bool is_member = false;

    if (check_group_member(conn, group_id, invitee_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (is_member) {
        strcpy(response, "552 Group Already Joined\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Check whether a pending invitation already exists.
    int invite_exists = check_invite_exists(
        conn,
        group_id,
        invitee_id
    );

    if (invite_exists < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (invite_exists) {
        strcpy(response, "554 Group Invite Existed\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Create the invitation.
    long invite_id = create_invite(
        conn,
        owner_id,
        group_id,
        invitee_id
    );

    if (invite_id == 0) {
        strcpy(response, "554 Group Invite Existed\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (invite_id < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "222 Invite Sent\r\n\r\n");

    send_all(client_fd, response, strlen(response));
}


void handle_list_invites(
    int client_fd,
    Session** head,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "451 Session Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long user_id = session->user_id;

    // Retrieve all pending invitations.
    Invite* invites = NULL;
    int count = 0;

    if (get_all_pending_invites(conn, user_id, &invites, &count) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Set the response header.
    strcpy(response, "232 Invite Listed\r\n");

    // Append invitation information.
    size_t used = strlen(response);
    for (int i = 0; i < count; i++) {
        int written = snprintf(
            response + used,
            sizeof(response) - used,
            "%ld|%ld|%ld|%s\r\n",
            invites[i].id,
            invites[i].group_id,
            invites[i].owner_id,
            invites[i].created_at
        );
        if (written < 0 || (size_t)written >= sizeof(response) - used) {
            free(invites);
            strcpy(response, "500 Server Error\r\n\r\n");
            send_all(client_fd, response, strlen(response));
            return;
        }
        used += (size_t)written;
    }

    int written = snprintf(response + used, sizeof(response) - used, "\r\n");
    if (written < 0 || (size_t)written >= sizeof(response) - used) {
        free(invites);
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }
    free(invites);

    send_all(client_fd, response, strlen(response));
}


void handle_process_invite(
    int client_fd,
    Session** head,
    long group_id,
    const char* action,
    PGconn* conn,
    pthread_mutex_t* session_mutex
) {
    char response[BUFFER_SIZE];

    response[0] = '\0';

    // Validate the action.
    if (action == NULL ||
        (strcmp(action, "ACCEPT") != 0 &&
         strcmp(action, "REJECT") != 0)) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "451 Session Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    long user_id = session->user_id;

    // Validate the group ID.
    if (group_id <= 0) {
        strcpy(response, "517 Group Invite Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    // Check whether the group exists.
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

    // Process the invitation.
    int result = process_invite(
        conn,
        group_id,
        user_id,
        action
    );

    if (result == 1) {
        strcpy(response, "518 Group Invite Not Found\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    if (result < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        send_all(client_fd, response, strlen(response));
        return;
    }

    strcpy(response, "224 Invite Processed\r\n\r\n");

    send_all(client_fd, response, strlen(response));
}
