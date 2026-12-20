#ifndef CLIENT_MEMBER_HANDLERS_H
#define CLIENT_MEMBER_HANDLERS_H

#include <stddef.h>
#include "../util/models.h"

/* Return the protocol response code, or -1 on I/O/parse failure. */
int handle_list_all_members(int server_fd, long group_id, User **members, size_t *count);
int handle_remove_member(int server_fd, long group_id, long user_id);

#endif
