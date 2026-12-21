# Kiểm thử trên WSL

Chuẩn bị PostgreSQL và CSDL theo [README](../README.md). Bộ test chỉ dùng
`fileshare_hotfix_test`. Script setup tạo lại các bảng, còn fixture nạp
dữ liệu bằng TRUNCATE. Chạy các lệnh kiểm thử tuần tự để tránh chồng dữ liệu.
Các lượt đo dùng PostgreSQL 16 trên cổng 5432.

## Build và chạy

Từ gốc repo trong WSL:

```sh
sh tests/setup_test_db.sh
make -C tests clean
FS_TEST_DIR=/tmp make -j8 -C tests server client test
FS_TEST_DIR=/tmp make -j8 -C tests SAN=1 server client test
disk=$(mktemp -d /mnt/d/fileshare-hotfix-XXXXXX)
FS_TEST_DIR="$disk" make -j8 -C tests server client test
FS_TEST_DIR="$disk" make -j8 -C tests SAN=1 server client test
rmdir "$disk"
```

Các bài đơn vị kiểm tài khoản, phiên, logger, mạng, phản hồi nhóm khi lỗi
CSDL, và các thao tác file/thư mục. Các bài tích hợp kiểm hai client qua
TCP, quyền nhóm và duyệt yêu cầu/lời mời, repository PostgreSQL, bộ xử lý
lệnh của client mới, các thao tác file/thư mục và truyền file lớn. Smoke
test chạy REGISTER rồi LOGIN trên server mới dựng.

| Bộ | Bài kiểm thử |
|---|---|
| Smoke | `fs_smoke` |
| Tài khoản, phiên và nhóm | `test_auth_handler`, `test_session`, `test_group_db_errors`, `test_group_protocol`, `test_server_e2e` |
| Mạng và nhật ký | `test_net_io`, `test_logger` |
| CSDL file/thư mục | `test_entry_repo`, `test_fs_entry_tree_repo` |
| File/thư mục | `test_fs_dir`, `test_fs_dir_ops`, `test_fs_file_ops`, `test_fs_members`, `test_fs_utils`, `test_fs_e2e` |
| Truyền file và client | `test_fs_transfer_faults`, `test_fs_large_transfer`, `test_fs_client_cmd` |

Bài truyền file kiểm byte và SHA-256 cho 0 B, 64 MiB, 1 GiB và 5 GiB.
Ca 64 MiB và 1 GiB chạy song song. Bài đo `VmHWM` sau khi các tài khoản
đăng nhập, rồi so với đỉnh sau truyền. Cần chỗ trống cho file nguồn, bản trên
server và bản tải về. DrvFS kiểm va chạm tên hoa/thường và bỏ qua riêng bước
`chmod 0000` khi ổ gắn không áp dụng quyền đó.

Bộ test đọc một cổng thập phân trong phản hồi 264, dải 50000–50199, rồi
đọc 260 và 261 trên socket điều khiển. Ca lỗi kiểm 402, 406, 540, dọn file
tạm và kiểm tên đích khi chốt upload. Đặt thêm `FS_TEST_WAIT_PASSIVE=1`
cho lượt thường nếu muốn kiểm timeout listener 60 giây trên socket thật.

## Coverage và Memcheck

```sh
FS_TEST_DIR=/tmp FS_FAST_TRANSFER=1 make -j8 -C tests coverage
export FS_TEST_DIR=/tmp FS_TEST_SERVER="$PWD/build/normal/server"
for name in fs_utils logger net_io session fs_client_cmd fs_transfer_faults fs_e2e group_db_errors group_protocol; do
    valgrind --leak-check=full --error-exitcode=1 "build/normal/test_$name" || exit 1
done
```

`gcovr` sinh `build/fs-coverage.json` cho tám module file/thư mục và
`build/server-coverage.json` cho toàn bộ file C trong `src/server/`, gồm
`main.c`. Hai báo cáo dùng cùng một lượt test. Cờ `FS_FAST_TRANSFER=1`
dùng file nhỏ trong lượt đo coverage. Các lượt đầy đủ ở trên vẫn truyền 5 GiB.

## Tải TCP với 50 client

```sh
FS_TEST_DIR=/tmp make -j8 -C tests load N=50
FS_TEST_DIR=/tmp make -j8 -C tests SAN=1 load N=50
FS_TEST_DIR=/tmp make -j8 -C tests load-auth N=50
FS_TEST_DIR=/tmp make -j8 -C tests SAN=1 load-auth N=50
```

- `load` cấp tài khoản và nhóm trước khi đo. Mỗi client chạy năm vòng
  MKDIR, UPLOAD, LIST, DOWNLOAD, RENAME, DELETE. Tổng dự kiến 1.500 thao tác.
- `load-auth` đo REGISTER, LOGIN, GROUP_CREATE, GROUP_LIST, GROUP_JOIN,
  REQUEST_LIST, REQUEST_PROCESS, MEMBER_LIST và LOGOUT. Mỗi client tạo một
  nhóm, xin vào nhóm kế bên và duyệt yêu cầu nhóm mình. Tổng dự kiến 450 thao
  tác.
- Sáu lượt REGISTER/LOGIN được phép chạy cùng lúc qua semaphore. Mỗi lần
  băm hoặc xác minh mật khẩu dùng khoảng 64 MiB. Thông lượng tính cả thời
  gian chờ semaphore và đồng bộ. Độ trễ từng lệnh tính từ lúc gửi đến lúc
  nhận phản hồi. Kết quả in số thao tác, số lỗi, độ trễ từng lệnh và đỉnh RAM
  tiến trình server. Có thể chạy `grep '^MemAvailable:' /proc/meminfo`
  trong cửa sổ WSL khác để theo dõi RAM trống lúc đo.
