# Giao thức file và thư mục

Server gọi dispatcher file và thư mục từ `client_handler.c`. UPLOAD và
DOWNLOAD có đường gọi riêng. `make -C tests server client` biên dịch trực
tiếp mã đang có. Quy trình chuẩn bị CSDL `fileshare_hotfix_test`, test,
coverage toàn server và tải tài khoản/nhóm nằm trong [TESTING.md](TESTING.md).

| Thao tác | Cú pháp |
|---|---|
| Xóa thành viên | `GROUP_REMOVE <group_id> <user_id>` |
| Danh sách | `LIST <group_id> <directory_id>` |
| Tạo thư mục | `MKDIR <group_id> <parent_id> <name>` |
| File | `RENAME <id> <name>`, `DELETE <id>`, `COPY <id> <dest_id>`, `MOVE <id> <dest_id>` |
| Thư mục | `RENAME_DIR <id> <name>`, `RMDIR <id>`, `COPY_DIR <id> <dest_id>`, `MOVE_DIR <id> <dest_id>` |
| Truyền file | `UPLOAD <group_id> <parent_id> <name> <size>`, `DOWNLOAD <id>` |

ID thư mục cha hoặc thư mục đích bằng 0 chỉ gốc nhóm. Tên gửi lên là một
đối số không có dấu cách.

Sau khi kiểm tra quyền và đích truyền, server mở listener. Phản hồi 264
có một dòng thân chứa cổng TCP thập phân trong dải 50000–50199, chẳng hạn
`50000`. Client nối cổng đó trên IP của socket điều khiển. Sau accept,
server đóng listener rồi gửi hai khung 260 và 261 báo sẵn sàng và số byte.
File đi qua socket dữ liệu. Phản hồi 252 hoặc 253 quay lại socket điều khiển.

Listener chờ tối đa 60 giây. Socket dữ liệu cũng có timeout 60 giây cho
lần chờ I/O. Hết hạn trả 406 và gián đoạn truyền trả 402. Upload nhận
vào `.upload-*`, sau đó kiểm tên đích dưới mutex trước khi chốt. Hết
dung lượng trả 540. Trùng tên trả 527.