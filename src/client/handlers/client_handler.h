#ifndef CLIENT_HANDLER_H
#define CLIENT_HANDLER_H

/* Authentication */
void handle_register(void);
void handle_login(void);
void handle_logout(void);

/* Group management */
void handle_see_all_groups(void);
void handle_create_group(void);
void handle_leave_group(void);

/* Group join requests */
void handle_accept_join_group(void);
void handle_request_join_group(void);
void handle_deny_join_group(void);

/* File and directory management */
void handle_upload_file(void);
void handle_create_directory(void);
void handle_see_directory(void);
void handle_change_directory(void);
void handle_download_file(void);
void handle_delete_file(void);

/* Directory operations */
void handle_rename_directory(void);
void handle_delete_directory(void);
void handle_copy_directory(void);
void handle_move_directory(void);

/* File operations */
void handle_rename_file(void);
void handle_delete_file(void);
void handle_copy_file(void);
void handle_move_file(void);

#endif