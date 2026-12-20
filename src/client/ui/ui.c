#include "ui.h"
#include "../../common/response_codes.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ui_read_line(const char *prompt, char *buffer, size_t capacity)
{
    if (prompt == NULL || buffer == NULL || capacity < 2) return -1;
    fputs(prompt, stdout);
    fflush(stdout);
    if (fgets(buffer, (int)capacity, stdin) == NULL) return -1;
    size_t length = strcspn(buffer, "\r\n");
    if (strchr(buffer, '\n') == NULL && !feof(stdin)) {
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) { }
    }
    buffer[length] = '\0';
    return 0;
}

int ui_read_long(const char *prompt, long *value)
{
    if (value == NULL) return -1;
    char input[64];
    if (ui_read_line(prompt, input, sizeof(input)) < 0 || input[0] == '\0') return -1;
    char *end = NULL;
    errno = 0;
    long parsed = strtol(input, &end, 10);
    if (errno != 0 || end == input || *end != '\0') return -1;
    *value = parsed;
    return 0;
}

void ui_print_auth_menu(void)
{
    puts("\n========== Welcome ==========");
    puts("1. Login");
    puts("2. Register");
    puts("0. Quit");
}

void ui_print_main_screen(const User *user, const Group *groups, size_t count)
{
    puts("\n========== Main ==========");
    if (user != NULL) printf("Signed in as %s (ID %ld)\n", user->name, user->id);
    ui_print_groups(groups, count);
    puts("\n1. Choose a group");
    puts("2. Create new group");
    puts("3. Send a join request to a group");
    puts("4. Search groups");
    puts("5. List received invites");
    puts("6. Personal information");
    puts("0. Logout");
}

void ui_print_group_screen(const Group *group, int is_owner)
{
    puts("\n========== Group ==========");
    if (group != NULL) printf("%s (ID %ld)\n", group->name, group->id);
    puts("1. List all members");
    if (is_owner) {
        puts("2. List pending requests");
        puts("3. Send invite to a user");
        puts("4. See storage");
    } else {
        puts("2. See storage");
    }
    puts("0. Back");
}

void ui_print_personal_screen(const User *user)
{
    puts("\n========== Personal Information ==========");
    ui_print_user(user);
    puts("1. Change username");
    puts("2. Change password");
    puts("0. Back");
}

void ui_print_response(int code)
{
    const char *message = "Unknown response";
    if (code == RESPONSE_CONNECTION_SUCCESSFUL) message = "Connection successful";
    else if (code == RESPONSE_USER_DISCONNECTED) message = "Disconnected";
    else if (code == RESPONSE_REGISTER_SUCCESSFUL) message = "Registration successful";
    else if (code == RESPONSE_LOGIN_SUCCESSFUL) message = "Login successful";
    else if (code == RESPONSE_LOGOUT_SUCCESSFUL) message = "Logout successful";
    else if (code == RESPONSE_USER_INFORMATION_RETRIEVED) message = "User information retrieved";
    else if (code == RESPONSE_USERNAME_CHANGED) message = "Username changed";
    else if (code == RESPONSE_PASSWORD_CHANGED) message = "Password changed";
    else if (code == RESPONSE_CREATION_SUCCESSFUL) message = "Group created";
    else if (code == RESPONSE_REQUEST_SENT) message = "Join request sent";
    else if (code == RESPONSE_INVITE_SENT) message = "Invite sent";
    else if (code == RESPONSE_REQUEST_PROCESSED) message = "Request processed";
    else if (code == RESPONSE_INVITE_PROCESSED) message = "Invite processed";
    else if (code == RESPONSE_GROUP_LISTED) message = "Groups listed";
    else if (code == RESPONSE_GROUP_LEFT) message = "Left group";
    else if (code == RESPONSE_MEMBER_REMOVED) message = "Member removed";
    else if (code == RESPONSE_SEARCH_GROUP_SUCCESS) message = "Group search complete";
    else if (code == RESPONSE_MEMBER_LISTED) message = "Members listed";
    else if (code == RESPONSE_REQUEST_LISTED) message = "Pending requests listed";
    else if (code == RESPONSE_INVITE_LISTED) message = "Invites listed";
    else if (code == RESPONSE_DIRECTORY_CREATED) message = "Directory created";
    else if (code == RESPONSE_DIRECTORY_RENAMED) message = "Directory renamed";
    else if (code == RESPONSE_DIRECTORY_DELETED) message = "Directory deleted";
    else if (code == RESPONSE_DIRECTORY_COPIED) message = "Directory copied";
    else if (code == RESPONSE_DIRECTORY_MOVED) message = "Directory moved";
    else if (code == RESPONSE_FILE_RENAMED) message = "File renamed";
    else if (code == RESPONSE_FILE_DELETED) message = "File deleted";
    else if (code == RESPONSE_FILE_COPIED) message = "File copied";
    else if (code == RESPONSE_FILE_MOVED) message = "File moved";
    else if (code == RESPONSE_DIRECTORY_LISTED) message = "Directory listed";
    else if (code == RESPONSE_DIRECTORY_CHANGED) message = "Directory changed";
    else if (code == RESPONSE_CURRENT_DIRECTORY_RETRIEVED) message = "Current directory retrieved";
    else if (code == RESPONSE_FILE_UPLOAD_SUCCESSFUL) message = "Upload successful";
    else if (code == RESPONSE_FILE_DOWNLOAD_SUCCESSFUL) message = "Download successful";
    else if (code == RESPONSE_TRANSFER_READY) message = "Transfer ready";
    else if (code == RESPONSE_TRANSFER_STARTED) message = "Transfer started";
    else if (code == RESPONSE_TRANSFER_COMPLETE) message = "Transfer complete";
    else if (code == RESPONSE_TRANSFER_CANCELLED) message = "Transfer cancelled";
    else if (code == RESPONSE_PASSIVE_DATA_CONNECTION_READY) message = "Passive data connection ready";
    else if (code == RESPONSE_SERVER_ERROR) message = "Server error";
    else if (code == RESPONSE_USER_NOT_AUTHENTICATED) message = "Not authenticated or group access denied";
    else if (code == RESPONSE_USER_EXISTED) message = "Username already exists";
    else if (code == RESPONSE_AUTHENTICATION_FAILED) message = "Authentication failed";
    else if (code == RESPONSE_USERNAME_MISSING) message = "Username missing or invalid";
    else if (code == RESPONSE_PASSWORD_MISSING) message = "Password missing or invalid";
    else if (code == RESPONSE_ALREADY_AUTHENTICATED) message = "Already authenticated";
    else if (code == RESPONSE_USERNAME_ALREADY_TAKEN) message = "Username already taken or owner permission required";
    else if (code == RESPONSE_GROUP_NAME_MISSING) message = "Group name missing";
    else if (code == RESPONSE_GROUP_NOT_FOUND) message = "Group not found";
    else if (code == RESPONSE_GROUP_ALREADY_JOINED) message = "Already a group member";
    else if (code == RESPONSE_GROUP_REQUEST_EXISTED) message = "Join request already exists";
    else if (code == RESPONSE_GROUP_INVITE_EXISTED) message = "Invite already exists";
    else if (code == RESPONSE_GROUP_REQUEST_NOT_FOUND) message = "Join request not found";
    else if (code == RESPONSE_GROUP_INVITE_NOT_FOUND) message = "Invite not found";
    else if (code == RESPONSE_GROUP_MEMBER_NOT_FOUND) message = "Member not found";
    else if (code == RESPONSE_CANNOT_LEAVE_OWNED_GROUP) message = "Group owner cannot leave";
    else if (code == RESPONSE_CANNOT_REMOVE_OWNER) message = "Cannot remove group owner";
    else if (code == RESPONSE_CANNOT_INVITE_SELF) message = "Cannot invite yourself";
    else if (code == RESPONSE_MEMBER_ALREADY_EXISTS) message = "Member already exists";
    else if (code == RESPONSE_CANNOT_REMOVE_SELF) message = "Cannot remove yourself with this action";
    else if (code == RESPONSE_FILE_NOT_FOUND) message = "File not found";
    else if (code == RESPONSE_DIRECTORY_NOT_FOUND) message = "Directory not found";
    else if (code == RESPONSE_FILE_ALREADY_EXISTS) message = "File already exists";
    else if (code == RESPONSE_DIRECTORY_ALREADY_EXISTS) message = "Directory already exists";
    else if (code == RESPONSE_INVALID_FILE_NAME) message = "Invalid file name";
    else if (code == RESPONSE_INVALID_DIRECTORY_NAME) message = "Invalid directory name";
    else if (code == RESPONSE_DIRECTORY_NOT_EMPTY) message = "Directory is not empty";
    else if (code == RESPONSE_INVALID_DESTINATION) message = "Invalid destination";
    else if (code == RESPONSE_FILE_ACCESS_DENIED || code == RESPONSE_DIRECTORY_ACCESS_DENIED)
        message = "Access denied";
    else if (code == RESPONSE_FILE_NOT_GROUP_OWNER) message = "Not group owner";
    else if (code == RESPONSE_FILE_SIZE_INVALID) message = "Invalid file size";
    else if (code == RESPONSE_INVALID_FILE_TYPE) message = "Invalid file type";
    else if (code == RESPONSE_CONNECTION_INTERRUPTED) message = "Connection interrupted";
    else if (code == RESPONSE_CONNECTION_TIMEOUT) message = "Connection timed out";
    else if (code == RESPONSE_TRANSFER_INTERRUPTED) message = "Transfer interrupted";
    else if (code == RESPONSE_STORAGE_TEMPORARILY_UNAVAILABLE) message = "Storage temporarily unavailable";
    else if (code == RESPONSE_SERVER_TEMPORARILY_UNAVAILABLE) message = "Server temporarily unavailable";
    else if (code == RESPONSE_CONNECTION_LIMIT_REACHED) message = "Connection limit reached";
    else if (code == RESPONSE_TRANSFER_TIMEOUT) message = "Transfer timed out";
    else if (code == RESPONSE_INSUFFICIENT_STORAGE) message = "Insufficient storage";
    else if (code == RESPONSE_TRANSFER_SIZE_MISMATCH) message = "Transfer size mismatch";
    else if (code == RESPONSE_TRANSFER_PERMISSION_DENIED) message = "Transfer permission denied";
    else if (code == RESPONSE_SESSION_EXPIRED) message = "Session expired";
    else if (code == RESPONSE_SESSION_INVALID) message = "Session invalid";
    else if (code == RESPONSE_SESSION_NOT_FOUND) message = "Session not found";

    printf("[%d] %s\n", code, message);
}

void ui_print_user(const User *user)
{
    if (user != NULL) printf("ID: %ld\nName: %s\n", user->id, user->name);
}

void ui_print_groups(const Group *groups, size_t count)
{
    puts("Groups:");
    if (count == 0) { puts("  (none)"); return; }
    for (size_t i = 0; i < count; ++i)
        printf("  ID %ld | %s | owner %ld | created %s\n",
               groups[i].id, groups[i].name, groups[i].owner_id, groups[i].created_at);
}

void ui_print_members(const User *members, size_t count)
{
    if (count == 0) { puts("No members."); return; }
    for (size_t i = 0; i < count; ++i)
        printf("  ID %ld | %s | %s\n", members[i].id, members[i].name, members[i].role);
}

void ui_print_requests(const Request *requests, size_t count)
{
    if (count == 0) { puts("No pending requests."); return; }
    for (size_t i = 0; i < count; ++i)
        printf("  Request %ld | user %ld | group %ld | %s | %s\n",
               requests[i].id, requests[i].requester_id, requests[i].group_id,
               requests[i].status, requests[i].created_at);
}

void ui_print_invites(const Invite *invites, size_t count)
{
    if (count == 0) { puts("No invites."); return; }
    for (size_t i = 0; i < count; ++i)
        printf("  Invite %ld | group %ld | owner %ld | %s\n",
               invites[i].id, invites[i].group_id, invites[i].owner_id, invites[i].created_at);
}

void ui_print_requests_screen(long group_id, const Request *requests, size_t count)
{
    printf("\n========== Pending Requests: Group %ld ==========\n", group_id);
    ui_print_requests(requests, count);
    puts("1. Accept a pending request");
    puts("2. Refuse a pending request");
    puts("0. Back");
}

void ui_print_invites_screen(const Invite *invites, size_t count)
{
    puts("\n========== Received Invites ==========");
    ui_print_invites(invites, count);
    puts("1. Accept an invite");
    puts("2. Refuse an invite");
    puts("0. Back");
}

void ui_print_storage(const char *directory_path, const Entry *entries, size_t count)
{
    printf("\n========== Storage: %s =========\n",
           directory_path == NULL ? "root/" : directory_path);
    if (count == 0) puts("  (empty)");
    for (size_t i = 0; i < count; ++i) {
        const char *suffix = strcmp(entries[i].type, "DIRECTORY") == 0 ? "/" : "";
        if (strcmp(entries[i].type, "FILE") == 0)
            printf("  ID %ld | %s%s | %zu bytes\n",
                   entries[i].id, entries[i].name, suffix, entries[i].size);
        else
            printf("  ID %ld | %s%s\n", entries[i].id, entries[i].name, suffix);
    }
    puts("\nActions (use the database item ID shown above):");
    puts(" 1 Open directory   2 Parent directory   3 Upload file");
    puts(" 4 Download file    5 Rename file        6 Delete file");
    puts(" 7 Copy file        8 Move file          9 Create directory");
    puts("10 Rename directory 11 Delete directory 12 Copy directory");
    puts("13 Move directory   0 Back to group");
}
