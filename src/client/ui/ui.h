#ifndef CLIENT_UI_H
#define CLIENT_UI_H

#include <stddef.h>
#include "../util/models.h"

int ui_read_line(const char *prompt, char *buffer, size_t capacity);
int ui_read_long(const char *prompt, long *value);
void ui_print_auth_menu(void);
void ui_print_main_screen(const User *user, const Group *groups, size_t count);
void ui_print_group_screen(const Group *group, int is_owner);
void ui_print_personal_screen(const User *user);
void ui_print_storage(const char *directory_path, const Entry *entries, size_t count);
void ui_print_response(int code);
void ui_print_user(const User *user);
void ui_print_groups(const Group *groups, size_t count);
void ui_print_members(const User *members, size_t count);
void ui_print_requests(const Request *requests, size_t count);
void ui_print_invites(const Invite *invites, size_t count);
void ui_print_requests_screen(long group_id, const Request *requests, size_t count);
void ui_print_invites_screen(const Invite *invites, size_t count);

#endif
