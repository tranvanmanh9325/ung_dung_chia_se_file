#include "util/client_utils.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define BUFFER_SIZE 1024
#define SERVER_IP "127.0.0.1"
#define DEFAULT_SERVER_PORT 8001

/* =====================================================================
 * HÀM PHỤ DÙNG CHUNG CHO CLIENT
 * ===================================================================== */

/* Đọc cổng server từ biến môi trường SERVER_PORT nếu có, mặc định 8001. */
static int get_server_port(void) {
    const char* env_port = getenv("SERVER_PORT");
    if (env_port != NULL && env_port[0] != '\0') {
        char* end = NULL;
        long val = strtol(env_port, &end, 10);
        if (end != env_port && *end == '\0' && val > 0 && val <= 65535) {
            return (int)val;
        }
    }
    return DEFAULT_SERVER_PORT;
}

/* In câu hỏi, đọc 1 dòng từ bàn phím và tự xóa dấu xuống dòng '\r', '\n'. */
static int read_input(const char* prompt, char* out, size_t size) {
    printf("%s", prompt);
    fflush(stdout);
    if (fgets(out, (int)size, stdin) == NULL) {
        return -1;
    }
    out[strcspn(out, "\r\n")] = '\0';
    return 0;
}

/* Gửi 1 lệnh lên server, chờ nhận phản hồi kết thúc bằng "\r\n\r\n" rồi in ra. */
static int send_and_recv(int socket_fd, const char* cmd, char* resp, size_t resp_size) {
    if (send_all(socket_fd, cmd, strlen(cmd)) < 0) return -1;
    if (recv_until_terminator(socket_fd, resp, resp_size, "\r\n\r\n") < 0) return -1;
    printf("%s\n", resp);
    return 0;
}

/* =====================================================================
 * MÀN HÌNH 1: ĐĂNG KÝ / ĐĂNG NHẬP (khi chưa đăng nhập)
 * Trả về: 1 = đã đăng nhập thành công, 0 = người dùng thoát / mất kết nối.
 * ===================================================================== */
static int run_auth_screen(int socket_fd, char* current_user, size_t user_size) {
    char input[BUFFER_SIZE];
    char username[65];
    char password[65];
    char cmd[BUFFER_SIZE];
    char resp[BUFFER_SIZE];

    while (1) {
        printf("\n========== AUTHENTICATION ==========\n");
        printf("1. Register\n");
        printf("2. Login\n");
        printf("0. Exit\n");
        printf("====================================\n");

        if (read_input("Enter your choice: ", input, sizeof(input)) < 0) return 0;
        int choice = atoi(input);

        if (choice == 0) {
            send_all(socket_fd, "QUIT\r\n", 6);
            return 0;
        }
        if (choice != 1 && choice != 2) {
            printf("Invalid choice.\n");
            continue;
        }

        if (read_input("Username: ", username, sizeof(username)) < 0) return 0;
        if (read_input("Password: ", password, sizeof(password)) < 0) return 0;

        if (username[0] == '\0' || strpbrk(username, " \t") != NULL) {
            printf("Invalid username (must be non-empty and have no spaces).\n");
            continue;
        }
        if (password[0] == '\0' || strpbrk(password, " \t") != NULL) {
            printf("Invalid password (must be non-empty and have no spaces).\n");
            continue;
        }

        const char* verb = (choice == 1) ? "REGISTER" : "LOGIN";
        snprintf(cmd, sizeof(cmd), "%s %s %s\r\n", verb, username, password);

        if (send_and_recv(socket_fd, cmd, resp, sizeof(resp)) < 0) return 0;

        /* Nếu đăng nhập thành công (mã 211) thì chuyển vào menu chính. */
        if (choice == 2 && strncmp(resp, "211", 3) == 0) {
            snprintf(current_user, user_size, "%s", username);
            return 1;
        }
    }
}

/* =====================================================================
 * LUỒNG TẢI FILE (DOWNLOAD) VÀ TẢI LÊN (UPLOAD)
 * ===================================================================== */
static int run_download(int socket_fd) {
    char input[BUFFER_SIZE], filepath[BUFFER_SIZE];
    char cmd[BUFFER_SIZE], resp[BUFFER_SIZE];
    long entry_id;
    size_t filesize;

    if (read_input("Enter file ID: ", input, sizeof(input)) < 0) return -1;
    if (sscanf(input, "%ld", &entry_id) != 1 || entry_id <= 0) {
        printf("Invalid file ID.\n");
        return 0;
    }
    if (read_input("Save as (local path): ", filepath, sizeof(filepath)) < 0) return -1;
    if (filepath[0] == '\0') {
        printf("Invalid file path.\n");
        return 0;
    }

    snprintf(cmd, sizeof(cmd), "DOWNLOAD %ld\r\n", entry_id);
    if (send_all(socket_fd, cmd, strlen(cmd)) < 0) return -1;

    int data_fd = open_passive_connection(socket_fd);
    if (data_fd < 0) {
        printf("Could not open passive data connection.\n");
        return 0;
    }

    if (recv_until_terminator(socket_fd, resp, sizeof(resp), "\r\n\r\n") < 0) {
        close(data_fd);
        return -1;
    }
    printf("%s\n", resp);
    if (strncmp(resp, "260", 3) != 0) {
        close(data_fd);
        return 0;
    }

    if (recv_until_terminator(socket_fd, resp, sizeof(resp), "\r\n\r\n") < 0) {
        close(data_fd);
        return -1;
    }
    printf("%s\n", resp);
    if (sscanf(resp, "261 Transfer Started %zu", &filesize) != 1) {
        close(data_fd);
        return -1;
    }

    if (recv_file(data_fd, filepath, filesize) < 0) {
        close(data_fd);
        printf("Download failed.\n");
        return -1;
    }
    close(data_fd);

    if (recv_until_terminator(socket_fd, resp, sizeof(resp), "\r\n\r\n") < 0) return -1;
    printf("%s\n", resp);
    if (strncmp(resp, "253", 3) == 0) {
        printf("File saved to: %s\n", filepath);
    }
    return 0;
}

static int run_upload(int socket_fd) {
    char input[BUFFER_SIZE], filepath[BUFFER_SIZE];
    char cmd[BUFFER_SIZE], resp[BUFFER_SIZE];
    long group_id, parent_id;
    struct stat st;

    if (read_input("Enter group ID: ", input, sizeof(input)) < 0) return -1;
    if (sscanf(input, "%ld", &group_id) != 1 || group_id <= 0) {
        printf("Invalid group ID.\n");
        return 0;
    }
    if (read_input("Enter parent directory ID (0 for root): ", input, sizeof(input)) < 0) return -1;
    if (sscanf(input, "%ld", &parent_id) != 1 || parent_id < 0) {
        printf("Invalid directory ID.\n");
        return 0;
    }
    if (read_input("Enter local file path: ", filepath, sizeof(filepath)) < 0) return -1;

    if (stat(filepath, &st) < 0) {
        perror("stat");
        return 0;
    }
    if (!S_ISREG(st.st_mode) || st.st_size < 0) {
        printf("Not a regular file.\n");
        return 0;
    }

    const char* filename = strrchr(filepath, '/');
    filename = filename ? filename + 1 : filepath;
    if (filename[0] == '\0' || strpbrk(filename, " \t") != NULL) {
        printf("Filename cannot contain spaces.\n");
        return 0;
    }

    size_t filesize = (size_t)st.st_size;
    int len = snprintf(cmd, sizeof(cmd), "UPLOAD %ld %ld %s %zu\r\n",
                       group_id, parent_id, filename, filesize);
    if (len < 0 || (size_t)len >= sizeof(cmd)) {
        printf("Upload command too long.\n");
        return 0;
    }
    if (send_all(socket_fd, cmd, (size_t)len) < 0) return -1;

    int data_fd = open_passive_connection(socket_fd);
    if (data_fd < 0) {
        printf("Could not open passive data connection.\n");
        return 0;
    }

    if (recv_until_terminator(socket_fd, resp, sizeof(resp), "\r\n\r\n") < 0) {
        close(data_fd);
        return -1;
    }
    printf("%s\n", resp);
    if (strncmp(resp, "260", 3) != 0) {
        close(data_fd);
        return 0;
    }

    if (recv_until_terminator(socket_fd, resp, sizeof(resp), "\r\n\r\n") < 0) {
        close(data_fd);
        return -1;
    }
    printf("%s\n", resp);
    if (strncmp(resp, "261", 3) != 0) {
        close(data_fd);
        return -1;
    }

    if (send_file(data_fd, filepath, filesize) < 0) {
        close(data_fd);
        printf("Upload failed.\n");
        return -1;
    }
    close(data_fd);

    if (recv_until_terminator(socket_fd, resp, sizeof(resp), "\r\n\r\n") < 0) return -1;
    printf("%s\n", resp);
    return 0;
}

/* =====================================================================
 * MÀN HÌNH 2: MENU CHÍNH (sau khi đã đăng nhập)
 * Trả về: 1 = quay về màn hình đăng nhập (LOGOUT/hết hạn), 0 = thoát.
 * ===================================================================== */
static int run_main_menu(int socket_fd, char* current_user, size_t user_size) {
    char input[BUFFER_SIZE];
    char cmd[BUFFER_SIZE];
    char resp[BUFFER_SIZE];

    while (1) {
        printf("\n========== FILE SHARING ==========\n");
        printf("Logged in as: %s\n", current_user);
        printf("----------------------------------\n");
        printf("1. Get groups you are in\n");
        printf("2. Search groups\n");
        printf("3. Get invites you received\n");
        printf("4. Get requests of a group\n");
        printf("5. Download file\n");
        printf("6. Upload file\n");
        printf("7. Who am I (WHOAMI)\n");
        printf("8. Change username\n");
        printf("9. Change password\n");
        printf("10. Logout\n");
        printf("0. Exit\n");
        printf("==================================\n");

        if (read_input("Enter your choice: ", input, sizeof(input)) < 0) return 0;
        int choice = atoi(input);

        if (choice == 0) {
            send_all(socket_fd, "QUIT\r\n", 6);
            return 0;
        }
        if (choice == 5) {
            if (run_download(socket_fd) < 0) return 0;
            continue;
        }
        if (choice == 6) {
            if (run_upload(socket_fd) < 0) return 0;
            continue;
        }

        if (choice == 1) {
            snprintf(cmd, sizeof(cmd), "GROUP_LIST\r\n");
        } else if (choice == 2) {
            char keyword[64];
            if (read_input("Enter group keyword: ", keyword, sizeof(keyword)) < 0) return 0;
            if (keyword[0] == '\0' || strpbrk(keyword, " \t") != NULL) {
                printf("Enter a single-word keyword.\n");
                continue;
            }
            snprintf(cmd, sizeof(cmd), "SEARCH_GROUP %s\r\n", keyword);
        } else if (choice == 3) {
            snprintf(cmd, sizeof(cmd), "INVITE_LIST\r\n");
        } else if (choice == 4) {
            long group_id;
            if (read_input("Enter group ID: ", input, sizeof(input)) < 0) return 0;
            if (sscanf(input, "%ld", &group_id) != 1 || group_id <= 0) {
                printf("Invalid group ID.\n");
                continue;
            }
            snprintf(cmd, sizeof(cmd), "REQUEST_LIST %ld\r\n", group_id);
        } else if (choice == 7) {
            snprintf(cmd, sizeof(cmd), "WHOAMI\r\n");
        } else if (choice == 8) {
            char new_name[65];
            if (read_input("New username: ", new_name, sizeof(new_name)) < 0) return 0;
            if (new_name[0] == '\0' || strpbrk(new_name, " \t") != NULL) {
                printf("Invalid username.\n");
                continue;
            }
            snprintf(cmd, sizeof(cmd), "CHANGE_USERNAME %s\r\n", new_name);
            if (send_and_recv(socket_fd, cmd, resp, sizeof(resp)) < 0) return 0;
            if (strncmp(resp, "214", 3) == 0) {
                snprintf(current_user, user_size, "%s", new_name);
            }
            continue;
        } else if (choice == 9) {
            char new_pass[65];
            if (read_input("New password: ", new_pass, sizeof(new_pass)) < 0) return 0;
            if (new_pass[0] == '\0' || strpbrk(new_pass, " \t") != NULL) {
                printf("Invalid password.\n");
                continue;
            }
            snprintf(cmd, sizeof(cmd), "CHANGE_PASSWORD %s\r\n", new_pass);
        } else if (choice == 10) {
            if (send_and_recv(socket_fd, "LOGOUT\r\n", resp, sizeof(resp)) < 0) return 0;
            if (strncmp(resp, "212", 3) == 0) {
                current_user[0] = '\0';
                return 1;
            }
            continue;
        } else {
            printf("Invalid choice.\n");
            continue;
        }

        if (send_and_recv(socket_fd, cmd, resp, sizeof(resp)) < 0) return 0;
        if (strncmp(resp, "450", 3) == 0) {
            /* Phiên hết hạn -> quay về màn hình đăng nhập. */
            current_user[0] = '\0';
            return 1;
        }
    }
}

/* =====================================================================
 * HÀM MAIN: Kết nối server -> Màn hình đăng nhập -> Menu chính
 * ===================================================================== */
int main(void) {
    int port = get_server_port();
    int socket_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    struct sockaddr_in server_addr = {0};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, SERVER_IP, &server_addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid server IP.\n");
        close(socket_fd);
        return EXIT_FAILURE;
    }
    if (connect(socket_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        close(socket_fd);
        return EXIT_FAILURE;
    }

    printf("Connected to server %s:%d.\n", SERVER_IP, port);

    char current_user[65] = "";
    while (run_auth_screen(socket_fd, current_user, sizeof(current_user))) {
        if (!run_main_menu(socket_fd, current_user, sizeof(current_user))) {
            break;
        }
    }

    close(socket_fd);
    printf("Disconnected from server.\n");
    return EXIT_SUCCESS;
}
