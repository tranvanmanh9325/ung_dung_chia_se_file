# ung_dung_chia_se_file

Ứng dụng chia sẻ file cho môn Lập trình mạng.

Trong Ubuntu trên WSL, cài công cụ build và đo coverage:

```sh
sudo apt install build-essential libpq-dev gcovr
```

Tại thư mục repo:

```sh
make all
./bin/server
./bin/client
make test
make coverage
make clean
```

Các test đơn vị chạy độc lập. Test tích hợp dùng CSDL `fileshare_test`.

Với công cụ để mã hoá mật khẩu người dùng, sử dụng thư viện `libsodium`.

Trong WSL:
```sh
sudo apt install libsodium-dev
```

Trong MacOS sử dụng Homebrew
```sh
brew install libsodium
brew install libpq
```

## PostgreSQL cho test trên WSL

Từ PowerShell tại thư mục repo, lấy tên user WSL mặc định rồi chạy script bằng root.

```powershell
$wslUser = (wsl -e id -un | Select-Object -Last 1).Trim()
wsl -u root -e sh scripts/setup_db.sh $wslUser
```

Script cài PostgreSQL nếu thiếu, khởi động dịch vụ và nạp schema vào
`fileshare_test`.

## Chạy server, client, test

Trong Ubuntu WSL, bật PostgreSQL và dùng cổng tương ứng qua `PGPORT` (mặc định 5432).
`tests/setup_test_db.sh` tạo lại các bảng trong `fileshare_test`.

```sh
sh tests/setup_test_db.sh
make -C tests server client
DATABASE_URL=dbname=fileshare_test ./build/server
# Mở terminal khác trong repo
./build/client
make -C tests test
```
