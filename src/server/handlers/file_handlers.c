#include "client_handler.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../common/net_io.h"
#include "../db/repository/entry_repo.h"
#include "../util/authz.h"
#include "../util/logger.h"
#include "../util/server_utils.h"

/* Tai thong tin FILE thuoc nhom hien tai (hoac bao loi 525/537) */
static int load_file_entry(PGconn *db, Session *s, long file_id, bool check_type, Entry *out_file)
{
    bool found = false;
    if (get_entry_by_id(db, file_id, s->current_group_id, out_file, &found) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return -1;
    }
    if (!found) {
        net_send_response(s->control_fd, RESP_FILE_NOT_FOUND, "File Not Found", NULL);
        return -1;
    }
    if (strcmp(out_file->type, "FILE") != 0) {
        int code = check_type ? RESP_INVALID_FILE_TYPE : RESP_FILE_NOT_FOUND;
        const char *msg = check_type ? "Invalid File Type" : "File Not Found";
        net_send_response(s->control_fd, code, msg, NULL);
        return -1;
    }
    return 0;
}

int handle_upload(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    /* Buoc 1: Kiem tra cu phap, ten file, kich thuoc va kenh PASV */
    if (cmd->argc != 2) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    const char *filename = cmd->argv[0];
    if (!authz_is_safe_name(filename)) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_INVALID_FILE_NAME, "Invalid File Name", NULL);
        return 0;
    }

    int64_t file_size = 0;
    if (proto_parse_int64(cmd->argv[1], &file_size) != 0 || file_size < 0) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_FILE_SIZE_INVALID, "File Size Invalid", NULL);
        return 0;
    }
    if (s->pasv_listen_fd < 0) {
        net_send_response(s->control_fd, RESP_CONN_INTERRUPTED, "Connection Interrupted", "PASV required");
        return 0;
    }

    char parent_logical[1024], target_logical[1025], parent_disk[2048], final_disk[2048], part_disk[2060];
    int err_code = 0;
    const char *err_msg = NULL;
    if (resolve_parent_logical_path(ctx->db, s->current_group_id, s->current_entry_id,
                                    parent_logical, sizeof(parent_logical), &err_code, &err_msg) != 0) {
        session_close_data(s);
        net_send_response(s->control_fd, err_code, err_msg, NULL);
        return 0;
    }

    bool dup = false;
    if (check_name_exists_in_parent(ctx->db, s->current_group_id, s->current_entry_id, filename, &dup) != 0) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (dup) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_FILE_ALREADY_EXISTS, "File Already Exists", NULL);
        return 0;
    }

    if (fs_build_child_logical_path(parent_logical, filename, target_logical, sizeof(target_logical)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, target_logical, final_disk, sizeof(final_disk)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, parent_logical, parent_disk, sizeof(parent_disk)) != 0 ||
        fs_mkdir_p(parent_disk) != 0) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    snprintf(part_disk, sizeof(part_disk), "%s.part", final_disk);

    /* Buoc 2: Bao 260 Transfer Ready va chap nhan Data Connection */
    if (net_send_response(s->control_fd, RESP_TRANSFER_READY, "Transfer Ready", NULL) != 0) {
        session_close_data(s);
        return 0;
    }
    int dfd = pasv_accept_data_conn(s, 10000);
    if (dfd < 0) {
        net_send_response(s->control_fd, RESP_CONN_INTERRUPTED, "Connection Interrupted", NULL);
        return 0;
    }

    /* Buoc 3: Nhan file lon theo tung chunk 64KB, ghi truc tiep ra file tam .part (RAM O(1)) */
    FILE *fp = fopen(part_disk, "wb");
    char *buf = (fp != NULL) ? malloc(PROTO_DATA_CHUNK_SIZE) : NULL;
    if (fp == NULL || buf == NULL) {
        if (fp != NULL) {
            fclose(fp);
            unlink(part_disk);
        }
        free(buf);
        session_close_data(s);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    int64_t received = 0;
    bool io_error = false;
    while (received < file_size) {
        int64_t rem = file_size - received;
        size_t want = (rem > PROTO_DATA_CHUNK_SIZE) ? PROTO_DATA_CHUNK_SIZE : (size_t)rem;
        ssize_t n = recv(dfd, buf, want, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0 || fwrite(buf, 1, (size_t)n, fp) != (size_t)n) {
            io_error = true;
            break;
        }
        received += (int64_t)n;
    }

    free(buf);
    if (fclose(fp) != 0) {
        io_error = true;
    }
    session_close_data(s);

    if (io_error || received != file_size) {
        unlink(part_disk);
        int code = io_error ? RESP_TRANSFER_INTERRUPTED : RESP_TRANSFER_SIZE_MISMATCH;
        const char *msg = io_error ? "Transfer Interrupted" : "Transfer Size Mismatch";
        return reply_and_log(s, LOG_WARN, "UPLOAD", s->current_group_id, 0, code, msg, NULL);
    }

    /* Buoc 4: Doi ten .part -> file chinh thuc va ghi metadata vao DB */
    if (rename(part_disk, final_disk) != 0) {
        unlink(part_disk);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    char parent_buf[32];
    const char *parent_param = NULL;
    if (s->current_entry_id > 0) {
        snprintf(parent_buf, sizeof(parent_buf), "%ld", s->current_entry_id);
        parent_param = parent_buf;
    }

    Entry *created = NULL;
    insert_entry(ctx->db, filename, "FILE", parent_param, s->user_id, s->current_group_id, &created);
    if (created == NULL) {
        unlink(final_disk);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    char data[512];
    snprintf(data, sizeof(data), "id=%ld name=%s size=%lld",
             created->id, created->name, (long long)file_size);
    reply_and_log(s, LOG_INFO, "UPLOAD", s->current_group_id, created->id,
                  RESP_UPLOAD_OK, "File Upload Successful", data);
    free(created);
    return 0;
}

int handle_download(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    /* Buoc 1: Kiem tra file_id, kenh PASV va mo file tren dia */
    if (cmd->argc != 1) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    long file_id = 0;
    if (parse_id_arg(cmd->argv[0], false, &file_id) != 0) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_FILE_NOT_FOUND, "File Not Found", NULL);
        return 0;
    }
    if (s->pasv_listen_fd < 0) {
        net_send_response(s->control_fd, RESP_CONN_INTERRUPTED, "Connection Interrupted", "PASV required");
        return 0;
    }

    Entry entry;
    if (load_file_entry(ctx->db, s, file_id, true, &entry) != 0) {
        session_close_data(s);
        return 0;
    }

    char disk_path[2048];
    int64_t file_size = 0;
    FILE *fp = NULL;
    if (fs_resolve_disk_path(ctx->storage_root, entry.path, disk_path, sizeof(disk_path)) != 0 ||
        fs_get_file_size(disk_path, &file_size) != 0 ||
        (fp = fopen(disk_path, "rb")) == NULL) {
        session_close_data(s);
        net_send_response(s->control_fd, RESP_FILE_NOT_FOUND, "File Not Found", NULL);
        return 0;
    }

    /* Buoc 2: Gui kich thuoc file trong 260 Transfer Ready va accept Data Connection */
    char meta[512];
    snprintf(meta, sizeof(meta), "size=%lld name=%s", (long long)file_size, entry.name);
    if (net_send_response(s->control_fd, RESP_TRANSFER_READY, "Transfer Ready", meta) != 0) {
        fclose(fp);
        session_close_data(s);
        return 0;
    }

    int dfd = pasv_accept_data_conn(s, 10000);
    if (dfd < 0) {
        fclose(fp);
        net_send_response(s->control_fd, RESP_CONN_INTERRUPTED, "Connection Interrupted", NULL);
        return 0;
    }

    /* Buoc 3: Doc va gui tung chunk 64KB qua TCP Data Connection */
    char *buf = malloc(PROTO_DATA_CHUNK_SIZE);
    if (buf == NULL) {
        fclose(fp);
        session_close_data(s);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    bool send_err = false;
    size_t nr;
    while ((nr = fread(buf, 1, PROTO_DATA_CHUNK_SIZE, fp)) > 0) {
        if (net_send_all(dfd, buf, nr) != (ssize_t)nr) {
            send_err = true;
            break;
        }
    }
    if (ferror(fp)) {
        send_err = true;
    }

    free(buf);
    fclose(fp);
    session_close_data(s);

    if (send_err) {
        return reply_and_log(s, LOG_WARN, "DOWNLOAD", s->current_group_id,
                             entry.id, RESP_TRANSFER_INTERRUPTED, "Transfer Interrupted", entry.name);
    }

    char data[256];
    snprintf(data, sizeof(data), "id=%ld size=%lld", entry.id, (long long)file_size);
    return reply_and_log(s, LOG_INFO, "DOWNLOAD", s->current_group_id, entry.id,
                         RESP_DOWNLOAD_OK, "File Download Successful", data);
}

int handle_rename_file(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long file_id = 0;
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }
    if (parse_id_arg(cmd->argv[0], false, &file_id) != 0) {
        net_send_response(s->control_fd, RESP_FILE_NOT_FOUND, "File Not Found", NULL);
        return 0;
    }
    const char *new_name = cmd->argv[1];
    if (!authz_is_safe_name(new_name)) {
        net_send_response(s->control_fd, RESP_INVALID_FILE_NAME, "Invalid File Name", NULL);
        return 0;
    }

    Entry file;
    if (load_file_entry(ctx->db, s, file_id, false, &file) != 0) {
        return 0;
    }
    if (strcmp(file.name, new_name) == 0) {
        net_send_response(s->control_fd, RESP_FILE_RENAMED, "File Renamed", file.name);
        return 0;
    }

    bool dup = false;
    if (check_name_exists_in_parent(ctx->db, s->current_group_id, file.parent_id, new_name, &dup) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (dup) {
        net_send_response(s->control_fd, RESP_FILE_ALREADY_EXISTS, "File Already Exists", NULL);
        return 0;
    }

    char parent_logical[1024], new_logical[1025], old_disk[2048], new_disk[2048];
    int err_code = 0;
    const char *err_msg = NULL;
    if (resolve_parent_logical_path(ctx->db, s->current_group_id, file.parent_id,
                                    parent_logical, sizeof(parent_logical), &err_code, &err_msg) != 0) {
        net_send_response(s->control_fd, err_code, err_msg, NULL);
        return 0;
    }
    if (fs_build_child_logical_path(parent_logical, new_name, new_logical, sizeof(new_logical)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, file.path, old_disk, sizeof(old_disk)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, new_logical, new_disk, sizeof(new_disk)) != 0 ||
        rename(old_disk, new_disk) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    if (rename_entry_with_descendants(ctx->db, file.id, s->current_group_id,
                                      new_name, new_logical, file.path, false) != 0) {
        (void)rename(new_disk, old_disk);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    char data[600];
    snprintf(data, sizeof(data), "id=%ld name=%s", file.id, new_name);
    return reply_and_log(s, LOG_INFO, "RENAME", s->current_group_id, file.id,
                         RESP_FILE_RENAMED, "File Renamed", data);
}

int handle_delete_file(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long file_id = 0;
    if (cmd->argc != 1) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }
    if (parse_id_arg(cmd->argv[0], false, &file_id) != 0) {
        net_send_response(s->control_fd, RESP_FILE_NOT_FOUND, "File Not Found", NULL);
        return 0;
    }

    Entry file;
    if (load_file_entry(ctx->db, s, file_id, false, &file) != 0) {
        return 0;
    }

    char disk_path[2048];
    if (fs_resolve_disk_path(ctx->storage_root, file.path, disk_path, sizeof(disk_path)) != 0 ||
        (unlink(disk_path) != 0 && errno != ENOENT)) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    Entry *deleted = NULL;
    delete_entry(ctx->db, file.id, s->current_group_id, &deleted);
    if (deleted == NULL) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    free(deleted);

    char data[128];
    snprintf(data, sizeof(data), "id=%ld", file.id);
    return reply_and_log(s, LOG_INFO, "DELETE", s->current_group_id, file.id,
                         RESP_FILE_DELETED, "File Deleted", data);
}

/* Ham dung chung xu ly COPY va MOVE file (is_move = false la COPY, true la MOVE) */
static int copy_or_move_file(ServerContext *ctx, Session *s, const proto_command_t *cmd, bool is_move)
{
    long file_id = 0, dst_id = 0;
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }
    if (parse_id_arg(cmd->argv[0], false, &file_id) != 0 ||
        parse_id_arg(cmd->argv[1], true, &dst_id) != 0) {
        net_send_response(s->control_fd, RESP_FILE_NOT_FOUND, "File Not Found", NULL);
        return 0;
    }

    Entry src;
    if (load_file_entry(ctx->db, s, file_id, false, &src) != 0) {
        return 0;
    }

    char dst_parent_logical[1024];
    int err_code = 0;
    const char *err_msg = NULL;
    if (resolve_parent_logical_path(ctx->db, s->current_group_id, dst_id,
                                    dst_parent_logical, sizeof(dst_parent_logical), &err_code, &err_msg) != 0) {
        net_send_response(s->control_fd, err_code, err_msg, NULL);
        return 0;
    }

    if (is_move && src.parent_id == dst_id) {
        net_send_response(s->control_fd, RESP_FILE_MOVED, "File Moved", NULL);
        return 0;
    }

    bool dup = false;
    if (check_name_exists_in_parent(ctx->db, s->current_group_id, dst_id, src.name, &dup) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (dup) {
        net_send_response(s->control_fd, RESP_FILE_ALREADY_EXISTS, "File Already Exists", NULL);
        return 0;
    }

    char new_logical[1025], src_disk[2048], dst_disk[2048];
    if (fs_build_child_logical_path(dst_parent_logical, src.name, new_logical, sizeof(new_logical)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, src.path, src_disk, sizeof(src_disk)) != 0 ||
        fs_resolve_disk_path(ctx->storage_root, new_logical, dst_disk, sizeof(dst_disk)) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    long target_id = src.id;
    if (is_move) {
        if (rename(src_disk, dst_disk) != 0) {
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
        if (move_entry_with_descendants(ctx->db, src.id, s->current_group_id, dst_id,
                                        new_logical, src.path, false) != 0) {
            (void)rename(dst_disk, src_disk);
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
    } else {
        if (fs_copy_file_chunked(src_disk, dst_disk) != 0) {
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
        Entry new_entry;
        if (copy_entry_tree(ctx->db, src.id, s->current_group_id, dst_id, s->user_id, &new_entry) != 0) {
            unlink(dst_disk);
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
        target_id = new_entry.id;
    }

    char data[128];
    snprintf(data, sizeof(data), "id=%ld", target_id);
    return reply_and_log(s, LOG_INFO, is_move ? "MOVE" : "COPY", s->current_group_id, target_id,
                         is_move ? RESP_FILE_MOVED : RESP_FILE_COPIED,
                         is_move ? "File Moved" : "File Copied", data);
}

int handle_copy_file(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    return copy_or_move_file(ctx, s, cmd, false);
}

int handle_move_file(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    return copy_or_move_file(ctx, s, cmd, true);
}
