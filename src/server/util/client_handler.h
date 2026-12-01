#ifndef CLIENT_HANDLER_H
#define CLIENT_HANDLET_H

void handle_register(int client_fd);
void handle_login(int client_fd);
void handle_logout(int client_fd);

void handle_create_group(int client_fd);
void handle_leave_group(int client_fd);

void handle_accept_join_group(int client_fd);
void handle_request_join_group(int client_fd);
void handle_deny_join_group(int client_fd);

void handle_upload_file(int client_fd);
void handle_create_directory(int client_fd);
void handle_download_file(int client_fd);
void handle_delete_file(int client_fd);

#endif