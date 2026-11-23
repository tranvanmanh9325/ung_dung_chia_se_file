#ifndef FILESHARE_AUTH_HANDLER_H
#define FILESHARE_AUTH_HANDLER_H

#include "../../common/protocol.h"
#include "../router.h"
#include "../session.h"

int handle_register(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_login(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_logout(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_whoami(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_change_password(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_quit(ServerContext *ctx, Session *s, const proto_command_t *cmd);
int handle_pasv(ServerContext *ctx, Session *s, const proto_command_t *cmd);

#endif /* FILESHARE_AUTH_HANDLER_H */
