#ifndef AUTH_HANDLERS_H
#define AUTH_HANDLERS_H

#include <stddef.h>
#include "../util/models.h"

/* Each function returns the protocol response code, or -1 on I/O/parse failure. */
int handle_register(int server_fd, const char *username, const char *password);
int handle_login(int server_fd, const char *username, const char *password);
int handle_logout(int server_fd);
int handle_whoami(int server_fd, User *user);
int handle_change_username(int server_fd, const char *new_username, char *updated_username, size_t updated_username_size);
int handle_change_password(int server_fd, const char *old_password, const char *new_password);
int handle_quit(int server_fd);

#endif
