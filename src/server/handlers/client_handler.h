#ifndef CLIENT_HANDLER_H
#define CLIENT_HANDLER_H

// Authentication
void handle_register(int client_fd);
void handle_login(int client_fd);
void handle_logout(int client_fd);

// Files
void handle_upload_file(int client_fd);
void handle_download_file(int client_fd);
void handle_delete_file(int client_fd);

// Directories
void handle_create_directory(int client_fd);
void handle_see_directory(int client_fd, void* output);
void handle_change_directory(int client_fd);
void handle_rename_directory(int client_fd);
void handle_delete_directory(int client_fd);

// File and directory operations
void handle_copy_directory(int client_fd);
void handle_move_directory(int client_fd);
void handle_rename_file(int client_fd);
void handle_copy_file(int client_fd);
void handle_move_file(int client_fd);


// Overall handle_client for request processing
void* handle_client(void* arg);

#endif
