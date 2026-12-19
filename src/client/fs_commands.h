#ifndef CLIENT_FS_COMMANDS_H
#define CLIENT_FS_COMMANDS_H

#include <stddef.h>

int fs_build_command(int choice, const char *const args[], char *out, size_t cap);
char *fs_read_response(int fd);
int fs_run_command(int fd, int choice);

#endif
