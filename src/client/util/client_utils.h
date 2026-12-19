#ifndef CLIENT_UTILS_H
#define CLIENT_UTILS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../common/net_io.h"

typedef struct {
    int socket_fd;
    net_stream_t stream;
    char server_host[64];
    long user_id;
    char username[65];
    bool logged_in;
    long current_group_id;
    long current_entry_id;
    char current_dir[1024];
} ClientSession;

void client_trim(char *str);
bool client_prompt(const char *label, char *buf, size_t size);
int client_connect_tcp(const char *host, uint16_t port);
int client_send_and_read(ClientSession *sess, const char *cmd_line, char *resp_buf, size_t resp_size);
int client_parse_code(const char *resp_line);
int client_open_pasv_data(ClientSession *sess);
int client_read_data_to_buffer(int data_fd, char **out_buf, size_t *out_len);

/* Gui lenh don gian va in ket qua ra man hinh (tra ve 1 neu mat ket noi, 0 neu tiep tuc) */
int client_exec_simple(ClientSession *sess, const char *cmd_line);

/* Mo PASV, gui lenh liet ke, doc du lieu qua Data Connection va in ra man hinh */
int client_run_pasv_list(ClientSession *sess, const char *cmd_line, const char *header);

#endif /* CLIENT_UTILS_H */
