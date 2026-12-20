#ifndef FILE_HANDLERS_H
#define FILE_HANDLERS_H

#include <stddef.h>
#include "../util/models.h"

/* Each function returns the protocol response code, or -1 on I/O/parse failure. */
int handle_upload_file(int server_fd, long group_id, const char *filename, long parent_id, const char *local_path, size_t filesize);
int handle_download_file(int server_fd, long entry_id, const char *local_path, size_t *filesize);
int handle_rename_file(int server_fd, long file_id, const char *new_name);
int handle_delete_file(int server_fd, long file_id);
int handle_copy_file(int server_fd, long file_id, long destination_directory_id);
int handle_move_file(int server_fd, long file_id, long destination_directory_id);

#endif
