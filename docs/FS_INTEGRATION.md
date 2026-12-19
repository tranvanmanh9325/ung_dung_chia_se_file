# Nối dispatcher file và thư mục

Trong `src/server/handlers/client_handler.c`, thêm include ở đầu file.

```c
#include "fs_commands.h"
```

Trong `handle_client`, thêm dòng sau ngay trước khối `// File transfer commands`.

```c
if (try_dispatch_fs_cmd(client_fd, &head, conn, &session_mutex, command, buf)) continue;
```

Bộ test sinh bản sao có hai dòng trên trong `build/`. Bản build từ
`src/server/Makefile` dùng trực tiếp `client_handler.c`, nên các lệnh dưới
đây cần Đức nối dispatcher. UPLOAD và DOWNLOAD đã có đường gọi riêng.

| Lệnh | Cú pháp |
|---|---|
| Thành viên | `GROUP_REMOVE <group_id> <user_id>` |
| Danh sách | `LIST <group_id> <directory_id>` |
| Tạo thư mục | `MKDIR <group_id> <parent_id> <name>` |
| File | `RENAME <id> <name>`, `DELETE <id>`, `COPY <id> <dest_id>`, `MOVE <id> <dest_id>` |
| Thư mục | `RENAME_DIR <id> <name>`, `RMDIR <id>`, `COPY_DIR <id> <dest_id>`, `MOVE_DIR <id> <dest_id>` |

ID thư mục cha hoặc thư mục đích bằng `0` chỉ gốc nhóm. Tên mới là một đối số không có dấu cách.
