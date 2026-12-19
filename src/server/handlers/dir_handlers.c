#include "client_handler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/net_io.h"
#include "../db/repository/entry_repo.h"
#include "../util/authz.h"
#include "../util/logger.h"
#include "../util/server_utils.h"

/* Tai thong tin thu muc thuoc nhom hien tai, tra ve -1 va tu gui loi neu khong hop le */
static int load_dir_entry(PGconn *db, Session *s, long dir_id, Entry *out_dir)
{
    bool found = false;
    if (get_entry_by_id(db, dir_id, s->current_group_id, out_dir, &found) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return -1;
    }
    if (!found || strcmp(out_dir->type, "DIRECTORY") != 0) {
        net_send_response(s->control_fd, RESP_DIR_NOT_FOUND, "Directory Not Found", NULL);
        return -1;
    }
    return 0;
}

/* Cap nhat lai duong dan hien thi trong Session sau khi rename hoac move thu muc */
static void sync_session_cwd(PGconn *db, Session *s)
{
    if (s->current_entry_id <= 0) {
        return;
    }
    Entry cur;
    bool found = false;
    if (get_entry_by_id(db, s->current_entry_id, s->current_group_id, &cur, &found) == 0 && found) {
        fs_logical_to_display_dir(s->current_group_id, cur.path,
                                  s->current_directory, sizeof(s->current_directory));
    }
}

int handle_pwd(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    (void)ctx;
    if (cmd->argc != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    char data[2048];
    snprintf(data, sizeof(data), "%.1024s entry_id=%ld",
             s->current_directory[0] != '\0' ? s->current_directory : "/",
             s->current_entry_id);
    return reply_and_log(s, LOG_INFO, "PWD", s->current_group_id,
                         s->current_entry_id, RESP_PWD_OK, "Current Directory Retrieved", data);
}

int handle_cwd(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long dir_id = 0;
    if (cmd->argc != 1) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }
    if (parse_id_arg(cmd->argv[0], true, &dir_id) != 0) {
        net_send_response(s->control_fd, RESP_DIR_NOT_FOUND, "Directory Not Found", NULL);
        return 0;
    }

    if (dir_id == 0) {
        s->current_entry_id = 0;
        snprintf(s->current_directory, sizeof(s->current_directory), "/");
        return reply_and_log(s, LOG_INFO, "CWD", s->current_group_id, 0,
                             RESP_DIR_CHANGED, "Directory Changed", "/");
    }

    Entry dir;
    if (load_dir_entry(ctx->db, s, dir_id, &dir) != 0) {
        return 0;
    }

    s->current_entry_id = dir.id;
    fs_logical_to_display_dir(s->current_group_id, dir.path,
                              s->current_directory, sizeof(s->current_directory));
    return reply_and_log(s, LOG_INFO, "CWD", s->current_group_id, dir.id,
                         RESP_DIR_CHANGED, "Directory Changed", s->current_directory);
}

int handle_list(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc > 1) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    long target_dir_id = s->current_entry_id;
    if (cmd->argc == 1 && parse_id_arg(cmd->argv[0], true, &target_dir_id) != 0) {
        net_send_response(s->control_fd, RESP_DIR_NOT_FOUND, "Directory Not Found", NULL);
        return 0;
    }
    if (target_dir_id > 0) {
        Entry dir;
        if (load_dir_entry(ctx->db, s, target_dir_id, &dir) != 0) {
            return 0;
        }
    }

    char parent_buf[32];
    const char *parent_param = NULL;
    if (target_dir_id > 0) {
        snprintf(parent_buf, sizeof(parent_buf), "%ld", target_dir_id);
        parent_param = parent_buf;
    }

    Entry *entries = NULL;
    int count = 0;
    get_entries_by_parent(ctx->db, s->current_group_id, parent_param, &entries, &count);

    ListBuilder lb;
    list_builder_init(&lb, count, s->pasv_listen_fd < 0);

    for (int i = 0; i < count; ++i) {
        int64_t fsize = 0;
        if (strcmp(entries[i].type, "FILE") == 0) {
            char disk_path[2048];
            if (fs_resolve_disk_path(ctx->storage_root, entries[i].path, disk_path, sizeof(disk_path)) == 0) {
                if (fs_get_file_size(disk_path, &fsize) != 0) {
                    fsize = 0;
                }
            }
        }

        char line[512], item[384];
        snprintf(line, sizeof(line), "%ld|%s|%s|%lld|%ld|%s\n",
                 entries[i].id, entries[i].type, entries[i].name,
                 (long long)fsize, entries[i].uploader_id, entries[i].uploaded_at);
        snprintf(item, sizeof(item), "%ld:%s:%s(%lld)",
                 entries[i].id, entries[i].type, entries[i].name, (long long)fsize);
        if (list_builder_add(&lb, line, item) != 0) {
            list_builder_free(&lb);
            free(entries);
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
    }

    send_list_over_data_or_inline(s, RESP_DIR_LISTED, "Directory Listed", &lb);
    logger_log(LOG_INFO, s->client_addr, s->user_id, "LIST", s->current_group_id,
               target_dir_id, RESP_DIR_LISTED, "Listed directory contents");

    list_builder_free(&lb);
    free(entries);
    return 0;
}

int handle_mkdir(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long parent_id = s->current_entry_id;
    const char *dir_name = NULL;

    if (cmd->argc == 1) {
        dir_name = cmd->argv[0];
    } else if (cmd->argc == 2) {
        if (parse_id_arg(cmd->argv[0], true, &parent_id) != 0) {
            net_send_response(s->control_fd, RESP_DIR_NOT_FOUND, "Directory Not Found", NULL);
            return 0;
        }
        dir_name = cmd->argv[1];
    } else {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    if (!authz_is_safe_name(dir_name)) {
        net_send_response(s->control_fd, RESP_INVALID_DIR_NAME, "Invalid Directory Name", NULL);
        return 0;
    }

    char parent_logical[1024];
    int err_code = 0;
    const char *err_msg = NULL;
    if (resolve_parent_logical_path(ctx->db, s->current_group_id, parent_id,
                                    parent_logical, sizeof(parent_logical),
                                    &err_code, &err_msg) != 0) {
        net_send_response(s->control_fd, err_code, err_msg, NULL);
        return 0;
    }

    bool dup = false;
    if (check_name_exists_in_parent(ctx->db, s->current_group_id, parent_id, dir_name, &dup) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (dup) {
        net_send_response(s->control_fd, RESP_DIR_ALREADY_EXISTS, "Directory Already Exists", NULL);
        return 0;
    }

    /* Buoc 1: Luu metadata vao DB; Buoc 2: Tao thu muc vat ly tren dia (loi thi xoa DB) */
    char parent_buf[32];
    const char *parent_param = NULL;
    if (parent_id > 0) {
        snprintf(parent_buf, sizeof(parent_buf), "%ld", parent_id);
        parent_param = parent_buf;
    }

    Entry *created = NULL;
    insert_entry(ctx->db, dir_name, "DIRECTORY", parent_param, s->user_id, s->current_group_id, &created);
    if (created == NULL) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    char disk_path[2048];
    if (fs_resolve_disk_path(ctx->storage_root, created->path, disk_path, sizeof(disk_path)) != 0 ||
        fs_mkdir_p(disk_path) != 0) {
        Entry *del = NULL;
        delete_entry(ctx->db, created->id, s->current_group_id, &del);
        free(del);
        free(created);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    char data[512];
    snprintf(data, sizeof(data), "id=%ld name=%s", created->id, created->name);
    reply_and_log(s, LOG_INFO, "MKDIR", s->current_group_id, created->id,
                  RESP_DIR_CREATED, "Directory Created", data);
    free(created);
    return 0;
}

int handle_rename_dir(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long dir_id = 0;
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }
    if (parse_id_arg(cmd->argv[0], false, &dir_id) != 0) {
        net_send_response(s->control_fd, RESP_DIR_NOT_FOUND, "Directory Not Found", NULL);
        return 0;
    }
    const char *new_name = cmd->argv[1];
    if (!authz_is_safe_name(new_name)) {
        net_send_response(s->control_fd, RESP_INVALID_DIR_NAME, "Invalid Directory Name", NULL);
        return 0;
    }

    Entry dir;
    if (load_dir_entry(ctx->db, s, dir_id, &dir) != 0) {
        return 0;
    }
    if (strcmp(dir.name, new_name) == 0) {
        net_send_response(s->control_fd, RESP_DIR_RENAMED, "Directory Renamed", dir.name);
        return 0;
    }

    bool dup = false;
    if (check_name_exists_in_parent(ctx->db, s->current_group_id, dir.parent_id, new_name, &dup) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (dup) {
        net_send_response(s->control_fd, RESP_DIR_ALREADY_EXISTS, "Directory Already Exists", NULL);
        return 0;
    }

    char parent_logical[1024], new_logical[1025], old_disk[2048], new_disk[2048];
    int err_code = 0;
    const char *err_msg = NULL;
    if (resolve_parent_logical_path(ctx->db, s->current_group_id, dir.parent_id,
                                    parent_logical, sizeof(parent_logical), &err_code, &err_msg) != 0) {
        net_send_response(s->control_fd, err_code, err_msg, NULL);
        return 0;
    }
    if (fs_build_child_logical_path(parent_logical, new_name, new_logical, sizeof(new_logical)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, dir.path, old_disk, sizeof(old_disk)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, new_logical, new_disk, sizeof(new_disk)) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    /* Doi ten tren dia truoc, sau do cap nhat DB + con chau (neu loi thi doi lai ten cu) */
    if (rename(old_disk, new_disk) != 0) {
        return reply_and_log(s, LOG_ERROR, "RENAME_DIR", s->current_group_id, dir.id,
                             RESP_SERVER_ERROR, "Server Error", NULL);
    }
    if (rename_entry_with_descendants(ctx->db, dir.id, s->current_group_id,
                                      new_name, new_logical, dir.path, true) != 0) {
        (void)rename(new_disk, old_disk);
        return reply_and_log(s, LOG_ERROR, "RENAME_DIR", s->current_group_id, dir.id,
                             RESP_SERVER_ERROR, "Server Error", NULL);
    }

    sync_session_cwd(ctx->db, s);
    char data[600];
    snprintf(data, sizeof(data), "id=%ld name=%s", dir.id, new_name);
    return reply_and_log(s, LOG_INFO, "RENAME_DIR", s->current_group_id, dir.id,
                         RESP_DIR_RENAMED, "Directory Renamed", data);
}

int handle_rmdir(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long dir_id = 0;
    if (cmd->argc != 1) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }
    if (parse_id_arg(cmd->argv[0], false, &dir_id) != 0) {
        net_send_response(s->control_fd, RESP_DIR_NOT_FOUND, "Directory Not Found", NULL);
        return 0;
    }

    Entry dir;
    if (load_dir_entry(ctx->db, s, dir_id, &dir) != 0) {
        return 0;
    }

    bool reset_cwd = false;
    if (s->current_entry_id > 0) {
        (void)check_entry_is_descendant(ctx->db, s->current_group_id,
                                        s->current_entry_id, dir.id, &reset_cwd);
    }

    char disk_path[2048];
    if (fs_resolve_disk_path(ctx->storage_root, dir.path, disk_path, sizeof(disk_path)) != 0 ||
        fs_remove_recursive(disk_path) != 0) {
        return reply_and_log(s, LOG_ERROR, "RMDIR", s->current_group_id, dir.id,
                             RESP_SERVER_ERROR, "Server Error", NULL);
    }

    Entry *deleted = NULL;
    delete_entry(ctx->db, dir.id, s->current_group_id, &deleted);
    if (deleted == NULL) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    free(deleted);

    if (reset_cwd) {
        s->current_entry_id = 0;
        snprintf(s->current_directory, sizeof(s->current_directory), "/");
    }

    char data[128];
    snprintf(data, sizeof(data), "id=%ld", dir.id);
    return reply_and_log(s, LOG_INFO, "RMDIR", s->current_group_id, dir.id,
                         RESP_DIR_DELETED, "Directory Deleted", data);
}

/* Ham dung chung kiem tra dieu kien nguon/dich cho COPY_DIR va MOVE_DIR */
static int validate_dir_transfer(ServerContext *ctx, Session *s, const proto_command_t *cmd,
                                 Entry *out_src, long *out_dst_id, char dst_parent_logical[1024])
{
    long src_id = 0, dst_id = 0;
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return -1;
    }
    if (parse_id_arg(cmd->argv[0], false, &src_id) != 0 ||
        parse_id_arg(cmd->argv[1], true, &dst_id) != 0) {
        net_send_response(s->control_fd, RESP_DIR_NOT_FOUND, "Directory Not Found", NULL);
        return -1;
    }
    if (load_dir_entry(ctx->db, s, src_id, out_src) != 0) {
        return -1;
    }

    int err_code = 0;
    const char *err_msg = NULL;
    if (resolve_parent_logical_path(ctx->db, s->current_group_id, dst_id,
                                    dst_parent_logical, 1024, &err_code, &err_msg) != 0) {
        net_send_response(s->control_fd, err_code, err_msg, NULL);
        return -1;
    }

    /* Chong copy/move thu muc vao chinh no hoac thu muc con cua no */
    bool is_desc = false;
    if (check_entry_is_descendant(ctx->db, s->current_group_id, dst_id, src_id, &is_desc) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return -1;
    }
    if (is_desc) {
        net_send_response(s->control_fd, RESP_INVALID_DESTINATION, "Invalid Destination", NULL);
        return -1;
    }

    *out_dst_id = dst_id;
    return 0;
}

int handle_copy_dir(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    Entry src;
    long dst_id = 0;
    char dst_parent_logical[1024];
    if (validate_dir_transfer(ctx, s, cmd, &src, &dst_id, dst_parent_logical) != 0) {
        return 0;
    }

    bool dup = false;
    if (check_name_exists_in_parent(ctx->db, s->current_group_id, dst_id, src.name, &dup) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (dup) {
        net_send_response(s->control_fd, RESP_DIR_ALREADY_EXISTS, "Directory Already Exists", NULL);
        return 0;
    }

    char new_logical[1025], src_disk[2048], dst_disk[2048];
    if (fs_build_child_logical_path(dst_parent_logical, src.name, new_logical, sizeof(new_logical)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, src.path, src_disk, sizeof(src_disk)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, new_logical, dst_disk, sizeof(dst_disk)) != 0 ||
        fs_copy_dir_recursive(src_disk, dst_disk) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    Entry new_root;
    if (copy_entry_tree(ctx->db, src.id, s->current_group_id, dst_id, s->user_id, &new_root) != 0) {
        fs_remove_recursive(dst_disk);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    char data[128];
    snprintf(data, sizeof(data), "id=%ld", new_root.id);
    return reply_and_log(s, LOG_INFO, "COPY_DIR", s->current_group_id, new_root.id,
                         RESP_DIR_COPIED, "Directory Copied", data);
}

int handle_move_dir(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    Entry src;
    long dst_id = 0;
    char dst_parent_logical[1024];
    if (validate_dir_transfer(ctx, s, cmd, &src, &dst_id, dst_parent_logical) != 0) {
        return 0;
    }

    if (src.parent_id == dst_id) {
        net_send_response(s->control_fd, RESP_DIR_MOVED, "Directory Moved", NULL);
        return 0;
    }

    bool dup = false;
    if (check_name_exists_in_parent(ctx->db, s->current_group_id, dst_id, src.name, &dup) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (dup) {
        net_send_response(s->control_fd, RESP_DIR_ALREADY_EXISTS, "Directory Already Exists", NULL);
        return 0;
    }

    char new_logical[1025], src_disk[2048], dst_disk[2048];
    if (fs_build_child_logical_path(dst_parent_logical, src.name, new_logical, sizeof(new_logical)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, src.path, src_disk, sizeof(src_disk)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, new_logical, dst_disk, sizeof(dst_disk)) != 0 ||
        rename(src_disk, dst_disk) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    if (move_entry_with_descendants(ctx->db, src.id, s->current_group_id, dst_id,
                                    new_logical, src.path, true) != 0) {
        (void)rename(dst_disk, src_disk);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    sync_session_cwd(ctx->db, s);
    char data[128];
    snprintf(data, sizeof(data), "id=%ld", src.id);
    return reply_and_log(s, LOG_INFO, "MOVE_DIR", s->current_group_id, src.id,
                         RESP_DIR_MOVED, "Directory Moved", data);
}
