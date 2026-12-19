#include "util/client_utils.h"
#include "fs_commands.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

#define BUFFER_SIZE 1024
#define SERVER_IP "127.0.0.1"
#define SERVER_PORT 8001

int main(void) {
    int socket_fd;
    struct sockaddr_in server_addr;

    ClientSession session = {0};

    char input[BUFFER_SIZE];
    char command[BUFFER_SIZE];
    char response[BUFFER_SIZE];

    // ==================== CONNECT ====================

    socket_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (socket_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    memset(&server_addr, 0, sizeof(server_addr));

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(SERVER_PORT);

    if (inet_pton(AF_INET, SERVER_IP,
                  &server_addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid server IP.\n");
        close(socket_fd);
        return EXIT_FAILURE;
    }

    if (connect(socket_fd, (struct sockaddr*)&server_addr,
                sizeof(server_addr)) < 0) {
        perror("connect");
        close(socket_fd);
        return EXIT_FAILURE;
    }

    session.socket_fd = socket_fd;

    printf("Connected to server.\n");

    // ==================== LOGIN SCREEN ====================

    while (!session.logged_in) {
        printf("\n========== LOGIN ==========\n");
        printf("Login as user: ");
        fflush(stdout);

        if (fgets(input, sizeof(input), stdin) == NULL) {
            goto cleanup;
        }

        char* end;
        errno = 0;

        long user_id = strtol(input, &end, 10);

        if (errno != 0 || end == input ||
            (*end != '\n' && *end != '\0') || user_id <= 0) {
            printf("Invalid user ID.\n");
            continue;
        }

        snprintf(command, sizeof(command),
                 "LOGIN %ld\r\n", user_id);

        if (send_all(socket_fd, command, strlen(command)) < 0) {
            goto cleanup;
        }

        if (recv_until_terminator(socket_fd, response,
                                  sizeof(response), "\r\n\r\n") < 0) {
            goto cleanup;
        }

        printf("%s\n", response);

        if (strncmp(response, "211", 3) == 0) {
            session.user_id = user_id;
            session.logged_in = 1;
        }
    }

    // ==================== MAIN MENU ====================

    while (1) {
        printf("\n========== FILE SHARING ==========\n");
        printf("Logged in as user: %ld\n", session.user_id);
        printf("----------------------------------\n");
        printf("1. Get groups you are in\n");
        printf("2. Search groups\n");
        printf("3. Get invites you received\n");
        printf("4. Get requests you sent\n");
        printf("5. Download file\n");
        printf("6. Upload file\n");
        printf("7. Xóa thành viên\n8. Liệt kê thư mục\n9. Tạo thư mục\n");
        printf("10. Đổi tên file\n11. Xóa file\n12. Sao chép file\n13. Di chuyển file\n");
        printf("14. Đổi tên thư mục\n15. Xóa thư mục\n16. Sao chép thư mục\n17. Di chuyển thư mục\n");
        printf("0. Exit\n");
        printf("==================================\n");
        printf("Enter your choice: ");
        fflush(stdout);

        if (fgets(input, sizeof(input), stdin) == NULL) {
            break;
        }

        int choice = atoi(input);

        command[0] = '\0';

        switch (choice) {

            // ==================== GROUP LIST ====================

            case 1: {
                // Currently returns all groups on the server.
                snprintf(command, sizeof(command),
                         "GROUP_LIST\r\n");

                break;
            }

            // ==================== SEARCH GROUP ====================

            case 2: {
                char keyword[64];

                printf("Enter group keyword: ");
                fflush(stdout);

                if (fgets(keyword, sizeof(keyword), stdin) == NULL) {
                    goto cleanup;
                }

                keyword[strcspn(keyword, "\r\n")] = '\0';

                // Server expects a single word.
                if (keyword[0] == '\0' ||
                    strpbrk(keyword, " \t") != NULL) {
                    printf("Enter a single-word keyword.\n");
                    continue;
                }

                snprintf(command, sizeof(command),
                         "SEARCH_GROUP %s\r\n", keyword);

                break;
            }

            // ==================== INVITE LIST ====================

            case 3: {
                snprintf(command, sizeof(command),
                         "INVITE_LIST\r\n");

                break;
            }

            // ==================== REQUEST LIST ====================

            case 4: {
                long group_id;

                printf("Enter group ID: ");

                if (fgets(input, sizeof(input), stdin) == NULL) {
                    goto cleanup;
                }

                if (sscanf(input, "%ld", &group_id) != 1 ||
                    group_id <= 0) {
                    printf("Invalid group ID.\n");
                    continue;
                }

                // Current server requires a group ID.
                snprintf(command, sizeof(command),
                         "REQUEST_LIST %ld\r\n", group_id);

                break;
            }

            // ==================== DOWNLOAD ====================

            case 5: {
                long entry_id;
                char filepath[BUFFER_SIZE];
                size_t filesize;

                printf("Enter file ID: ");

                if (fgets(input, sizeof(input), stdin) == NULL) {
                    goto cleanup;
                }

                if (sscanf(input, "%ld", &entry_id) != 1 ||
                    entry_id <= 0) {
                    printf("Invalid file ID.\n");
                    continue;
                }

                printf("Save as (local path): ");
                fflush(stdout);

                if (fgets(filepath, sizeof(filepath), stdin) == NULL) {
                    goto cleanup;
                }

                filepath[strcspn(filepath, "\r\n")] = '\0';

                if (filepath[0] == '\0') {
                    printf("Invalid file path.\n");
                    continue;
                }

                snprintf(command, sizeof(command), "DOWNLOAD %ld\r\n", entry_id);

                if (send_all(socket_fd, command,
                             strlen(command)) < 0) {
                    goto cleanup;
                }

                int data_fd = open_passive_connection(socket_fd);
                if (data_fd < 0) { printf("Could not open passive data connection.\n"); continue; }

                // Receive 260.
                if (recv_until_terminator(socket_fd, response, sizeof(response), "\r\n\r\n") < 0) {
                    goto cleanup;
                }

                printf("%s\n", response);

                if (strncmp(response, "260", 3) != 0) {
                    continue;
                }

                // Receive 261 with file size.
                if (recv_until_terminator(socket_fd, response,
                        sizeof(response), "\r\n\r\n") < 0) {
                    goto cleanup;
                }

                printf("%s\n", response);

                if (sscanf(response, "261 Transfer Started %zu",
                           &filesize) != 1) {
                    printf("Invalid download response.\n");
                    goto cleanup;
                }

                // Receive exactly filesize bytes and save locally.
                if (recv_file(data_fd, filepath, filesize) < 0) {
                    close(data_fd);
                    printf("Download failed.\n");
                    goto cleanup;
                }

                close(data_fd);

                // Receive final 253.
                if (recv_until_terminator(socket_fd, response,
                        sizeof(response), "\r\n\r\n") < 0) {
                    goto cleanup;
                }

                printf("%s\n", response);

                if (strncmp(response, "253", 3) == 0) {
                    printf("File saved to: %s\n", filepath);
                }

                continue;
            }

            // ==================== UPLOAD ====================

            case 6: {
                long group_id;
                long parent_id;
                char filepath[BUFFER_SIZE];
                struct stat file_stat;

                printf("Enter group ID: ");

                if (fgets(input, sizeof(input), stdin) == NULL) {
                    goto cleanup;
                }

                if (sscanf(input, "%ld", &group_id) != 1 ||
                    group_id <= 0) {
                    printf("Invalid group ID.\n");
                    continue;
                }

                printf("Enter parent directory ID (0 for root): ");

                if (fgets(input, sizeof(input), stdin) == NULL) {
                    goto cleanup;
                }

                if (sscanf(input, "%ld", &parent_id) != 1 ||
                    parent_id < 0) {
                    printf("Invalid directory ID.\n");
                    continue;
                }

                printf("Enter local file path: ");
                fflush(stdout);

                if (fgets(filepath, sizeof(filepath), stdin) == NULL) {
                    goto cleanup;
                }

                filepath[strcspn(filepath, "\r\n")] = '\0';

                if (stat(filepath, &file_stat) < 0) {
                    perror("stat");
                    continue;
                }

                if (!S_ISREG(file_stat.st_mode) ||
                    file_stat.st_size < 0) {
                    printf("Not a regular file.\n");
                    continue;
                }

                // Extract filename from path.
                const char* filename = strrchr(filepath, '/');

                filename = filename ? filename + 1 : filepath;

                // Server uses %s to parse the filename.
                if (filename[0] == '\0' ||
                    strpbrk(filename, " \t") != NULL) {
                    printf("Filename cannot contain spaces.\n");
                    continue;
                }

                size_t filesize = (size_t)file_stat.st_size;

                int len = snprintf(command, sizeof(command),
                                   "UPLOAD %ld %ld %s %zu\r\n",
                                   group_id, parent_id,
                                   filename, filesize);

                if (len < 0 || (size_t)len >= sizeof(command)) {
                    printf("Upload command too long.\n");
                    continue;
                }

                if (send_all(socket_fd, command, strlen(command)) < 0) {
                    goto cleanup;
                }

                int data_fd = open_passive_connection(socket_fd);
                if (data_fd < 0) { printf("Could not open passive data connection.\n"); continue; }

                // Receive 260.
                if (recv_until_terminator(socket_fd, response,
                        sizeof(response), "\r\n\r\n") < 0) {
                    goto cleanup;
                }

                printf("%s\n", response);

                if (strncmp(response, "260", 3) != 0) {
                    continue;
                }

                // Receive 261.
                if (recv_until_terminator(socket_fd, response,
                        sizeof(response), "\r\n\r\n") < 0) {
                    goto cleanup;
                }

                printf("%s\n", response);

                if (strncmp(response, "261", 3) != 0) {
                    goto cleanup;
                }

                // Send exactly filesize bytes.
                if (send_file(data_fd, filepath, filesize) < 0) {
                    close(data_fd);
                    printf("Upload failed.\n");
                    goto cleanup;
                }
                close(data_fd);

                // Receive final 252.
                if (recv_until_terminator(socket_fd, response,
                        sizeof(response), "\r\n\r\n") < 0) {
                    goto cleanup;
                }

                printf("%s\n", response);

                continue;
            }

            case 7: case 8: case 9: case 10: case 11: case 12:
            case 13: case 14: case 15: case 16: case 17:
                if (fs_run_command(socket_fd, choice) < 0) goto cleanup;
                continue;

            case 0:
                goto cleanup;

            default:
                printf("Invalid choice.\n");
                continue;
        }

        // Shared request/response handling for options 1–4.
        if (send_all(socket_fd, command, strlen(command)) < 0) {
            goto cleanup;
        }

        if (recv_until_terminator(socket_fd, response,
                sizeof(response), "\r\n\r\n") < 0) {
            goto cleanup;
        }

        printf("%s\n", response);
    }

cleanup:
    close(socket_fd);
    printf("Disconnected from server.\n");

    return EXIT_SUCCESS;
}
