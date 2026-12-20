#ifndef GROUP_HANDLERS_H
#define GROUP_HANDLERS_H

#include <stddef.h>
#include "../util/models.h"

/* Each function returns the protocol response code, or -1 on I/O/parse failure. */
int handle_see_all_groups(int server_fd, Group **groups, size_t *count);
int handle_create_group(int server_fd, const char *group_name, long *group_id);
int handle_search_group(int server_fd, const char *keyword, Group **groups, size_t *count);
int handle_join_group(int server_fd, long group_id);
int handle_leave_group(int server_fd, long group_id);

int handle_create_request(int server_fd, long group_id);
int handle_list_requests(int server_fd, long group_id, Request **requests, size_t *count);
int handle_process_request(int server_fd, long group_id, long requester_id, const char *action);

int handle_create_invite(int server_fd, long group_id, long invitee_id);
int handle_list_invites(int server_fd, Invite **invites, size_t *count);
int handle_process_invite(int server_fd, long group_id, const char *action);

#endif
