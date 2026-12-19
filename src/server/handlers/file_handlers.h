#ifndef FILE_HANDLERS_H
#define FILE_HANDLERS_H

#include <stddef.h>
#include <libpq-fe.h>

#include "../util/server_utils.h"

void handle_upload_file(
    int client_fd,
    Session **head,
    PGconn *conn,
    long group_id,
    const char *filename,
    long parent_id,
    size_t filesize
);

void handle_download_file(
    int client_fd,
    Session **head,
    PGconn *conn,
    long entry_id
);

void handle_delete_file(int client_fd);

#endif /* FILE_HANDLERS_H */
