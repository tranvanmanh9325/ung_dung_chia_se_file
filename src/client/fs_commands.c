#include "fs_commands.h"
#include "util/client_utils.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

typedef struct {
    const char *command;
    const char *types;
    const char *prompts[3];
} Command;

static const Command commands[] = {
    {"GROUP_REMOVE", "ii", {"ID nhóm", "ID thành viên"}},
    {"LIST", "iz", {"ID nhóm", "ID thư mục (0 là gốc)"}},
    {"MKDIR", "izn", {"ID nhóm", "ID thư mục cha (0 là gốc)", "Tên thư mục"}},
    {"RENAME", "in", {"ID file", "Tên mới"}},
    {"DELETE", "i", {"ID file"}},
    {"COPY", "iz", {"ID file", "ID thư mục đích (0 là gốc)"}},
    {"MOVE", "iz", {"ID file", "ID thư mục đích (0 là gốc)"}},
    {"RENAME_DIR", "in", {"ID thư mục", "Tên mới"}},
    {"RMDIR", "i", {"ID thư mục"}},
    {"COPY_DIR", "iz", {"ID thư mục", "ID thư mục đích (0 là gốc)"}},
    {"MOVE_DIR", "iz", {"ID thư mục", "ID thư mục đích (0 là gốc)"}},
};

static bool valid_arg(const char *value, char type)
{
    if (!value || !*value) return false;
    if (type == 'n') {
        if (strlen(value) > 255 || !strcmp(value, ".") || !strcmp(value, "..")) return false;
        for (const unsigned char *p = (const unsigned char *)value; *p; ++p)
            if (*p <= 32 || *p == 127 || strchr("/\\|", *p)) return false;
        return true;
    }
    if (value[0] < '0' || value[0] > '9') return false;
    errno = 0;
    char *end;
    long id = strtol(value, &end, 10);
    return errno == 0 && *end == '\0' && (id > 0 || type == 'z');
}

int fs_build_command(int choice, const char *const args[], char *out, size_t cap)
{
    if (choice < 7 || choice > 17) return -1;
    const Command *cmd = &commands[choice - 7];
    int n = snprintf(out, cap, "%s", cmd->command);
    if (n < 0 || (size_t)n >= cap) return -1;
    size_t used = (size_t)n;
    for (size_t i = 0; cmd->types[i]; ++i) {
        if (!valid_arg(args[i], cmd->types[i])) return -1;
        n = snprintf(out + used, cap - used, " %s", args[i]);
        if (n < 0 || (size_t)n >= cap - used) return -1;
        used += (size_t)n;
    }
    if (cap - used < 3) return -1;
    memcpy(out + used, "\r\n", 3);
    return 0;
}

char *fs_read_response(int fd)
{
    size_t cap = 1024, n = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    for (;;) {
        ssize_t got = recv(fd, buf + n, 1, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        ++n;
        if (n >= 4 && memcmp(buf + n - 4, "\r\n\r\n", 4) == 0) {
            buf[n - 4] = '\0';
            return buf;
        }
        if (n == cap) {
            if (cap > SIZE_MAX / 2) break;
            cap *= 2;
            char *grown = realloc(buf, cap);
            if (!grown) break;
            buf = grown;
        }
    }
    free(buf);
    return NULL;
}

static void print_response(char *response)
{
    char *row = strstr(response, "\r\n");
    if (row) {
        *row = '\0';
        row += 2;
    }
    if (strncmp(response, "249 ", 4) == 0) {
        puts("ID | Tên | Loại | Kích thước | Ngày | Người tạo");
        while (row) {
            char *next = strstr(row, "\r\n");
            if (next) *next = '\0';
            for (const char *p = row; *p; ++p) {
                if (*p == '|') fputs(" | ", stdout);
                else putchar(*p);
            }
            putchar('\n');
            row = next ? next + 2 : NULL;
        }
    } else if (response[0] == '2') {
        printf("Thành công (%s)\n", response);
    } else {
        printf("Không thực hiện được (%s)\n", response);
    }
}

int fs_run_command(int fd, int choice)
{
    if (choice < 7 || choice > 17) return -1;
    const Command *cmd = &commands[choice - 7];
    char *args[3] = {0};
    int rc = 0;
    for (size_t i = 0; cmd->types[i]; ++i) {
        printf("%s: ", cmd->prompts[i]);
        fflush(stdout);
        size_t cap = 0;
        if (getline(&args[i], &cap, stdin) < 0) {
            rc = -1;
            goto done;
        }
        args[i][strcspn(args[i], "\r\n")] = '\0';
        if (!valid_arg(args[i], cmd->types[i])) {
            puts("Tham số không hợp lệ.");
            goto done;
        }
    }

    char line[512];
    if (fs_build_command(choice, (const char *const *)args, line, sizeof(line)) < 0 ||
        send_all(fd, line, strlen(line)) < 0) {
        rc = -1;
        goto done;
    }
    char *reply = fs_read_response(fd);
    if (!reply) rc = -1;
    else print_response(reply);
    free(reply);
done:
    for (size_t i = 0; i < 3; ++i) free(args[i]);
    return rc;
}
