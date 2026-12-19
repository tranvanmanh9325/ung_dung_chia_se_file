#ifndef CLIENT_HANDLER_H
#define CLIENT_HANDLER_H

#include "../../common/protocol.h"
#include "../util/router.h"
#include "../util/session.h"

/* Auth & Session & PASV */
int handle_register(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_login(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_logout(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_whoami(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_change_password(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_quit(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_pasv(ServerContext *ctx, Session *s, const proto_command_t *cmd);

/* Group & Member Management */
int handle_group_create(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_group_list(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_group_info(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_group_select(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_member_list(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_group_join(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_request_list(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_request_process(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_invite(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_invite_list(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_invite_process(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_group_leave(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_group_remove(ServerContext *ctx, Session *s, const proto_command_t *cmd);

/* Directory Management */
int handle_pwd(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_cwd(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_list(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_mkdir(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_rename_dir(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_rmdir(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_copy_dir(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_move_dir(ServerContext *ctx, Session *s, const proto_command_t *cmd);

/* File Management & Large File Transfer */
int handle_upload(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_download(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_rename_file(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_delete_file(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_copy_file(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_move_file(ServerContext *ctx, Session *s, const proto_command_t *cmd);

#endif /* CLIENT_HANDLER_H */
