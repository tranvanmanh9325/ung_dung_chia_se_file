#include "client_handler.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../common/protocol.h"

static const char *path_basename(const char *path)
{
    const char *slash = strrchr(path, '/');
    return (slash != NULL) ? slash + 1 : path;
}

int client_handle_upload(ClientSession *sess, const char *opt_local_path, const char *opt_remote_name)
{
    char local_buf[1024], remote_buf[256];

    if (opt_local_path != NULL && opt_local_path[0] != '\0') {
        snprintf(local_buf, sizeof(local_buf), "%s", opt_local_path);
    } else if (!client_prompt("Local file path: ", local_buf, sizeof(local_buf))) {
        return 1;
    }

    if (opt_remote_name != NULL && opt_remote_name[0] != '\0') {
        snprintf(remote_buf, sizeof(remote_buf), "%s", opt_remote_name);
    } else if (opt_local_path != NULL) {
        snprintf(remote_buf, sizeof(remote_buf), "%s", path_basename(local_buf));
    } else {
        if (!client_prompt("Remote filename (empty = same as local): ", remote_buf, sizeof(remote_buf))) {
            return 1;
        }
        if (remote_buf[0] == '\0') {
            snprintf(remote_buf, sizeof(remote_buf), "%s", path_basename(local_buf));
        }
    }

    /* Buoc 1: Lay kich thuoc file cuc bo va mo file */
    struct stat st;
    if (stat(local_buf, &st) != 0 || !S_ISREG(st.st_mode)) {
        fprintf(stderr, "Cannot open regular file: %s\n", local_buf);
        return 0;
    }
    FILE *fp = fopen(local_buf, "rb");
    if (fp == NULL) {
        perror("fopen");
        return 0;
    }

    /* Buoc 2: Mo Data Connection (PASV) va gui lenh UPLOAD <ten> <kich_thuoc> */
    int dfd = client_open_pasv_data(sess);
    if (dfd < 0) {
        fclose(fp);
        fprintf(stderr, "Failed to open PASV data connection.\n");
        return 0;
    }

    char cmd[PROTO_MAX_LINE_LEN], resp[PROTO_MAX_LINE_LEN];
    snprintf(cmd, sizeof(cmd), "UPLOAD %s %lld\r\n", remote_buf, (long long)st.st_size);
    if (client_send_and_read(sess, cmd, resp, sizeof(resp)) <= 0) {
        close(dfd);
        fclose(fp);
        return 1;
    }
    if (client_parse_code(resp) != RESP_TRANSFER_READY) {
        close(dfd);
        fclose(fp);
        printf("<< %s\n", resp);
        return 0;
    }

    /* Buoc 3: Truyen tung chunk 64KB qua Data Connection (khong nap toan bo file vao RAM) */
    char *buf = malloc(PROTO_DATA_CHUNK_SIZE);
    if (buf == NULL) {
        close(dfd);
        fclose(fp);
        return 1;
    }
    size_t nr;
    while ((nr = fread(buf, 1, PROTO_DATA_CHUNK_SIZE, fp)) > 0) {
        if (net_send_all(dfd, buf, nr) != (ssize_t)nr) {
            fprintf(stderr, "Data send interrupted.\n");
            break;
        }
    }
    free(buf);
    fclose(fp);
    close(dfd);

    /* Buoc 4: Nhan thong bao hoan tat 252 tu server */
    if (net_read_line_blocking(sess->socket_fd, &sess->stream, resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s\n", resp);
    return 0;
}

int client_handle_download(ClientSession *sess, const char *opt_file_id, const char *opt_local_path)
{
    char fid_buf[32], local_buf[1024];

    if (opt_file_id != NULL && opt_file_id[0] != '\0') {
        snprintf(fid_buf, sizeof(fid_buf), "%s", opt_file_id);
    } else if (!client_prompt("Remote File ID: ", fid_buf, sizeof(fid_buf))) {
        return 1;
    }

    if (opt_local_path != NULL && opt_local_path[0] != '\0') {
        snprintf(local_buf, sizeof(local_buf), "%s", opt_local_path);
    } else if (!client_prompt("Save to local path: ", local_buf, sizeof(local_buf))) {
        return 1;
    }

    /* Buoc 1: Mo Data Connection (PASV) va gui lenh DOWNLOAD <file_id> */
    int dfd = client_open_pasv_data(sess);
    if (dfd < 0) {
        fprintf(stderr, "Failed to open PASV data connection.\n");
        return 0;
    }

    char cmd[PROTO_MAX_LINE_LEN], resp[PROTO_MAX_LINE_LEN];
    snprintf(cmd, sizeof(cmd), "DOWNLOAD %s\r\n", fid_buf);
    if (client_send_and_read(sess, cmd, resp, sizeof(resp)) <= 0) {
        close(dfd);
        return 1;
    }
    if (client_parse_code(resp) != RESP_TRANSFER_READY) {
        close(dfd);
        printf("<< %s\n", resp);
        return 0;
    }

    long long expected_size = -1;
    const char *sz_ptr = strstr(resp, "size=");
    if (sz_ptr != NULL) {
        sscanf(sz_ptr, "size=%lld", &expected_size);
    }

    /* Buoc 2: Nhan du lieu theo tung chunk 64KB va ghi xuong dia */
    FILE *fp = fopen(local_buf, "wb");
    char *buf = (fp != NULL) ? malloc(PROTO_DATA_CHUNK_SIZE) : NULL;
    if (fp == NULL || buf == NULL) {
        if (fp != NULL) {
            fclose(fp);
        }
        free(buf);
        close(dfd);
        return 1;
    }

    int64_t received = 0;
    for (;;) {
        ssize_t n = recv(dfd, buf, PROTO_DATA_CHUNK_SIZE, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0 || fwrite(buf, 1, (size_t)n, fp) != (size_t)n) {
            break;
        }
        received += (int64_t)n;
        if (expected_size >= 0 && received >= expected_size) {
            break;
        }
    }
    free(buf);
    fclose(fp);
    close(dfd);

    /* Buoc 3: Nhan thong bao hoan tat 253 tu server */
    if (net_read_line_blocking(sess->socket_fd, &sess->stream, resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s (saved %lld bytes to %s)\n", resp, (long long)received, local_buf);
    return 0;
}

int client_handle_rename_file(ClientSession *sess)
{
    char fid[32], name[256], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("File ID: ", fid, sizeof(fid)) ||
        !client_prompt("New File Name: ", name, sizeof(name))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "RENAME %s %s\r\n", fid, name);
    return client_exec_simple(sess, cmd);
}

int client_handle_delete_file(ClientSession *sess)
{
    char fid[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("File ID to delete: ", fid, sizeof(fid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "DELETE %s\r\n", fid);
    return client_exec_simple(sess, cmd);
}

int client_handle_copy_file(ClientSession *sess)
{
    char fid[32], dst[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Source File ID: ", fid, sizeof(fid)) ||
        !client_prompt("Destination Directory ID (0 for root): ", dst, sizeof(dst))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "COPY %s %s\r\n", fid, dst);
    return client_exec_simple(sess, cmd);
}

int client_handle_move_file(ClientSession *sess)
{
    char fid[32], dst[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Source File ID: ", fid, sizeof(fid)) ||
        !client_prompt("Destination Directory ID (0 for root): ", dst, sizeof(dst))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "MOVE %s %s\r\n", fid, dst);
    return client_exec_simple(sess, cmd);
}
