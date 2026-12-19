#ifndef FILESHARE_NET_IO_H
#define FILESHARE_NET_IO_H

#include <stddef.h>
#include <sys/types.h>

#define NET_STREAM_BUF_SIZE 8192

typedef struct {
    char buf[NET_STREAM_BUF_SIZE];
    size_t len;
} net_stream_t;

/**
 * Khoi tao bo dem luong TCP cho moi ket noi.
 */
void net_stream_init(net_stream_t *s);

/**
 * Nap them du lieu vua recv() duoc vao bo dem luong.
 * Tra ve 0 neu thanh cong, -1 neu bo dem bi tran.
 */
int net_stream_feed(net_stream_t *s, const char *data, size_t n);

/**
 * Tach mot dong ket thuc bang '\n' (tu dong loai bo '\r' di truoc).
 * Xu ly ca truong hop dinh goi (nhieu dong trong 1 buffer) va cat goi.
 * Tra ve:
 *   1: Da tach duoc 1 dong hoan chinh vao out_line
 *   0: Chua du ky tu xuong dong, can doc them tu socket
 *  -1: Dong qua dai vuot out_size / NET_STREAM_BUF_SIZE hoac tham so loi
 */
int net_stream_next_line(net_stream_t *s, char *out_line, size_t out_size);

/**
 * Gui toan bo len byte qua socket TCP (xu ly partial send va EINTR).
 * Tra ve len neu thanh cong, -1 neu loi ket noi.
 */
ssize_t net_send_all(int fd, const void *buf, size_t len);

/**
 * Nhan chinh xac len byte tu socket TCP (xu ly partial recv va EINTR).
 * Dung cho truyen file nhi phan qua Data Connection.
 * Tra ve len neu du byte, 0 neu EOF som truoc khi du len byte, -1 neu loi.
 */
ssize_t net_recv_exact(int fd, void *buf, size_t len);

/**
 * Dinh dang va gui response theo chuan "CODE MESSAGE [DATA]\r\n".
 * Tra ve 0 neu thanh cong, -1 neu loi.
 */
int net_send_response(int fd, int code, const char *message, const char *data);

/**
 * Doc dong tiep theo tu socket blocking (lay tu buffer truoc neu da co san).
 * Tra ve: 1 neu doc duoc dong, 0 neu peer dong ket noi (EOF), -1 neu loi/tran dong.
 */
int net_read_line_blocking(int fd, net_stream_t *s, char *out_line, size_t out_size);

#endif /* FILESHARE_NET_IO_H */
