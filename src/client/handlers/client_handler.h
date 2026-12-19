#ifndef CLIENT_HANDLER_H
#define CLIENT_HANDLER_H

#include "../util/client_utils.h"

/* Auth handlers (return 1 if connection should close, 0 to continue) */
int client_handle_register(ClientSession *sess);
int client_handle_login(ClientSession *sess);
int client_handle_logout(ClientSession *sess);
int client_handle_whoami(ClientSession *sess);
int client_handle_change_password(ClientSession *sess);
int client_handle_quit(ClientSession *sess);

/* Group handlers */
int client_handle_group_create(ClientSession *sess);
int client_handle_group_list(ClientSession *sess, bool all_groups);
int client_handle_group_select(ClientSession *sess);
int client_handle_group_info(ClientSession *sess);
int client_handle_member_list(ClientSession *sess);
int client_handle_group_join(ClientSession *sess);
int client_handle_request_list(ClientSession *sess);
int client_handle_request_process(ClientSession *sess);
int client_handle_invite(ClientSession *sess);
int client_handle_invite_list(ClientSession *sess);
int client_handle_invite_process(ClientSession *sess);
int client_handle_group_leave(ClientSession *sess);
int client_handle_group_remove(ClientSession *sess);

/* Directory handlers */
int client_handle_pwd(ClientSession *sess);
int client_handle_cwd(ClientSession *sess);
int client_handle_list(ClientSession *sess, const char *opt_dir_id);
int client_handle_mkdir(ClientSession *sess);
int client_handle_rename_dir(ClientSession *sess);
int client_handle_rmdir(ClientSession *sess);
int client_handle_copy_dir(ClientSession *sess);
int client_handle_move_dir(ClientSession *sess);

/* File handlers */
int client_handle_upload(ClientSession *sess, const char *opt_local_path, const char *opt_remote_name);
int client_handle_download(ClientSession *sess, const char *opt_file_id, const char *opt_local_path);
int client_handle_rename_file(ClientSession *sess);
int client_handle_delete_file(ClientSession *sess);
int client_handle_copy_file(ClientSession *sess);
int client_handle_move_file(ClientSession *sess);

#endif /* CLIENT_HANDLER_H */
