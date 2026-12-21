# ung_dung_chia_se_file

Ứng dụng chia sẻ file theo nhóm cho môn Thực hành Lập trình mạng IT4062.

## Chuẩn bị trên WSL

Cần Ubuntu WSL, PostgreSQL cục bộ, role PostgreSQL trùng tên user WSL có
quyền tạo CSDL và các gói `build-essential`, `pkg-config`, `libpq-dev`,
`libsodium-dev`, `postgresql`, `gcovr`, `valgrind` và `netcat-openbsd`.
Từ PowerShell, bật PostgreSQL bằng `wsl -u root -e /usr/sbin/service postgresql start`.

Từ gốc repo trong WSL, tạo CSDL test nếu chưa có. Script nạp lại schema,
vì vậy chỉ chạy trên CSDL dành riêng cho test.

```sh
pg_lsclusters
psql -XAt -d postgres -c "SELECT 1 FROM pg_database WHERE datname='fileshare_hotfix_test'" | grep -qx 1 || createdb fileshare_hotfix_test
sh tests/setup_test_db.sh
make -C tests server client test
```

## Chạy và kiểm thử

- Bản build thường nằm ở `build/normal/server` và `build/normal/client`.
  Đặt `DATABASE_URL` trỏ tới CSDL riêng khi chạy demo. Client menu nối
  `127.0.0.1:8001`. Có thể dùng OpenBSD netcat cho kênh điều khiển.
- UPLOAD và DOWNLOAD dùng kết nối dữ liệu riêng. Sau dòng 264 là một cổng
  TCP thập phân trong dải 50000–50199. Client giữ IP của phiên điều khiển.
- [Hướng dẫn kiểm thử](docs/TESTING.md) có danh sách bài, lượt ASan/UBSan,
  coverage toàn server và hai bài tải 50 client.
- [Giao thức file và thư mục](docs/FS_INTEGRATION.md) có cú pháp và trình tự truyền.