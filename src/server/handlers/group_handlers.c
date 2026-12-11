#include "client_handler.h"
#include "../util/server_utils.h"
#include "../db/repository/group_repo.h"
#include "../db/repository/request_repo.h"
#include "../db/repository/invite_repo.h"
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
#include <ctype.h>
#include <stdbool.h>

// ================================
// GROUP RELATED HANDLERS
// ================================
void handle_see_all_groups(
    int client_fd,
    Session** head,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    Group* groups = NULL;
    int count = 0;
    int result = get_all_groups_of_user(conn, user_id, &groups, &count);

    if (result < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    strcpy(response, "225 Group Listed\r\n");

    for (int i = 0; i < count; i++) {
        char group_block[512];

        snprintf(
            group_block,
            sizeof(group_block),
            "%ld|%s|%ld|%s\r\n",
            groups[i].id,
            groups[i].name,
            groups[i].owner_id,
            groups[i].created_at
        );

        strcat(response, group_block);
    }

    // Terminate response with 2nd \r\n
    strcat(response, "\r\n");

    free(groups);
}


void handle_create_group(
    int client_fd,
    Session** head,
    PGconn* conn,
    const char* group_name,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    if (group_name == NULL || strlen(group_name) == 0) {
        strcpy(response, "550 Group Name Missing\r\n\r\n");
        return;
    }

    long new_group_id = create_group(conn, group_name, user_id);

    if (new_group_id == -1) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    struct stat st;

    if (stat(FILE_STORAGE_ROOT, &st) < 0) {
        if (errno != ENOENT || mkdir(FILE_STORAGE_ROOT, 0755) < 0) {
            if (delete_group(conn, new_group_id, user_id) < 0) {
                // Rollback failed.
            }

            strcpy(response, "500 Server Error\r\n\r\n");
            return;
        }
    } else if (!S_ISDIR(st.st_mode)) {
        if (delete_group(conn, new_group_id, user_id) < 0) {
            // Rollback failed.
        }

        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    char group_dir[512];

    int path_length = snprintf(
        group_dir,
        sizeof(group_dir),
        "%s/%ld",
        FILE_STORAGE_ROOT,
        new_group_id
    );

    if (path_length < 0 || (size_t)path_length >= sizeof(group_dir)) {
        if (delete_group(conn, new_group_id, user_id) < 0) {
            // Rollback failed.
        }

        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (mkdir(group_dir, 0755) < 0) {
        if (delete_group(conn, new_group_id, user_id) < 0) {
            // Rollback failed.
        }

        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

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
}

void handle_search_group(
    int client_fd,
    Session** head,
    PGconn* conn,
    const char* keyword,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    Group* groups = NULL;
    int count = 0;

    if (search_groups(conn, keyword, &groups, &count) != 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    char* ptr = response;

    ptr += sprintf(ptr, "229 Search Success\r\n");

    for (int i = 0; i < count; i++) {
        ptr += sprintf(
            ptr,
            "%ld|%s|%ld|%s\r\n",
            groups[i].id,
            groups[i].name,
            groups[i].owner_id,
            groups[i].created_at
        );
    }

    sprintf(ptr, "\r\n");

    free(groups);
}


void handle_leave_group(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!group_exists) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        return;
    }

    bool is_member = false;

    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!is_member) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    bool is_owner = false;

    if (check_group_owner(conn, group_id, user_id, &is_owner) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (is_owner) {
        strcpy(response, "520 Cannot Leave Owned Group\r\n\r\n");
        return;
    }

    if (remove_user_from_group(conn, user_id, group_id) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    strcpy(response, "227 Group Left\r\n\r\n");
}


void handle_list_all_members(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!group_exists) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        return;
    }

    bool is_member = false;

    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!is_member) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    User* members = NULL;
    int count = 0;

    if (get_all_group_members(conn, group_id, &members, &count) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Success
    strcpy(response, "230 Member Listed\r\n");

    for (int i = 0; members[i].id != 0; i++) {
        bool is_owner = false;

        if (check_group_owner(conn, group_id, members[i].id, &is_owner) < 0) {
            free(members);
            strcpy(response, "500 Server Error\r\n\r\n");
            return;
        }

        sprintf(
            response + strlen(response),
            "%ld %s %s\r\n",
            members[i].id,
            members[i].name,
            is_owner ? "OWNER" : "MEMBER"
        );
    }

    strcat(response, "\r\n");

    free(members);
}


// ================================
// REQUEST RELATED HANDLERS
// ================================
void handle_create_request(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    // Get the authenticated user's session.
    Session* session = get_session(*head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    // Check whether the group exists.
    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!group_exists) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        return;
    }

    // Check whether the user is already a member.
    bool is_member = false;

    if (check_group_member(conn, group_id, user_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (is_member) {
        strcpy(response, "552 Group Already Joined\r\n\r\n");
        return;
    }

    // Check whether a pending request already exists.
    bool request_exists = false;

    if (check_request_exists(conn, user_id, group_id, &request_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (request_exists) {
        strcpy(response, "553 Group Request Existed\r\n\r\n");
        return;
    }

    // Create the join request.
    long request_id = create_request(conn, user_id, group_id);

    if (request_id < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    strcpy(response, "221 Request Sent\r\n\r\n");
}

void handle_process_request(
    int client_fd,
    Session** head,
    long group_id,
    long requester_id,
    const char* action,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    // Validate the action.
    if (action == NULL ||
        (strcmp(action, "ACCEPT") != 0 &&
         strcmp(action, "REJECT") != 0)) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "451 Session Not Found\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long owner_id = session->user_id;

    // Check whether a group is currently selected.
    if (session->current_group_id <= 0 ||
        session->current_group_id != group_id) {
        strcpy(response, "515 Group Access Denied\r\n\r\n");
        return;
    }

    // Validate the requester ID.
    if (requester_id <= 0) {
        strcpy(response, "517 Group Request Not Found\r\n\r\n");
        return;
    }

    // Check whether the group exists.
    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!group_exists) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        return;
    }

    // Check whether the current user is the group owner.
    bool is_owner = false;

    if (check_group_owner(conn, group_id, owner_id, &is_owner) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!is_owner) {
        strcpy(response, "516 Not Group Owner\r\n\r\n");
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
        return;
    }

    if (result < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    strcpy(response, "223 Request Processed\r\n\r\n");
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
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "451 Session Not Found\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long owner_id = session->user_id;

    // Validate the group ID and invitee ID.
    if (group_id <= 0 || invitee_id <= 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Check whether the group exists.
    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!group_exists) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        return;
    }

    // Check whether the current user is the group owner.
    bool is_owner = false;

    if (check_group_owner(conn, group_id, owner_id, &is_owner) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!is_owner) {
        strcpy(response, "516 Not Group Owner\r\n\r\n");
        return;
    }

    // Prevent the user from inviting themselves.
    if (owner_id == invitee_id) {
        strcpy(response, "522 Cannot Invite Self\r\n\r\n");
        return;
    }

    // Check whether the invitee exists.
    bool user_exists = false;

    if (check_user_exists(conn, invitee_id, &user_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!user_exists) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Check whether the invitee is already a group member.
    bool is_member = false;

    if (check_group_member(conn, group_id, invitee_id, &is_member) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (is_member) {
        strcpy(response, "552 Group Already Joined\r\n\r\n");
        return;
    }

    // Check whether a pending invitation already exists.
    int invite_exists = check_invite_exists(
        conn,
        owner_id,
        group_id,
        invitee_id
    );

    if (invite_exists < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (invite_exists) {
        strcpy(response, "554 Group Invite Existed\r\n\r\n");
        return;
    }

    // Create the invitation.
    long invite_id = create_invite(
        conn,
        owner_id,
        group_id,
        invitee_id
    );

    if (invite_id < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    strcpy(response, "222 Invite Sent\r\n\r\n");
}


void handle_list_invites(
    int client_fd,
    Session** head,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "451 Session Not Found\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    // Retrieve all pending invitations.
    Invite* invites = NULL;
    int count = 0;

    if (get_all_pending_invites(conn, user_id, &invites, &count) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Set the response header.
    strcpy(response, "232 Invite Listed\r\n");

    // Append invitation information.
    size_t offset = strlen(response);

    for (int i = 0; i < count; i++) {
        char line[256];

        sprintf(
            line,
            "%ld|%ld|%ld|%s\r\n",
            invites[i].id,
            invites[i].group_id,
            invites[i].owner_id,
            invites[i].created_at
        );

        strcat(response, line);
    }

    strcat(response, "\r\n");
    free(invites);

    // Terminate the response.
    strcpy(response + offset, "\r\n");

    free(invites);
}


void handle_process_invite(
    int client_fd,
    Session** head,
    long group_id,
    const char* action,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex
) {
    response[0] = '\0';

    // Validate the action.
    if (action == NULL ||
        (strcmp(action, "ACCEPT") != 0 &&
         strcmp(action, "REJECT") != 0)) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    // Get the authenticated user's session.
    Session* session = get_session(head, client_fd, session_mutex);

    if (session == NULL) {
        strcpy(response, "451 Session Not Found\r\n\r\n");
        return;
    }

    if (!session->logged_in) {
        strcpy(response, "515 User Not Authenticated\r\n\r\n");
        return;
    }

    long user_id = session->user_id;

    // Validate the group ID.
    if (group_id <= 0) {
        strcpy(response, "517 Group Invite Not Found\r\n\r\n");
        return;
    }

    // Check whether the group exists.
    bool group_exists = false;

    if (check_group_exists(conn, group_id, &group_exists) < 0) {
        strcpy(response, "500 Server Error\r\n\r\n");
        return;
    }

    if (!group_exists) {
        strcpy(response, "551 Group Not Found\r\n\r\n");
        return;
    }

    // Process the invitation.
    int result = process_invite(
        conn,
        group_id,
        user_id,
        action
    );

    if (result < 0) {
        strcpy(response, "518 Group Invite Not Found\r\n\r\n");
        return;
    }

    strcpy(response, "224 Invite Processed\r\n\r\n");
}
