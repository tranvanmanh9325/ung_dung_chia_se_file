# Kiểm thử file và thư mục

Chạy trong Ubuntu WSL với PostgreSQL cục bộ và các gói `build-essential`,
`pkg-config`, `libpq-dev`, `libsodium-dev`, `gcovr`, `valgrind`.
Script nạp schema tạo lại bảng trong `fileshare_test`. Chạy từng bộ test
theo thứ tự vì các bài dùng chung CSDL test và đặt lại dữ liệu mẫu.

```sh
sudo service postgresql start
sh tests/setup_test_db.sh
make -C src/server
make -C src/client
FS_TEST_DIR=/tmp make -C tests server client test
FS_TEST_DIR=/tmp make -C tests SAN=1 server client test
FS_TEST_DIR=/tmp FS_FAST_TRANSFER=1 make -C tests coverage
make -C tests load N=50
make -C tests SAN=1 load N=50
```

Nếu cổng 5432 đã có tiến trình lắng nghe, dùng
`sudo pg_ctlcluster 16 main start -o "-p 5433"` rồi `export PGPORT=5433`.
Các lượt kiểm thử passive dùng PostgreSQL 16.16 tại cổng 5432.

## Kiểm tra trên hai hệ thống tệp

```sh
FS_TEST_DIR=/tmp make -C tests SKIP_LARGE=1 server client test
FS_TEST_DIR=/tmp make -C tests SKIP_LARGE=1 SAN=1 server client test
disk=$(mktemp -d /mnt/d/fileshare-review-XXXXXX)
FS_TEST_DIR="$disk" make -C tests SKIP_LARGE=1 server client test
FS_TEST_DIR="$disk" make -C tests SKIP_LARGE=1 SAN=1 server client test
FS_TEST_DIR="$disk" make -C tests server client test
FS_TEST_DIR="$disk" make -C tests SAN=1 server client test
rmdir "$disk"
```

Cả bốn lượt dùng `SKIP_LARGE=1` pass 10/10. Hai lượt đầy đủ trên DrvFS
pass 11/11, gồm cả file 5 GiB. Đỉnh RAM server là 7.168 KiB ở bản thường
và 17.280 KiB ở bản ASan/UBSan. Trên DrvFS, `A.txt` bị từ chối khi
`a.txt` đã tồn tại và nội dung file cũ giữ nguyên. Ca quyền `chmod 0000`
in `SKIP` vì DrvFS không áp dụng mode đó.

## Phạm vi

- Test cấp handler dùng socketpair hoặc TCP loopback và PostgreSQL thử nghiệm.
  Server test sinh dispatcher trong `build/` theo
  [FS_INTEGRATION.md](FS_INTEGRATION.md), bỏ ký tự `s` thừa cuối dòng include
  trong bản sao và dùng bộ đếm session riêng khi link. Bản `main` 647d82e
  có vòng đếm không tiến sang session kế tiếp nên treo nếu client mới kết
  nối khi một session khác còn mở.
- Test truyền dữ liệu kiểm SHA-256 sau roundtrip cho file rỗng, 1 GiB và
  5 GiB từ nguồn sparse. Một client khác truyền 64 MiB cùng lúc với ca 1 GiB.
  Đỉnh RAM server trong lượt đầy đủ trên `/tmp` là 7.168 KiB ở bản thường và
  17.152 KiB ở bản ASan/UBSan. Test tiêm lỗi kiểm tra phản hồi 406, 540 và
  dọn file dở. Các lượt đo nhanh đặt `FS_FAST_TRANSFER=1` để dùng file 1 MiB.
- Thử menu bằng cách chạy server cổng 8001, mở `./build/client` ở terminal
  khác, đăng nhập bằng ID mẫu và chọn 7–17. Test tự động kiểm tra dựng lệnh,
  phản hồi đóng khung và danh sách 500 dòng.
- Test TCP đọc 264, mở socket dữ liệu, đọc 260/261 trên socket điều khiển rồi
  kiểm tra đúng số byte và EOF trên socket dữ liệu. Test giữ các ca upload
  tranh tên với RENAME và hai upload cùng tên, kiểm tra SHA-256 của file thắng.
  Ca ngắt socket dữ liệu trả 402, dọn `.upload-*` và vẫn xử lý lệnh tiếp theo
  trên socket điều khiển. Thêm `FS_TEST_WAIT_PASSIVE=1` khi chạy test để chờ
  timeout listener thực tế, xác nhận 406, listener đã đóng và file tạm đã dọn.

## Tải qua TCP

Máy đo dùng Ubuntu 24.04.4 trong WSL2, 10 CPU logic, khoảng 9,7 GiB RAM
và PostgreSQL 16.16. Mỗi client chạy năm lượt, mỗi lượt thực hiện MKDIR, UPLOAD, LIST, DOWNLOAD,
RENAME và DELETE. Độ trễ là trung bình trên các thao tác thành công.

| Build server | Client | Thao tác | Lỗi | Thao tác/giây | Độ trễ TB |
|---|---:|---:|---:|---:|---:|
| Thường | 50 | 1500 | 0 | 728,5 | 64,88 ms |
| ASan/UBSan | 50 | 1500 | 0 | 654,2 | 72,46 ms |

Hai bộ build đầy đủ trên `/tmp` pass 11/11. Valgrind Memcheck báo 0 lỗi và
0 byte còn cấp phát ở 9 binary test nhẹ. Helgrind báo 0 lỗi cho bài MOVE_DIR
hai luồng với suppression giới hạn ở stack dọn `libp11-kit` lúc thoát
tiến trình. Phase 8 đã ghi nhận ThreadSanitizer dừng khi khởi tạo với
`unexpected memory mapping`.

## Coverage dòng

Đo bằng `gcovr`. Báo cáo JSON nằm trong `build/fs-coverage.json`.
Lượt đo nhanh giữ các ca giao thức và lỗi, dùng file 1 MiB cho ca song song.

| File | Dòng chạy / số dòng đo | Coverage |
|---|---:|---:|
| `fs_utils.c` | 118/127 | 92,9% |
| `entry_tree_repo.c` | 121/123 | 98,4% |
| `member_handlers.c` | 26/26 | 100% |
| `dir_handlers.c` | 74/79 | 93,7% |
| `file_ops_handlers.c` | 118/122 | 96,7% |
| `dir_ops_handlers.c` | 108/114 | 94,7% |
| `fs_commands.c` | 89/91 | 97,8% |
| `fs_dispatch.c` | 13/13 | 100% |
| `file_handlers.c` | 175/194 | 90,2% |
