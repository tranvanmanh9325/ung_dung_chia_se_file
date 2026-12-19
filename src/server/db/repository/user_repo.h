#ifndef USER_REPO_H
#define USER_REPO_H

#include <stdbool.h>
#include "models.h"
#include <libpq-fe.h>

int user_repo_init(void);

int check_username_exist(PGconn *conn, const char *name, bool *res);
int register_account(PGconn *conn, const char *name, const char *password_plain, User *user);
int check_credentials(PGconn *conn, const char *name, const char *password_plain, bool *check, User *out_user);
int get_user_by_id(PGconn *conn, long user_id, User *out_user, bool *found);
int update_username(PGconn *conn, long user_id, const char *new_username, bool *updated);
int change_password(PGconn *conn, long user_id, const char *new_password_plain);
int check_user_exists(PGconn* conn, long user_id, bool *res);

#endif /* USER_REPO_H */
