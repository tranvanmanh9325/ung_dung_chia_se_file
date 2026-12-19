#include "fs_commands.h"

#include <errno.h>
#include <stdlib.h>

long fs_user(Session **head, int fd, pthread_mutex_t *mutex)
{
    Session *s = get_session(head, fd, mutex);
    return s && s->logged_in && s->user_id > 0 ? s->user_id : 0;
}

long fs_read_id(const char *text)
{
    if (*text < '0' || *text > '9') return -1;
    errno = 0;
    char *end;
    long id = strtol(text, &end, 10);
    return errno || *end ? -1 : id;
}

int try_dispatch_fs_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                        const char *command, const char *line)
{
    if (try_dispatch_dir_cmd(fd, head, conn, mutex, command, line)) return 1;
    if (try_dispatch_file_ops_cmd(fd, head, conn, mutex, command, line)) return 1;
    if (try_dispatch_dir_ops_cmd(fd, head, conn, mutex, command, line)) return 1;
    return try_dispatch_member_cmd(fd, head, conn, mutex, command, line);
}
