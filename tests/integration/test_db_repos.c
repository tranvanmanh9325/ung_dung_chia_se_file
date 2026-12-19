#include <assert.h>
#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../../src/server/db/database.h"
#include "../../src/server/db/repository/entry_repo.h"
#include "../../src/server/db/repository/group_repo.h"
#include "../../src/server/db/repository/invite_repo.h"
#include "../../src/server/db/repository/request_repo.h"
#include "../../src/server/db/repository/user_repo.h"

static void cleanup_test_user(PGconn *conn, long uid)
{
    if (uid <= 0) {
        return;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%ld", uid);
    const char *params[] = { buf };
    PGresult *res = NULL;
    if (db_execute(conn, "DELETE FROM users WHERE id = $1;", 1, params, &res) == DB_EXECUTE_SUCCESS) {
        PQclear(res);
    }
}

int main(void)
{
    assert(unsetenv("PGHOSTADDR") == 0);
    assert(unsetenv("PGSERVICE") == 0);
    PGconn *conn = PQconnectdb("host=/var/run/postgresql dbname=fileshare_test connect_timeout=3");
    assert(conn != NULL);
    if (PQstatus(conn) != CONNECTION_OK) {
        printf("SKIP: test_db_repos (fileshare_test): %s", PQerrorMessage(conn));
        PQfinish(conn);
        return 0;
    }

    assert(user_repo_init() == 0);

    long pid = (long)getpid();
    char u1_name[64], u2_name[64], u3_name[64];
    snprintf(u1_name, sizeof(u1_name), "it_owner_%ld", pid);
    snprintf(u2_name, sizeof(u2_name), "it_req_%ld", pid);
    snprintf(u3_name, sizeof(u3_name), "it_inv_%ld", pid);

    /* 1. user_repo: check exist, register (libsodium), credentials, get_by_id, update_password */
    bool exists = true;
    assert(check_username_exist(conn, u1_name, &exists) == 0 && !exists);

    User u1, u2, u3;
    assert(register_account(conn, u1_name, "secret123", &u1) == 0 && u1.id > 0);
    assert(register_account(conn, u2_name, "secret123", &u2) == 0 && u2.id > 0);
    assert(register_account(conn, u3_name, "secret123", &u3) == 0 && u3.id > 0);
    assert(check_username_exist(conn, u1_name, &exists) == 0 && exists);

    bool ok = true;
    User auth_u;
    assert(check_credentials(conn, u1_name, "wrongpass", &ok, &auth_u) == 0 && !ok);
    assert(check_credentials(conn, u1_name, "secret123", &ok, &auth_u) == 0 && ok);
    assert(auth_u.id == u1.id && auth_u.last_login_at[0] != '\0');

    User fetched;
    bool found = false;
    assert(get_user_by_id(conn, u1.id, &fetched, &found) == 0 && found && strcmp(fetched.name, u1_name) == 0);

    bool matched = true;
    assert(update_user_password(conn, u1.id, "wrongold", "newpass123", &matched) == 0 && !matched);
    assert(update_user_password(conn, u1.id, "secret123", "newpass123", &matched) == 0 && matched);
    assert(check_credentials(conn, u1_name, "newpass123", &ok, &auth_u) == 0 && ok);

    /* 2. group_repo: create_group (transaction), get, check, list */
    long gid = create_group(conn, "IT_Group", u1.id);
    assert(gid > 0);

    Group g;
    assert(get_group_by_id(conn, gid, &g, &found) == 0 && found);
    assert(g.id == gid && g.owner_id == u1.id && strncmp(g.dir_path, "root/", 5) == 0);

    bool is_mem = false, is_own = false;
    assert(check_group_exists(conn, gid, &exists) == 0 && exists);
    assert(check_group_member(conn, gid, u1.id, &is_mem) == 0 && is_mem);
    assert(check_group_owner(conn, gid, u1.id, &is_own) == 0 && is_own);
    assert(check_group_member(conn, gid, u2.id, &is_mem) == 0 && !is_mem);

    /* 3. request_repo: create, list, REJECTED -> re-create -> ACCEPTED */
    long req_id = 0;
    assert(create_join_request(conn, gid, u2.id, "xin vao", &req_id) == 0 && req_id > 0);
    assert(check_pending_request_exists(conn, gid, u2.id, &exists) == 0 && exists);

    Request *reqs = NULL;
    int req_count = 0;
    assert(list_pending_requests(conn, gid, &reqs, &req_count) == 0 && req_count == 1);
    assert(reqs[0].requester_id == u2.id && strcmp(reqs[0].requester_name, u2_name) == 0);
    free(reqs);

    assert(process_join_request(conn, gid, u2.id, "REJECTED", &found) == 0 && found);
    assert(check_group_member(conn, gid, u2.id, &is_mem) == 0 && !is_mem);

    assert(create_join_request(conn, gid, u2.id, "xin lai", &req_id) == 0);
    assert(process_join_request(conn, gid, u2.id, "ACCEPTED", &found) == 0 && found);
    assert(check_group_member(conn, gid, u2.id, &is_mem) == 0 && is_mem);
    assert(process_join_request(conn, gid, u2.id, "ACCEPTED", &found) == 0 && !found);

    /* 4. invite_repo: create, list, REJECTED -> re-invite -> ACCEPTED */
    long inv_id = 0;
    assert(create_group_invite(conn, gid, u1.id, u3.id, &inv_id) == 0 && inv_id > 0);
    assert(check_pending_invite_exists(conn, gid, u3.id, &exists) == 0 && exists);

    Invite *invs = NULL;
    int inv_count = 0;
    assert(list_pending_invites(conn, u3.id, &invs, &inv_count) == 0 && inv_count == 1);
    assert(invs[0].group_id == gid && strcmp(invs[0].owner_name, u1_name) == 0);
    free(invs);

    assert(process_group_invite(conn, gid, u3.id, "REJECTED", &found) == 0 && found);
    assert(check_group_member(conn, gid, u3.id, &is_mem) == 0 && !is_mem);

    assert(create_group_invite(conn, gid, u1.id, u3.id, &inv_id) == 0);
    assert(process_group_invite(conn, gid, u3.id, "ACCEPTED", &found) == 0 && found);
    assert(check_group_member(conn, gid, u3.id, &is_mem) == 0 && is_mem);
    assert(process_group_invite(conn, gid, u3.id, "ACCEPTED", &found) == 0 && !found);

    /* list_groups_of_user, list_all_groups, list_group_members, remove_member */
    Group *ugroups = NULL;
    int ug_count = 0;
    assert(list_groups_of_user(conn, u2.id, &ugroups, &ug_count) == 0 && ug_count == 1);
    free(ugroups);
    assert(list_all_groups(conn, &ugroups, &ug_count) == 0 && ug_count >= 1);
    free(ugroups);

    User *members = NULL;
    int mcount = 0;
    assert(list_group_members(conn, gid, &members, &mcount) == 0 && mcount == 3);
    free(members);

    bool removed = false;
    assert(remove_member_from_group(conn, gid, u3.id, &removed) == 0 && removed);
    assert(check_group_member(conn, gid, u3.id, &is_mem) == 0 && !is_mem);

    /* 5. entry_repo: insert, rename+descendants, copy_tree, is_descendant, move+descendants, delete cascade */
    Entry *dir_a = NULL, *dir_b = NULL, *dir_c = NULL, *file_f = NULL;
    insert_entry(conn, "folder_a", "DIRECTORY", NULL, u1.id, gid, &dir_a);
    assert(dir_a != NULL);
    insert_entry(conn, "folder_b", "DIRECTORY", NULL, u1.id, gid, &dir_b);
    assert(dir_b != NULL);
    insert_entry(conn, "folder_c", "DIRECTORY", NULL, u1.id, gid, &dir_c);
    assert(dir_c != NULL);

    char a_id_str[32];
    snprintf(a_id_str, sizeof(a_id_str), "%ld", dir_a->id);
    insert_entry(conn, "doc.txt", "FILE", a_id_str, u2.id, gid, &file_f);
    assert(file_f != NULL);

    assert(check_name_exists_in_parent(conn, gid, dir_a->id, "doc.txt", &exists) == 0 && exists);

    char new_a_path[1025];
    snprintf(new_a_path, sizeof(new_a_path), "%.255s/folder_a2", g.dir_path);
    assert(rename_entry_with_descendants(conn, dir_a->id, gid, "folder_a2", new_a_path, dir_a->path, true) == 0);

    Entry f_check;
    assert(get_entry_by_id(conn, file_f->id, gid, &f_check, &found) == 0 && found);
    assert(strstr(f_check.path, "/folder_a2/doc.txt") != NULL);

    Entry copied_a;
    assert(copy_entry_tree(conn, dir_a->id, gid, dir_b->id, u1.id, &copied_a) == 0);
    assert(copied_a.id != dir_a->id && copied_a.parent_id == dir_b->id);

    char copied_id_str[32];
    snprintf(copied_id_str, sizeof(copied_id_str), "%ld", copied_a.id);
    Entry *copied_children = NULL;
    int cc_count = 0;
    get_entries_by_parent(conn, gid, copied_id_str, &copied_children, &cc_count);
    assert(cc_count == 1 && strcmp(copied_children[0].name, "doc.txt") == 0);
    assert(copied_children[0].id != file_f->id);
    bool is_desc = false;
    assert(check_entry_is_descendant(conn, gid, copied_children[0].id, dir_b->id, &is_desc) == 0 && is_desc);
    free(copied_children);

    char moved_path[1025];
    snprintf(moved_path, sizeof(moved_path), "%.768s/folder_a2", dir_c->path);
    assert(move_entry_with_descendants(conn, dir_a->id, gid, dir_c->id, moved_path, new_a_path, true) == 0);
    assert(get_entry_by_id(conn, file_f->id, gid, &f_check, &found) == 0 && found);
    assert(strstr(f_check.path, "/folder_c/folder_a2/doc.txt") != NULL);

    Entry *deleted_b = NULL, *deleted_c = NULL;
    delete_entry(conn, dir_b->id, gid, &deleted_b);
    assert(deleted_b != NULL);
    free(deleted_b);
    assert(get_entry_by_id(conn, copied_a.id, gid, &f_check, &found) == 0 && !found);

    delete_entry(conn, dir_c->id, gid, &deleted_c);
    assert(deleted_c != NULL);
    free(deleted_c);
    assert(get_entry_by_id(conn, file_f->id, gid, &f_check, &found) == 0 && !found);

    free(file_f);
    free(dir_c);
    free(dir_b);
    free(dir_a);

    /* Don dep du lieu test qua ON DELETE CASCADE */
    delete_group(conn, gid, u1.id);
    assert(check_group_exists(conn, gid, &exists) == 0 && !exists);
    cleanup_test_user(conn, u3.id);
    cleanup_test_user(conn, u2.id);
    cleanup_test_user(conn, u1.id);

    PQfinish(conn);
    puts("PASS: test_db_repos");
    return 0;
}
