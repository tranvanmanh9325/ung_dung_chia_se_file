#ifndef CLIENT_HANDLER_H
#define CLIENT_HANDLER_H

void handle_register(int server_fd, const char *username, const char *password);
void handle_login(int server_fd, const char *username, const char *password);
void handle_logout(int server_fd);

void handle_see_all_groups(int server_fd, void *output);
void handle_create_group(int server_fd);
void handle_leave_group(int server_fd);

void handle_accept_join_group(int server_fd);
void handle_request_join_group(int server_fd);
void handle_deny_join_group(int server_fd);

void handle_upload_file(int server_fd);
void handle_create_directory(int server_fd);
void handle_see_directory(int server_fd, void *output);
void handle_change_directory(int server_fd);
void handle_download_file(int server_fd);
void handle_delete_file(int server_fd);

void handle_rename_directory(int server_fd);
void handle_delete_directory(int server_fd);
void handle_copy_directory(int server_fd);
void handle_move_directory(int server_fd);

void handle_rename_file(int server_fd);
void handle_copy_file(int server_fd);
void handle_move_file(int server_fd);

#endif