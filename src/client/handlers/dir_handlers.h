#ifndef DIR_HANDLERS_H
#define DIR_HANDLERS_H

#include <stddef.h>
#include "../util/models.h"

/* Each function returns the protocol response code, or -1 on I/O/parse failure. */
int handle_list_directory(int server_fd, long group_id, long dir_id, Entry **entries, size_t *count);
int handle_make_directory(int server_fd, long group_id, long parent_id, const char *name, long *directory_id);
int handle_rename_directory(int server_fd, long directory_id, const char *new_name);
int handle_delete_directory(int server_fd, long directory_id);
int handle_copy_directory(int server_fd, long directory_id, long new_parent_id);
int handle_move_directory(int server_fd, long directory_id, long new_parent_id);

#endif
