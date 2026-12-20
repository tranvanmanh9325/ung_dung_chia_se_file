#include "handlers/auth_handlers.h"
#include "handlers/group_handlers.h"
#include "handlers/member_handlers.h"
#include "handlers/dir_handlers.h"
#include "handlers/file_handlers.h"
#include "ui/ui.h"
#include "../common/response_codes.h"
#include "../common/constants.h"

#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define SERVER_IP "127.0.0.1"
#define SERVER_PORT 8001
#define MAX_DIR_DEPTH 128

static int choose_number(const char *prompt, long *value)
{
    if (ui_read_long(prompt, value) < 0) {
        puts("Please enter a number.");
        return -1;
    }
    return 0;
}

static const Group *find_group(const Group *groups, size_t count, long id)
{
    for (size_t i = 0; i < count; ++i)
        if (groups[i].id == id) return &groups[i];
    return NULL;
}

static const Entry *find_entry(const Entry *entries, size_t count, long id)
{
    for (size_t i = 0; i < count; ++i)
        if (entries[i].id == id) return &entries[i];
    return NULL;
}

static int read_name(const char *prompt, char *name, size_t capacity)
{
    if (ui_read_line(prompt, name, capacity) < 0 || name[0] == '\0') {
        puts("A value is required.");
        return -1;
    }
    if (strpbrk(name, " \t|\r\n") != NULL) {
        puts("This protocol field cannot contain spaces or '|'.");
        return -1;
    }
    return 0;
}

static void run_storage(int server_fd, const Group *group)
{
    long directory_id = 0;
    long directory_stack[MAX_DIR_DEPTH];
    char directory_names[MAX_DIR_DEPTH][MAX_ENTRY_NAME_LENGTH + 1];
    char directory_path[1024] = "root/";
    size_t depth = 0;

    while (1) {
        Entry *entries = NULL;
        size_t count = 0;
        int code = handle_list_directory(server_fd, group->id, directory_id, &entries, &count);
        ui_print_response(code);
        if (code != RESPONSE_DIRECTORY_LISTED) {
            free(entries);
            return;
        }
        ui_print_storage(directory_path, entries, count);

        long action;
        if (choose_number("Storage action: ", &action) < 0) {
            free(entries);
            continue;
        }
        if (action == 0) { free(entries); return; }
        if (action == 2) {
            if (depth > 0) {
                depth -= 1;
                directory_id = directory_stack[depth];

                snprintf(directory_path, sizeof(directory_path), "root/");
                for (size_t i = 0; i < depth; ++i) {
                    size_t used = strlen(directory_path);
                    int path_length = snprintf(directory_path + used,
                                               sizeof(directory_path) - used,
                                               "%s/", directory_names[i]);
                    if (path_length < 0 ||
                        (size_t)path_length >= sizeof(directory_path) - used) {
                        directory_path[0] = '\0';
                        break;
                    }
                }
            } else {
                puts("Already at the group root.");
            }
            free(entries);
            continue;
        }

        long item_id = 0;
        long destination_id = 0;
        char name[256];
        char path[1024];
        int changed_structure = 0;
        switch (action) {
        case 1: {
            if (choose_number("Directory database ID: ", &item_id) < 0) break;
            const Entry *entry = find_entry(entries, count, item_id);
            if (entry == NULL || strcmp(entry->type, "DIRECTORY") != 0) {
                puts("Choose a directory ID shown in this listing.");
                break;
            }
            if (depth >= MAX_DIR_DEPTH) {
                puts("Directory nesting is too deep.");
                break;
            }

            size_t path_used = strlen(directory_path);
            int path_length = snprintf(directory_path + path_used,
                                       sizeof(directory_path) - path_used,
                                       "%s/", entry->name);
            if (path_length < 0 ||
                (size_t)path_length >= sizeof(directory_path) - path_used) {
                puts("Directory path is too long to display.");
                break;
            }

            directory_stack[depth++] = directory_id;
            snprintf(directory_names[depth - 1], sizeof(directory_names[depth - 1]),
                     "%s", entry->name);
            directory_id = item_id;
            break;
        }
        case 3: {
            if (ui_read_line("Local file path: ", path, sizeof(path)) < 0 || path[0] == '\0') break;
            struct stat file_info;
            if (stat(path, &file_info) < 0 || !S_ISREG(file_info.st_mode) || file_info.st_size < 0) {
                perror("Cannot read regular file");
                break;
            }
            const char *filename = strrchr(path, '/');
            const char *backslash = strrchr(path, '\\');
            if (backslash != NULL && (filename == NULL || backslash > filename)) filename = backslash;
            filename = filename == NULL ? path : filename + 1;
            if (filename[0] == '\0' || strpbrk(filename, " \t|\r\n") != NULL) {
                puts("The filename must be one protocol token.");
                break;
            }
            code = handle_upload_file(server_fd, group->id, filename, directory_id,
                                      path, (size_t)file_info.st_size);
            ui_print_response(code);
            changed_structure = code == RESPONSE_FILE_UPLOAD_SUCCESSFUL;
            break;
        }
        case 4: {
            if (choose_number("File database ID: ", &item_id) < 0) break;
            const Entry *entry = find_entry(entries, count, item_id);
            if (entry == NULL || strcmp(entry->type, "FILE") != 0) {
                puts("Choose a file ID shown in this listing.");
                break;
            }
            if (ui_read_line("Save to local path: ", path, sizeof(path)) < 0 || path[0] == '\0') break;
            size_t filesize = 0;
            code = handle_download_file(server_fd, item_id, path, &filesize);
            ui_print_response(code);
            if (code == RESPONSE_FILE_DOWNLOAD_SUCCESSFUL)
                printf("Saved %zu bytes to %s\n", filesize, path);
            break;
        }
        case 5:
        case 6:
        case 7:
        case 8: {
            if (choose_number("File database ID: ", &item_id) < 0) break;
            const Entry *entry = find_entry(entries, count, item_id);
            if (entry == NULL || strcmp(entry->type, "FILE") != 0) {
                puts("Choose a file ID shown in this listing.");
                break;
            }
            if (action == 5) {
                if (read_name("New filename: ", name, sizeof(name)) < 0) break;
                code = handle_rename_file(server_fd, item_id, name);
                changed_structure = code == RESPONSE_FILE_RENAMED;
            } else if (action == 6) {
                code = handle_delete_file(server_fd, item_id);
                changed_structure = code == RESPONSE_FILE_DELETED;
            } else {
                if (choose_number("Destination directory ID (0 for root): ", &destination_id) < 0 || destination_id < 0) break;
                code = action == 7 ? handle_copy_file(server_fd, item_id, destination_id)
                                   : handle_move_file(server_fd, item_id, destination_id);
                changed_structure = (action == 7 && code == RESPONSE_FILE_COPIED) ||
                                    (action == 8 && code == RESPONSE_FILE_MOVED);
            }
            ui_print_response(code);
            break;
        }
        case 9: {
            if (read_name("Directory name: ", name, sizeof(name)) < 0) break;
            long new_directory_id = 0;
            code = handle_make_directory(server_fd, group->id, directory_id, name, &new_directory_id);
            ui_print_response(code);
            if (code == RESPONSE_DIRECTORY_CREATED) printf("Created directory ID %ld\n", new_directory_id);
            changed_structure = code == RESPONSE_DIRECTORY_CREATED;
            break;
        }
        case 10:
        case 11:
        case 12:
        case 13: {
            if (choose_number("Directory database ID: ", &item_id) < 0) break;
            const Entry *entry = find_entry(entries, count, item_id);
            if (entry == NULL || strcmp(entry->type, "DIRECTORY") != 0) {
                puts("Choose a directory ID shown in this listing.");
                break;
            }
            if (action == 10) {
                if (read_name("New directory name: ", name, sizeof(name)) < 0) break;
                code = handle_rename_directory(server_fd, item_id, name);
                changed_structure = code == RESPONSE_DIRECTORY_RENAMED;
            } else if (action == 11) {
                code = handle_delete_directory(server_fd, item_id);
                changed_structure = code == RESPONSE_DIRECTORY_DELETED;
            } else {
                if (choose_number("Destination directory ID (0 for root): ", &destination_id) < 0 || destination_id < 0) break;
                code = action == 12 ? handle_copy_directory(server_fd, item_id, destination_id)
                                    : handle_move_directory(server_fd, item_id, destination_id);
                changed_structure = (action == 12 && code == RESPONSE_DIRECTORY_COPIED) ||
                                    (action == 13 && code == RESPONSE_DIRECTORY_MOVED);
            }
            ui_print_response(code);
            break;
        }
        default:
            puts("Choose an action from the menu.");
            break;
        }
        free(entries);
        if (changed_structure) continue;
    }
}

static int run_personal_screen(int server_fd, User *user)
{
    for (;;) {
        ui_print_personal_screen(user);
        long choice;
        if (choose_number("Personal action: ", &choice) < 0) continue;
        if (choice == 0) return 0;
        if (choice == 1) {
            char new_name[65];
            if (read_name("New username: ", new_name, sizeof(new_name)) < 0) continue;
            char updated[65];
            int code = handle_change_username(server_fd, new_name, updated, sizeof(updated));
            ui_print_response(code);
            if (code == RESPONSE_USERNAME_CHANGED) snprintf(user->name, sizeof(user->name), "%s", updated);
        } else if (choice == 2) {
            char old_password[MAX_PASSWORD_LENGTH + 1];
            char new_password[MAX_PASSWORD_LENGTH + 1];
            if (ui_read_line("Current password: ", old_password, sizeof(old_password)) < 0 ||
                ui_read_line("New password: ", new_password, sizeof(new_password)) < 0) continue;
            int code = handle_change_password(server_fd, old_password, new_password);
            old_password[0] = '\0';
            new_password[0] = '\0';
            ui_print_response(code);
        } else {
            puts("Choose 0, 1, or 2.");
        }
    }
}

static void run_requests_screen(int server_fd, long group_id);

static void run_group_screen(int server_fd, User *user, const Group *group)
{
    int is_owner = group->owner_id == user->id;
    for (;;) {
        ui_print_group_screen(group, is_owner);
        long choice;
        if (choose_number("Group action: ", &choice) < 0) continue;
        if (choice == 0) return;
        if (choice == 1) {
            User *members = NULL;
            size_t count = 0;
            int code = handle_list_all_members(server_fd, group->id, &members, &count);
            ui_print_response(code);
            if (code == RESPONSE_MEMBER_LISTED) ui_print_members(members, count);
            free(members);
        } else if (is_owner && choice == 2) {
            run_requests_screen(server_fd, group->id);
        } else if (is_owner && choice == 3) {
            long invitee_id;
            if (choose_number("User ID to invite: ", &invitee_id) == 0) {
                int code = handle_create_invite(server_fd, group->id, invitee_id);
                ui_print_response(code);
            }
        } else if ((!is_owner && choice == 2) || (is_owner && choice == 4)) {
            run_storage(server_fd, group);
        } else {
            puts("Choose an action shown for this group.");
        }
    }
}

static void run_requests_screen(int server_fd, long group_id)
{
    for (;;) {
        Request *requests = NULL;
        size_t count = 0;
        int list_code = handle_list_requests(server_fd, group_id, &requests, &count);
        ui_print_response(list_code);
        ui_print_requests_screen(group_id, requests, count);

        long choice;
        if (choose_number("Request action: ", &choice) < 0) { free(requests); continue; }
        if (choice == 0) { free(requests); return; }
        if (choice == 1 || choice == 2) {
            if (list_code != RESPONSE_REQUEST_LISTED) {
                puts("Pending requests are unavailable for this group.");
            } else {
                long requester_id;
                if (choose_number("Requester user ID: ", &requester_id) == 0) {
                    int code = handle_process_request(server_fd, group_id, requester_id,
                                                      choice == 1 ? "ACCEPT" : "REJECT");
                    ui_print_response(code);
                }
            }
        } else {
            puts("Choose an action from the requests screen.");
        }
        free(requests);
    }
}

static void run_invites_screen(int server_fd)
{
    for (;;) {
        Invite *invites = NULL;
        size_t count = 0;
        int list_code = handle_list_invites(server_fd, &invites, &count);
        ui_print_response(list_code);
        ui_print_invites_screen(invites, count);

        long choice;
        if (choose_number("Invite action: ", &choice) < 0) { free(invites); continue; }
        if (choice == 0) { free(invites); return; }
        if (choice == 1 || choice == 2) {
            long group_id;
            if (choose_number("Invite group ID: ", &group_id) == 0) {
                int code = handle_process_invite(server_fd, group_id,
                                                 choice == 1 ? "ACCEPT" : "REJECT");
                ui_print_response(code);
            }
        } else {
            puts("Choose an action from the invites screen.");
        }
        free(invites);
    }
}

int main(void)
{
    struct sockaddr_in server_address = {0};
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) { perror("socket"); return EXIT_FAILURE; }

    server_address.sin_family = AF_INET;
    server_address.sin_port = htons(SERVER_PORT);
    if (inet_pton(AF_INET, SERVER_IP, &server_address.sin_addr) != 1 ||
        connect(server_fd, (struct sockaddr *)&server_address, sizeof(server_address)) < 0) {
        perror("connect");
        close(server_fd);
        return EXIT_FAILURE;
    }
    ui_print_response(RESPONSE_CONNECTION_SUCCESSFUL);

    User user = {0};
    int logged_in = 0;
    while (!logged_in) {
        ui_print_auth_menu();
        long choice;
        if (choose_number("Account choice: ", &choice) < 0) continue;
        if (choice == 0) {
            int code = handle_quit(server_fd);
            ui_print_response(code);
            close(server_fd);
            return EXIT_SUCCESS;
        }
        char username[65];
        char password[MAX_PASSWORD_LENGTH + 1];
        if (choice != 1 && choice != 2) { puts("Choose 0, 1, or 2."); continue; }
        if (read_name("Username: ", username, sizeof(username)) < 0 ||
            ui_read_line("Password: ", password, sizeof(password)) < 0) continue;
        int code = choice == 1 ? handle_login(server_fd, username, password)
                               : handle_register(server_fd, username, password);
        password[0] = '\0';
        ui_print_response(code);
        if (choice == 1 && code == RESPONSE_LOGIN_SUCCESSFUL) {
            code = handle_whoami(server_fd, &user);
            ui_print_response(code);
            if (code == RESPONSE_USER_INFORMATION_RETRIEVED) logged_in = 1;
        }
    }

    int keep_running = 1;
    while (keep_running) {
        Group *groups = NULL;
        size_t group_count = 0;
        int list_code = handle_see_all_groups(server_fd, &groups, &group_count);
        if (list_code != RESPONSE_GROUP_LISTED) {
            ui_print_response(list_code);
            free(groups);
            break;
        }
        ui_print_main_screen(&user, groups, group_count);

        long choice;
        if (choose_number("Main action: ", &choice) < 0) { free(groups); continue; }
        if (choice == 0) {
            int code = handle_logout(server_fd);
            ui_print_response(code);
            if (code != RESPONSE_LOGOUT_SUCCESSFUL) {
                code = handle_quit(server_fd);
                ui_print_response(code);
            }
            free(groups);
            keep_running = 0;
        } else if (choice == 1) {
            long group_id;
            if (choose_number("Group database ID: ", &group_id) == 0) {
                const Group *group = find_group(groups, group_count, group_id);
                if (group == NULL) puts("That group ID is not in your group list.");
                else {
                    Group selected = *group;
                    run_group_screen(server_fd, &user, &selected);
                }
            }
        } else if (choice == 2) {
            char group_name[MAX_GROUP_NAME_LENGTH + 1];
            if (read_name("New group name: ", group_name, sizeof(group_name)) == 0) {
                long new_group_id = 0;
                int code = handle_create_group(server_fd, group_name, &new_group_id);
                ui_print_response(code);
                if (code == RESPONSE_CREATION_SUCCESSFUL)
                    printf("Created group ID %ld\n", new_group_id);
            }
        } else if (choice == 3) {
            long group_id;
            if (choose_number("Group ID to request to join: ", &group_id) == 0) {
                int code = handle_create_request(server_fd, group_id);
                ui_print_response(code);
            }
        } else if (choice == 4) {
            char keyword[65];
            if (read_name("Search keyword: ", keyword, sizeof(keyword)) == 0) {
                Group *matches = NULL;
                size_t match_count = 0;
                int code = handle_search_group(server_fd, keyword, &matches, &match_count);
                ui_print_response(code);
                if (code == RESPONSE_SEARCH_GROUP_SUCCESS) ui_print_groups(matches, match_count);
                free(matches);
            }
        } else if (choice == 5) {
            run_invites_screen(server_fd);
        } else if (choice == 6) {
            int code = handle_whoami(server_fd, &user);
            ui_print_response(code);
            if (code == RESPONSE_USER_INFORMATION_RETRIEVED) run_personal_screen(server_fd, &user);
        } else {
            puts("Choose an action from the main screen.");
        }
        free(groups);
    }

    close(server_fd);
    return EXIT_SUCCESS;
}
