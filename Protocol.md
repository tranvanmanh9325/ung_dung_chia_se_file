# THIẾT KẾ PROTOCOL CHO ỨNG DỤNG CHIA SẺ FILE

## 1. Tổng quan

Giao thức sử dụng là **Custom FTP Protocol**, được thiết kế dựa trên mô hình giao tiếp của FTP.

- Client và Server giao tiếp thông qua TCP Socket.
- Server sử dụng linked list các `Session` để quản lý những Client đang kết nối.
- Mỗi Control Connection tương ứng với một Session.
- Mỗi Session lưu thông tin kết nối, người dùng đã xác thực, nhóm hiện tại và thư mục hiện tại.
- Khi Client ngắt kết nối, Server đóng socket, xóa Session khỏi linked list và giải phóng bộ nhớ.

### 1.1. Cấu trúc Session

Các ID trong database có kiểu `BIGINT`, vì vậy nên sử dụng `int64_t` trong C.

```c
#include <stdint.h>
#include <stdbool.h>

typedef struct Session {
    int client_fd;
    int64_t user_id;
    bool authenticated;

    int64_t current_group_id;
    int64_t current_entry_id;

    char current_dir[1024];

    struct Session *next;
} Session;
```

- `client_fd`: Socket của Control Connection.
- `user_id`: ID người dùng đã đăng nhập.
- `authenticated`: Trạng thái xác thực.
- `current_group_id`: Nhóm hiện tại.
- `current_entry_id`: ID thư mục hiện tại. Giá trị `0` đại diện thư mục gốc của nhóm.
- `current_dir`: Đường dẫn hiện tại do Server quản lý; không dùng làm tham số định danh thư mục trong command.

### 1.2. Quy ước giao tiếp

**Request:**

```text
COMMAND argument1 argument2 ...\r\n
```

**Response:**

```text
CODE MESSAGE [DATA]\r\n
```

- `CODE`: Mã response gồm 3 chữ số.
- `MESSAGE`: Thông báo kết quả.
- `DATA`: Dữ liệu bổ sung nếu cần.

Đối với dữ liệu dạng danh sách, Server gửi response header và nội dung qua Control Connection.

Đối với dữ liệu file, không dùng `\r\n` để xác định điểm kết thúc. Client và Server phải dựa vào kích thước file đã thống nhất.

Các ID trong command được biểu diễn bằng số nguyên dương tương ứng với kiểu `BIGINT`. Riêng `directory_id = 0` được dành làm giá trị đại diện cho thư mục gốc của nhóm hiện tại.

---

## 2. Định nghĩa mã response

### 2.1. Ý nghĩa các nhóm mã

| Nhóm mã | Ý nghĩa |
|:---:|---|
| `1xx` | **Positive Preliminary** – Request đã được tiếp nhận, quá trình xử lý đang được chuẩn bị hoặc bắt đầu. |
| `2xx` | **Positive Completion** – Thao tác đã hoàn thành thành công. |
| `3xx` | **Positive Intermediate** – Cần cung cấp thêm thông tin để tiếp tục thao tác. |
| `4xx` | **Transient Negative** – Thao tác thất bại tạm thời, có thể thử lại sau. |
| `5xx` | **Permanent Negative** – Request không thể thành công nếu không thay đổi request hoặc điều kiện thực hiện. |

`500 Server Error` là mã lỗi fallback khi Server gặp lỗi nội bộ chưa được định nghĩa cụ thể.

### 2.2. Response code chung

| Code | Message | Ý nghĩa |
|:---:|---|---|
| `200` | `Connection Successful` | Kết nối đến Server thành công. |
| `201` | `User Disconnected` | Người dùng đã ngắt kết nối. |
| `500` | `Server Error` | Có lỗi Server chưa được định nghĩa. |
| `515` | `User Not Authenticated` | Người dùng chưa được xác thực |

### 2.3. Response code cho xác thực và quản lý tài khoản

| Code | Message | Ý nghĩa |
|:---:|---|---|
| `210` | `Register Successful` | Đăng ký tài khoản thành công. |
| `211` | `Login Successful` | Đăng nhập thành công. |
| `212` | `Logout Successful` | Đăng xuất thành công. |
| `213` | `User Information Retrieved` | Lấy thông tin người dùng hiện tại thành công. |
| `214` | `Username Changed` | Đổi username thành công. |
| `215` | `Password Changed` | Đổi password thành công. |
| `510` | `User Existed` | Username đã được sử dụng. |
| `511` | `Authentication Failed` | Username hoặc password không chính xác. |
| `512` | `Username Missing` | Chưa cung cấp username. |
| `513` | `Password Missing` | Chưa cung cấp password. |
| `514` | `Already Authenticated` | Người dùng đã đăng nhập. |
| `516` | `Username Already Taken` | Username mới đã được sử dụng. |

### 2.4. Response code cho quản lý nhóm

| Code | Message | Ý nghĩa |
|:---:|---|---|
| `220` | `Creation Successful` | Tạo nhóm thành công. |
| `221` | `Request Sent` | Gửi yêu cầu tham gia nhóm thành công. |
| `222` | `Invite Sent` | Gửi lời mời tham gia nhóm thành công. |
| `223` | `Request Processed` | Xử lý yêu cầu tham gia thành công. |
| `224` | `Invite Processed` | Xử lý lời mời thành công. |
| `225` | `Group Listed` | Liệt kê danh sách nhóm thành công. |
| `226` | `Group Information Retrieved` | Lấy thông tin nhóm thành công. |
| `227` | `Group Left` | Rời nhóm thành công. |
| `228` | `Member Removed` | Xóa thành viên khỏi nhóm thành công. |
| `229` | `Search Success` | Tìm kiếm nhóm thành công. |
| `550` | `Group Name Missing` | Chưa cung cấp tên nhóm. |
| `551` | `Group Not Found` | Không tìm thấy nhóm. |
| `552` | `Group Already Joined` | Người dùng đã là thành viên của nhóm. |
| `553` | `Group Request Existed` | Yêu cầu tham gia nhóm đã tồn tại. |
| `554` | `Group Invite Existed` | Lời mời tham gia nhóm đã tồn tại. |
| `515` | `Group Access Denied` | Không có quyền truy cập nhóm. |
| `516` | `Not Group Owner` | Người dùng không phải trưởng nhóm. |
| `517` | `Group Request Not Found` | Không tìm thấy yêu cầu tham gia. |
| `518` | `Group Invite Not Found` | Không tìm thấy lời mời. |
| `519` | `Group Member Not Found` | Không tìm thấy thành viên. |
| `520` | `Cannot Leave Owned Group` | Trưởng nhóm không thể rời nhóm. |
| `521` | `Cannot Remove Owner` | Không thể xóa trưởng nhóm. |
| `522` | `Cannot Invite Self` | Không thể tự mời chính mình. |

### 2.5. Response code cho quản lý thành viên

| Code | Message | Ý nghĩa |
|:---:|---|---|
| `230` | `Member Listed` | Liệt kê thành viên thành công. |
| `231` | `Request Listed` | Liệt kê yêu cầu tham gia thành công. |
| `232` | `Invite Listed` | Liệt kê lời mời thành công. |
| `523` | `Member Already Exists` | Thành viên đã tồn tại. |
| `524` | `Cannot Remove Self` | Không thể dùng chức năng xóa thành viên để tự rời nhóm. |

### 2.6. Response code cho quản lý file và thư mục

| Code | Message | Ý nghĩa |
|:---:|---|---|
| `240` | `Directory Created` | Tạo thư mục thành công. |
| `241` | `Directory Renamed` | Đổi tên thư mục thành công. |
| `242` | `Directory Deleted` | Xóa thư mục thành công. |
| `243` | `Directory Copied` | Sao chép thư mục thành công. |
| `244` | `Directory Moved` | Di chuyển thư mục thành công. |
| `245` | `File Renamed` | Đổi tên file thành công. |
| `246` | `File Deleted` | Xóa file thành công. |
| `247` | `File Copied` | Sao chép file thành công. |
| `248` | `File Moved` | Di chuyển file thành công. |
| `249` | `Directory Listed` | Liệt kê nội dung thư mục thành công. |
| `250` | `Directory Changed` | Thay đổi thư mục hiện tại thành công. |
| `251` | `Current Directory Retrieved` | Lấy thư mục hiện tại thành công. |
| `252` | `File Upload Successful` | Upload file thành công. |
| `253` | `File Download Successful` | Download file thành công. |
| `525` | `File Not Found` | Không tìm thấy file. |
| `526` | `Directory Not Found` | Không tìm thấy thư mục. |
| `527` | `File Already Exists` | File đã tồn tại tại vị trí đích. |
| `528` | `Directory Already Exists` | Thư mục đã tồn tại tại vị trí đích. |
| `529` | `Invalid File Name` | Tên file không hợp lệ. |
| `530` | `Invalid Directory Name` | Tên thư mục không hợp lệ. |
| `531` | `Directory Not Empty` | Thư mục vẫn còn nội dung. |
| `532` | `Invalid Destination` | Thư mục đích không hợp lệ. |
| `533` | `File Access Denied` | Không có quyền truy cập file. |
| `534` | `Directory Access Denied` | Không có quyền truy cập thư mục. |
| `535` | `Not Group Owner` | Người dùng không phải trưởng nhóm. |
| `536` | `File Size Invalid` | Kích thước file không hợp lệ. |
| `537` | `Invalid File Type` | Loại đối tượng không hợp lệ. |

### 2.7. Response code cho truyền file

| Code | Message | Ý nghĩa |
|:---:|---|---|
| `260` | `Transfer Ready` | Server đã sẵn sàng truyền file. |
| `261` | `Transfer Started` | Bắt đầu truyền file. |
| `262` | `Transfer Complete` | Hoàn tất truyền file. |
| `263` | `Transfer Cancelled` | Hủy truyền file thành công. |
| `264` | `Passive Data Connection Ready` | Server đã mở listener và gửi endpoint cho Data Connection. |
| `400` | `Connection Interrupted` | Kết nối bị gián đoạn. |
| `401` | `Connection Timeout` | Kết nối bị timeout. |
| `402` | `Transfer Interrupted` | Quá trình truyền file bị gián đoạn. |
| `403` | `Server Temporarily Unavailable` | Server tạm thời không thể xử lý. |
| `404` | `Storage Temporarily Unavailable` | Bộ nhớ lưu trữ tạm thời không khả dụng. |
| `405` | `Connection Limit Reached` | Đã đạt giới hạn kết nối đồng thời. |
| `406` | `Transfer Timeout` | Quá thời gian truyền file. |
| `540` | `Insufficient Storage` | Không đủ dung lượng lưu trữ. |
| `541` | `Transfer Size Mismatch` | Kích thước dữ liệu không khớp. |
| `542` | `Transfer Permission Denied` | Không có quyền truyền file. |

### 2.8. Response code cho quản lý phiên

| Code | Message | Ý nghĩa |
|:---:|---|---|
| `450` | `Session Expired` | Phiên làm việc đã hết hạn. |
| `451` | `Session Not Found` | Không tìm thấy phiên làm việc. |
| `452` | `Session Invalid` | Phiên làm việc không hợp lệ. |

---

## 3. Định nghĩa các lệnh giao thức

### 3.1. Đăng ký tài khoản

**Request:**

```text
REGISTER <username> <password>
```

**Quy trình xử lý:**

1. Kiểm tra username và password đã được cung cấp đầy đủ chưa.
2. Kiểm tra username có trùng với `users.name` không.
3. Nếu chưa tồn tại, tạo tài khoản mới trong database.
4. Thông báo đăng ký thành công và yêu cầu người dùng đăng nhập.

**Trả về:**

- `210 Register Successful`: Đăng ký tài khoản thành công.
- `510 User Existed`: Username đã được sử dụng.
- `512 Username Missing`: Chưa cung cấp username.
- `513 Password Missing`: Chưa cung cấp password.
- `500 Server Error`: Lỗi Server.

### 3.2. Đăng nhập

**Request:**

```text
LOGIN <username> <password>
```

**Quy trình xử lý:**

1. Kiểm tra Session hiện tại đã đăng nhập chưa.
2. Kiểm tra username có tồn tại trong bảng `users` không.
3. Xác thực password.
4. Nếu thông tin chính xác, cập nhật `user_id` và `authenticated` trong Session.
5. Duy trì Session đến khi người dùng đăng xuất hoặc ngắt kết nối.

**Trả về:**

- `211 Login Successful`: Đăng nhập thành công.
- `511 Authentication Failed`: Username hoặc password không chính xác.
- `514 Already Authenticated`: Người dùng đã đăng nhập.
- `500 Server Error`: Lỗi Server.

### 3.3. Đăng xuất

**Request:**

```text
LOGOUT
```

**Quy trình xử lý:**

1. Kiểm tra Session hiện tại hợp lệ và người dùng đã đăng nhập.
2. Xóa thông tin người dùng khỏi Session.
3. Đặt `user_id = 0` và `authenticated = false`.
4. Đặt lại nhóm và thư mục hiện tại.

**Trả về:**

- `212 Logout Successful`: Đăng xuất thành công.
- `452 Session Invalid`: Session không hợp lệ.
- `500 Server Error`: Lỗi Server.

### 3.4. Lấy thông tin người dùng hiện tại

**Request:**

```text
WHOAMI
```

Lệnh này không nhận tham số. Server xác định người dùng từ Session đã xác thực, không nhận `user_id` từ Client.

**Quy trình xử lý:**

1. Kiểm tra Session hiện tại hợp lệ và người dùng đã đăng nhập.
2. Truy vấn thông tin tài khoản theo `user_id` lưu trong Session.
3. Gửi response header, sau đó gửi thông tin người dùng dưới dạng các dòng văn bản trên Control Connection.

**Response thành công:**

```text
213 User Information Retrieved\r\n
ID|123
Name|alice
```

Body gồm ID và tên người dùng theo đúng thứ tự trên. Mỗi dòng trong body kết thúc bằng `\r\n`.

**Trả về:**

- `213 User Information Retrieved <user_json>`: Lấy thông tin thành công.
- `515 User Not Authenticated`: Người dùng chưa đăng nhập.
- `452 Session Invalid`: Session không hợp lệ.
- `500 Server Error`: Lỗi Server.

### 3.5. Đổi username

**Request:**

```text
CHANGE_USERNAME <new_username>
```

**Quy trình xử lý:**

1. Kiểm tra Session hiện tại hợp lệ và người dùng đã đăng nhập.
2. Kiểm tra username mới đã được cung cấp và chưa được tài khoản khác sử dụng.
3. Cập nhật `users.name` cho `user_id` trong Session và trả username mới trong response body.

**Response thành công:**

```text
214 Username Changed\r\n
new_username\r\n
\r\n
```

**Trả về:**

- `214 Username Changed`: Đổi username thành công.
- `512 Username Missing`: Chưa cung cấp username.
- `516 Username Already Taken`: Username mới đã được sử dụng.
- `515 User Not Authenticated`: Người dùng chưa đăng nhập.
- `452 Session Invalid`: Session không hợp lệ.
- `500 Server Error`: Lỗi Server.

### 3.6. Đổi password

**Request:**

```text
CHANGE_PASSWORD <new_password>
```

**Quy trình xử lý:**

1. Kiểm tra Session hiện tại hợp lệ và người dùng đã đăng nhập.
2. Kiểm tra password mới đã được cung cấp.
3. Tạo password hash an toàn và cập nhật `users.password` cho `user_id` trong Session. Không đưa password hoặc password hash vào response.

**Response thành công:**

```text
215 Password Changed\r\n
```

**Trả về:**

- `215 Password Changed`: Đổi password thành công.
- `513 Password Missing`: Chưa cung cấp password.
- `515 User Not Authenticated`: Người dùng chưa đăng nhập.
- `452 Session Invalid`: Session không hợp lệ.
- `500 Server Error`: Lỗi Server.

### 3.7. Tạo nhóm chia sẻ

**Request:**

```text
GROUP_CREATE <group_name>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra tên nhóm đã được cung cấp chưa.
3. Tạo nhóm mới trong database.
4. Gán người tạo làm trưởng nhóm.
5. Thêm người tạo vào danh sách thành viên.
6. Tạo thư mục gốc dành riêng cho nhóm.

**Trả về:**

- `220 Creation Successful`: Tạo nhóm thành công.
- Response có thêm một dòng chứa `group_id` của nhóm vừa tạo.
- `550 Group Name Missing`: Chưa cung cấp tên nhóm.
- `500 Server Error`: Lỗi Server.

### 3.5. Liệt kê danh sách nhóm

**Request:**

```text
GROUP_LIST
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Truy vấn các nhóm mà người dùng là thành viên.
3. Trả về ID nhóm, tên nhóm, ID trưởng nhóm và thời gian tạo nhóm.

**Trả về:**

- `225 Group Listed`: Liệt kê thành công.
- `500 Server Error`: Lỗi Server.

### 3.5.1. Tìm kiếm nhóm

**Request:**

```text
SEARCH_GROUP <keyword>
```

**Trả về:**

- `229 Search Success`: Tìm kiếm thành công; mỗi dòng có dạng `group_id|name|owner_id|created_at`.
- `515 User Not Authenticated`: Session chưa đăng nhập.
- `500 Server Error`: Lỗi Server.

### 3.6. Lấy thông tin nhóm

**Request:**

```text
GROUP_INFO <group_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra nhóm có tồn tại không.
3. Kiểm tra người dùng có phải thành viên của nhóm không.
4. Truy vấn và trả về thông tin nhóm.

**Trả về:**

- `226 Group Information Retrieved`: Lấy thông tin thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `515 Group Access Denied`: Không có quyền truy cập.
- `500 Server Error`: Lỗi Server.

### 3.7. Liệt kê thành viên trong nhóm

**Request:**

```text
MEMBER_LIST <group_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra nhóm có tồn tại không.
3. Kiểm tra người dùng có phải thành viên của nhóm không.
4. Truy vấn danh sách thành viên.
5. Trả về ID, username và vai trò của từng thành viên.

**Trả về:**

- `230 Member Listed`: Liệt kê thành viên thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `515 Group Access Denied`: Không có quyền truy cập.
- `500 Server Error`: Lỗi Server.

### 3.8. Gửi yêu cầu tham gia nhóm

**Request:**

```text
GROUP_JOIN <group_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra nhóm có tồn tại không.
3. Kiểm tra người dùng đã là thành viên chưa.
4. Kiểm tra yêu cầu tham gia đang chờ đã tồn tại chưa.
5. Tạo yêu cầu với trạng thái `PENDING`.

**Trả về:**

- `221 Request Sent`: Gửi yêu cầu thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `552 Group Already Joined`: Đã là thành viên.
- `553 Group Request Existed`: Yêu cầu đã tồn tại.
- `500 Server Error`: Lỗi Server.

### 3.9. Liệt kê yêu cầu tham gia nhóm

**Request:**

```text
REQUEST_LIST <group_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra nhóm có tồn tại không.
3. Kiểm tra người dùng có phải trưởng nhóm không.
4. Truy vấn các yêu cầu có trạng thái `PENDING`.
5. Trả về danh sách yêu cầu.

**Trả về:**

- `231 Request Listed`: Liệt kê yêu cầu thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `516 Not Group Owner`: Không phải trưởng nhóm.
- `500 Server Error`: Lỗi Server.

### 3.10. Phê duyệt hoặc từ chối yêu cầu tham gia

**Request:**

```text
REQUEST_PROCESS <group_id> <user_id> <action>
```

Trong đó:

- UI gửi `group_id` trực tiếp trong command; không cần chọn hoặc lưu nhóm hiện tại trong Session để xử lý yêu cầu.
- `action = ACCEPT`: Chấp nhận yêu cầu.
- `action = REJECT`: Từ chối yêu cầu.

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra nhóm có tồn tại không.
3. Kiểm tra người dùng hiện tại có phải trưởng nhóm không.
4. Kiểm tra yêu cầu có tồn tại và đang ở trạng thái `PENDING` không.
5. Nếu `ACCEPT`, thêm người được yêu cầu vào nhóm.
6. Nếu `REJECT`, từ chối yêu cầu.
7. Cập nhật trạng thái thành `ACCEPTED` hoặc `REJECTED`.

**Trả về:**

- `223 Request Processed`: Xử lý yêu cầu thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `516 Not Group Owner`: Không phải trưởng nhóm.
- `517 Group Request Not Found`: Không tìm thấy yêu cầu.
- `500 Server Error`: Lỗi Server.

### 3.11. Mời người dùng tham gia nhóm

**Request:**

```text
INVITE <group_id> <user_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra nhóm có tồn tại không.
3. Kiểm tra người dùng hiện tại có phải trưởng nhóm không.
4. Kiểm tra người được mời có tồn tại không.
5. Kiểm tra người được mời đã là thành viên chưa.
6. Kiểm tra lời mời đang chờ đã tồn tại chưa.
7. Tạo lời mời với trạng thái `PENDING`.

**Trả về:**

- `222 Invite Sent`: Gửi lời mời thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `516 Not Group Owner`: Không phải trưởng nhóm.
- `552 Group Already Joined`: Người được mời đã là thành viên.
- `554 Group Invite Existed`: Lời mời đã tồn tại.
- `522 Cannot Invite Self`: Không thể tự mời chính mình.
- `500 Server Error`: Lỗi Server.

### 3.12. Liệt kê lời mời tham gia nhóm

**Request:**

```text
INVITE_LIST
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Truy vấn các lời mời có trạng thái `PENDING` gửi đến người dùng hiện tại.
3. Trả về ID nhóm và thông tin người mời.

**Trả về:**

- `232 Invite Listed`: Liệt kê lời mời thành công.
- `500 Server Error`: Lỗi Server.

### 3.13. Chấp nhận hoặc từ chối lời mời

**Request:**

```text
INVITE_PROCESS <group_id> <action>
```

Trong đó:

- `action = ACCEPT`: Chấp nhận lời mời.
- `action = REJECT`: Từ chối lời mời.

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra lời mời có tồn tại và thuộc về người dùng hiện tại không.
3. Kiểm tra lời mời đang ở trạng thái `PENDING`.
4. Nếu `ACCEPT`, thêm người dùng vào nhóm.
5. Nếu `REJECT`, từ chối lời mời.
6. Cập nhật trạng thái lời mời thành `ACCEPTED` hoặc `REJECTED`.

**Trả về:**

- `224 Invite Processed`: Xử lý lời mời thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `518 Group Invite Not Found`: Không tìm thấy lời mời.
- `500 Server Error`: Lỗi Server.

### 3.14. Rời nhóm

**Request:**

```text
GROUP_LEAVE <group_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra nhóm có tồn tại không.
3. Kiểm tra người dùng có phải thành viên không.
4. Kiểm tra người dùng có phải trưởng nhóm không.
5. Nếu không phải trưởng nhóm, xóa quan hệ thành viên khỏi nhóm.

**Trả về:**

- `227 Group Left`: Rời nhóm thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `520 Cannot Leave Owned Group`: Trưởng nhóm không thể rời nhóm.
- `515 Group Access Denied`: Không phải thành viên.
- `500 Server Error`: Lỗi Server.

### 3.15. Xóa thành viên khỏi nhóm

**Request:**

```text
GROUP_REMOVE <group_id> <user_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra nhóm có tồn tại không.
3. Kiểm tra người dùng hiện tại có phải trưởng nhóm không.
4. Kiểm tra thành viên cần xóa có thuộc nhóm không.
5. Kiểm tra thành viên cần xóa có phải trưởng nhóm không.
6. Xóa quan hệ thành viên khỏi nhóm.

**Trả về:**

- `228 Member Removed`: Xóa thành viên thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `516 Not Group Owner`: Không phải trưởng nhóm.
- `519 Group Member Not Found`: Không tìm thấy thành viên.
- `521 Cannot Remove Owner`: Không thể xóa trưởng nhóm.
- `500 Server Error`: Lỗi Server.

---

## 4. Quản lý thư mục

### 4.1. Lấy thư mục hiện tại

**Request:**

```text
PWD
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập và đã chọn nhóm chưa.
2. Lấy đường dẫn thư mục hiện tại từ Session.
3. Trả về đường dẫn để Client hiển thị. Đường dẫn này chỉ có mục đích hiển thị, không dùng để định danh thư mục trong các command khác.

**Trả về:**

- `251 Current Directory Retrieved`: Lấy thư mục hiện tại thành công.
- `500 Server Error`: Lỗi Server.

### 4.2. Thay đổi thư mục hiện tại

**Request:**

```text
CWD <directory_id>
```

Để chuyển về thư mục gốc của nhóm:

```text
CWD 0
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập và đã chọn nhóm hay chưa.
2. Nếu `directory_id = 0`, chuyển về thư mục gốc của nhóm hiện tại:
- Đặt `current_entry_id = 0`.
- Lấy đường dẫn thư mục gốc từ groups.dir_path và cập nhật current_dir.
3. Nếu `directory_id != 0`, truy vấn bảng entries để kiểm tra:
- Entry tồn tại.
- Entry thuộc nhóm hiện tại (group_id).
- Entry có `type = 'DIRECTORY'`.
4. Nếu entry hợp lệ, kiểm tra quyền truy cập của người dùng đối với thư mục đó.
Nếu tất cả điều kiện đều thỏa mãn, cập nhật `current_entry_id` và `current_dir` trong Session theo thư mục đích.

**Trả về:**

- `250 Directory Changed`: Thay đổi thư mục thành công.
- `526 Directory Not Found`: Không tìm thấy thư mục.
- `534 Directory Access Denied`: Không có quyền truy cập.
- `500 Server Error`: Lỗi Server.

### 4.3. Liệt kê nội dung thư mục

**Request:**

```text
LIST <group_id> <directory_id>
```

**Quy trình xử lý:**

1. Kiểm tra phiên đăng nhập và quyền thành viên của `group_id`.
2. Dùng `directory_id = 0` cho gốc nhóm. ID khác `0` phải là thư mục thuộc nhóm đó.
3. Trả danh sách trên Control Connection sau dòng `249 Directory Listed`. Mỗi entry dùng một dòng CRLF và danh sách kết thúc bằng dòng trống. Sắp thư mục trước file, rồi theo tên trong từng loại.

```text
id|name|type|size|uploaded_at|uploader_id
```

Mỗi entry trong danh sách nên có các trường:

| Trường | Ý nghĩa |
|---|---|
| `id` | ID của file hoặc thư mục. |
| `name` | Tên entry. |
| `type` | Loại entry: `FILE` hoặc `DIRECTORY`. |
| `size` | Số byte trên đĩa, bằng `0` với thư mục hoặc file thiếu. |
| `uploaded_at` | Thời điểm tạo/upload. |
| `uploader_id` | ID người tạo hoặc upload entry. |

**Trả về:**

- `249 Directory Listed`: Liệt kê thành công.
- `526 Directory Not Found`: Không tìm thấy thư mục.
- `515 Group Access Denied`: Không có quyền truy cập nhóm.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `500 Server Error`: Lỗi Server.

### 4.4. Tạo thư mục con

**Request:**

```text
MKDIR <group_id> <parent_directory_id> <directory_name>
```

Dùng `0` nếu tạo thư mục trong thư mục gốc:

```text
MKDIR <group_id> 0 <directory_name>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập.
2. Kiểm tra người dùng là thành viên của `group_id`.
3. Nếu `parent_directory_id != 0`, kiểm tra entry cha tồn tại, thuộc `group_id` và có `type = 'DIRECTORY'`.
4. Kiểm tra tên thư mục hợp lệ. Tên file và thư mục là một đối số, tối đa 255 byte, không có dấu cách, ký tự điều khiển, `/`, `\` hoặc `|`.
5. Kiểm tra tên đã được sử dụng trong cùng thư mục cha chưa.
6. Tạo entry mới với `type = 'DIRECTORY'`, `group_id` của nhóm và `parent_id` tương ứng (`NULL` nếu ID cha là `0`).
7. Tạo thư mục trong hệ thống lưu trữ và lưu `path` do Server quản lý.

**Trả về:**

- `240 Directory Created <id>`: Tạo thư mục thành công và trả ID mới.
- `526 Directory Not Found`: Không tìm thấy thư mục cha.
- `528 Directory Already Exists`: Thư mục đã tồn tại.
- `530 Invalid Directory Name`: Tên thư mục không hợp lệ.
- `515 Group Access Denied`: Không có quyền truy cập nhóm.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `500 Server Error`: Lỗi Server.

### 4.5. Đổi tên thư mục

**Request:**

```text
RENAME_DIR <directory_id> <new_name>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra entry tồn tại, thuộc nhóm hiện tại và có `type = 'DIRECTORY'`.
3. Kiểm tra người dùng có phải trưởng nhóm không.
4. Kiểm tra tên mới hợp lệ.
5. Kiểm tra tên mới chưa được sử dụng trong cùng thư mục cha.
6. Đổi tên thư mục.
7. Cập nhật `name` và `path` của thư mục cùng toàn bộ entry con.
8. Ghi log hoạt động.

**Trả về:**

- `241 Directory Renamed`: Đổi tên thành công.
- `526 Directory Not Found`: Không tìm thấy thư mục.
- `535 Not Group Owner`: Không phải trưởng nhóm.
- `530 Invalid Directory Name`: Tên thư mục không hợp lệ.
- `528 Directory Already Exists`: Tên mới đã tồn tại.
- `500 Server Error`: Lỗi Server.

### 4.6. Xóa thư mục

**Request:**

```text
RMDIR <directory_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra entry tồn tại, thuộc nhóm hiện tại và có `type = 'DIRECTORY'`.
3. Kiểm tra người dùng có phải trưởng nhóm không.
4. Xác định toàn bộ file và thư mục con bên trong thư mục cần xóa.
5. Xóa dữ liệu tương ứng khỏi hệ thống lưu trữ.
6. Xóa entry thư mục khỏi database. Các entry con được xóa theo `ON DELETE CASCADE`.
7. Ghi log hoạt động.

**Trả về:**

- `242 Directory Deleted`: Xóa thư mục thành công.
- `526 Directory Not Found`: Không tìm thấy thư mục.
- `535 Not Group Owner`: Không phải trưởng nhóm.
- `500 Server Error`: Lỗi Server.

### 4.7. Sao chép thư mục

**Request:**

```text
COPY_DIR <source_directory_id> <destination_directory_id>
```

- `source_directory_id`: ID thư mục nguồn.
- `destination_directory_id`: ID thư mục cha sẽ chứa bản sao.
- Dùng `0` nếu muốn sao chép vào thư mục gốc của nhóm.

Ví dụ:

```text
COPY_DIR 15 20
```

Sao chép thư mục ID `15` vào thư mục ID `20`.

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập và đã chọn nhóm chưa.
2. Kiểm tra thư mục nguồn tồn tại, thuộc nhóm hiện tại và có `type = 'DIRECTORY'`.
3. Kiểm tra thư mục đích tồn tại, thuộc cùng nhóm và có `type = 'DIRECTORY'`; hoặc bằng `0` nếu là thư mục gốc.
4. Kiểm tra quyền truy cập nguồn và đích.
5. Kiểm tra người dùng có phải trưởng nhóm không.
6. Kiểm tra thư mục đích không nằm bên trong thư mục nguồn.
7. Kiểm tra tên thư mục nguồn chưa tồn tại trong thư mục đích.
8. Sao chép toàn bộ cấu trúc thư mục và file con.
9. Tạo entry mới cho từng đối tượng được sao chép:
   - Mỗi entry nhận một `id` mới.
   - `parent_id` trỏ đến entry cha mới tương ứng.
   - `group_id` giữ nguyên.
   - `path` được Server tính lại theo vị trí mới.
   - `uploader_id` là ID người thực hiện sao chép.
10. Ghi log hoạt động.

**Trả về:**

- `243 Directory Copied`: Sao chép thành công.
- `526 Directory Not Found`: Không tìm thấy thư mục nguồn hoặc thư mục đích.
- `535 Not Group Owner`: Không phải trưởng nhóm.
- `528 Directory Already Exists`: Thư mục cùng tên đã tồn tại tại vị trí đích.
- `532 Invalid Destination`: Thư mục đích không hợp lệ, ví dụ nằm bên trong thư mục nguồn.
- `500 Server Error`: Lỗi Server.

### 4.8. Di chuyển thư mục

**Request:**

```text
MOVE_DIR <source_directory_id> <destination_directory_id>
```

- `source_directory_id`: ID thư mục cần di chuyển.
- `destination_directory_id`: ID thư mục cha mới.
- Dùng `0` nếu muốn di chuyển vào thư mục gốc của nhóm.

Ví dụ:

```text
MOVE_DIR 15 20
```

Di chuyển thư mục ID `15` vào thư mục ID `20`.

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập và đã chọn nhóm chưa.
2. Kiểm tra thư mục nguồn tồn tại, thuộc nhóm hiện tại và có `type = 'DIRECTORY'`.
3. Kiểm tra thư mục đích tồn tại, thuộc cùng nhóm và có `type = 'DIRECTORY'`; hoặc bằng `0` nếu là thư mục gốc.
4. Kiểm tra quyền truy cập nguồn và đích.
5. Kiểm tra người dùng có phải trưởng nhóm không.
6. Kiểm tra thư mục đích không nằm bên trong thư mục nguồn.
7. Kiểm tra tên thư mục nguồn chưa tồn tại trong thư mục đích.
8. Cập nhật `parent_id` của thư mục nguồn thành ID thư mục đích (`NULL` nếu ID đích là `0`).
9. Cập nhật `path` của thư mục nguồn và toàn bộ entry con theo vị trí mới.
10. Ghi log hoạt động.

**Trả về:**

- `244 Directory Moved`: Di chuyển thành công.
- `526 Directory Not Found`: Không tìm thấy thư mục nguồn hoặc thư mục đích.
- `535 Not Group Owner`: Không phải trưởng nhóm.
- `528 Directory Already Exists`: Thư mục cùng tên đã tồn tại tại vị trí đích.
- `532 Invalid Destination`: Thư mục đích không hợp lệ, ví dụ nằm bên trong thư mục nguồn.
- `500 Server Error`: Lỗi Server.

### 4.9. Quy ước ID và đường dẫn thư mục

- Client sử dụng `entry_id` để xác định file hoặc thư mục trong các command.
- `parent_id` trong database biểu diễn quan hệ cha-con.
- `path` là metadata do Server quản lý, không phải định danh mà Client gửi lên.
- `directory_id = 0` chỉ là giá trị quy ước của protocol để đại diện thư mục gốc; không phải ID thực trong bảng `entries`.
- Khi nhận ID bằng `0`, Server chuyển thành `parent_id = NULL` khi ghi database.
- COPY và MOVE chỉ thực hiện trong cùng một nhóm theo schema hiện tại, vì khóa ngoại `(parent_id, group_id)` yêu cầu entry cha và entry con cùng `group_id`.
- Khi copy, tất cả entry trong cây mới phải có ID mới và quan hệ `parent_id` mới.
- Khi move hoặc rename, Server phải cập nhật `path` của toàn bộ cây con để đồng bộ với vị trí mới.

---

## 5. Quản lý file

### 5.1. Upload file

**Request:**

```text
UPLOAD <group_id> <parent_id> <filename> <file_size>
```

`group_id` là group nhận file. `parent_id` là ID của entry thư mục nhận file; dùng `0` để upload trực tiếp vào thư mục gốc của group. Server kiểm tra người dùng là thành viên của `group_id` và parent thuộc group đó, đồng thời có type `DIRECTORY`. UI chịu trách nhiệm chọn group và thư mục người dùng đang xem.

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra người dùng là thành viên của `group_id`.
3. Kiểm tra tên file và kích thước file hợp lệ.
4. Kiểm tra parent thuộc `group_id` và có type `DIRECTORY` (hoặc là thư mục gốc của group đó khi `parent_id` bằng `0`).
5. Kiểm tra file cùng tên đã tồn tại trong parent chưa.
6. Server mở passive listener riêng cho transfer và gửi địa chỉ cùng port qua Control Connection.
7. Client kết nối đến địa chỉ và port đó. Server chấp nhận Data Connection rồi gửi `260 Transfer Ready` và `261 Transfer Started <size>` qua Control Connection.
8. Client truyền nội dung file qua Data Connection.
9. Server ghi dữ liệu theo từng buffer, không nạp toàn bộ file vào RAM.
10. Sau khi nhận đủ dữ liệu, tạo metadata file trong database.
11. Ghi log và trả kết quả trên Control Connection.

**Trả về:**

- `260 Transfer Ready`: Sẵn sàng nhận file.
- `264 Passive Data Connection Ready` kèm body sáu giá trị IP/port phân cách bằng `|`: Endpoint Data Connection riêng cho lệnh upload này.
- `261 Transfer Started <size>`: Bắt đầu upload đúng số byte đã thông báo.
- `252 File Upload Successful`: Upload thành công.
- `551 Group Not Found`: Không tìm thấy nhóm.
- `515 Group Access Denied`: Không có quyền truy cập nhóm.
- `527 File Already Exists`: File đã tồn tại.
- `536 File Size Invalid`: Kích thước file không hợp lệ.
- `404 Storage Temporarily Unavailable`: Storage tạm thời không khả dụng.
- `402 Transfer Interrupted`: Quá trình upload bị gián đoạn.
- `540 Insufficient Storage`: Dung lượng trống nhỏ hơn kích thước file cộng 16 MiB dự phòng, hoặc hết chỗ trong lúc ghi.
- `406 Transfer Timeout`: Hết 60 giây chờ kết nối hoặc chờ I/O trên Data Connection.
- `541 Transfer Size Mismatch`: Kích thước dữ liệu không khớp.
- `500 Server Error`: Lỗi Server.

### 5.2. Download file

**Request:**

```text
DOWNLOAD <entry_id>
```

`entry_id` là ID của file cần tải. Server tra cứu file theo ID trong group hiện tại; UI chịu trách nhiệm chỉ gửi ID của file người dùng đang xem.

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra file tồn tại và thuộc nhóm hiện tại.
3. Kiểm tra người dùng có quyền truy cập nhóm chứa file không.
4. Xác định kích thước file.
5. Server mở passive listener riêng cho transfer và gửi địa chỉ cùng port qua Control Connection.
6. Client kết nối đến địa chỉ và port đó. Server chấp nhận Data Connection rồi gửi `260 Transfer Ready` và `261 Transfer Started <size>` qua Control Connection.
7. Server truyền nội dung file qua Data Connection.
8. Sau khi truyền hoàn tất, gửi kết quả qua Control Connection và ghi log.

**Trả về:**

- `260 Transfer Ready`: Sẵn sàng gửi file.
- `264 Passive Data Connection Ready` kèm body sáu giá trị IP/port phân cách bằng `|`: Endpoint Data Connection riêng cho lệnh download này.
- `261 Transfer Started <size>`: Bắt đầu download đúng số byte đã thông báo trên Data Connection.
- `253 File Download Successful`: Download thành công.
- `525 File Not Found`: Không tìm thấy file.
- `515 Group Access Denied`: Không có quyền truy cập nhóm.
- `402 Transfer Interrupted`: Quá trình download bị gián đoạn.
- `406 Transfer Timeout`: Hết 60 giây chờ kết nối hoặc chờ I/O trên Data Connection.
- `500 Server Error`: Lỗi Server.

### 5.3. Đổi tên file

**Request:**

```text
RENAME <file_id> <new_name>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra file tồn tại và thuộc nhóm hiện tại.
3. Kiểm tra người dùng có phải trưởng nhóm chứa file không.
4. Kiểm tra tên file mới hợp lệ.
5. Kiểm tra tên mới chưa được sử dụng trong cùng thư mục cha.
6. Đổi tên file và cập nhật metadata, bao gồm `path`.

**Trả về:**

- `245 File Renamed`: Đổi tên thành công.
- `525 File Not Found`: Không tìm thấy file.
- `535 Not Group Owner`: Không phải trưởng nhóm.
- `529 Invalid File Name`: Tên file không hợp lệ.
- `527 File Already Exists`: Tên file mới đã tồn tại.
- `500 Server Error`: Lỗi Server.

### 5.4. Xóa file

**Request:**

```text
DELETE <file_id>
```

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra file tồn tại và thuộc nhóm hiện tại.
3. Kiểm tra người dùng có phải trưởng nhóm chứa file không.
4. Xóa file khỏi hệ thống lưu trữ.
5. Xóa metadata file trong database.
6. Ghi log hoạt động.

**Trả về:**

- `246 File Deleted`: Xóa file thành công.
- `525 File Not Found`: Không tìm thấy file.
- `535 Not Group Owner`: Không phải trưởng nhóm.
- `500 Server Error`: Lỗi Server.

### 5.5. Sao chép file

**Request:**

```text
COPY <file_id> <destination_directory_id>
```

Dùng `0` làm `destination_directory_id` nếu muốn sao chép vào thư mục gốc của nhóm.

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra file nguồn tồn tại và thuộc nhóm hiện tại.
3. Kiểm tra thư mục đích tồn tại, thuộc cùng nhóm và có `type = 'DIRECTORY'`; hoặc là `0`.
4. Kiểm tra quyền truy cập nguồn và đích.
5. Kiểm tra người dùng có phải trưởng nhóm không.
6. Kiểm tra tên file tại thư mục đích chưa bị trùng.
7. Sao chép nội dung file và tạo metadata mới với `id` mới, `parent_id` là thư mục đích và `path` được tính lại.
8. Ghi log hoạt động.

**Trả về:**

- `247 File Copied`: Sao chép thành công.
- `525 File Not Found`: Không tìm thấy file nguồn.
- `526 Directory Not Found`: Không tìm thấy thư mục đích.
- `527 File Already Exists`: File đã tồn tại tại vị trí đích.
- `535 Not Group Owner`: Không đủ quyền sao chép.
- `500 Server Error`: Lỗi Server.

### 5.6. Di chuyển file

**Request:**

```text
MOVE <file_id> <destination_directory_id>
```

Dùng `0` làm `destination_directory_id` nếu muốn di chuyển vào thư mục gốc của nhóm.

**Quy trình xử lý:**

1. Kiểm tra người dùng đã đăng nhập chưa.
2. Kiểm tra file nguồn tồn tại và thuộc nhóm hiện tại.
3. Kiểm tra thư mục đích tồn tại, thuộc cùng nhóm và có `type = 'DIRECTORY'`; hoặc là `0`.
4. Kiểm tra quyền truy cập nguồn và đích.
5. Kiểm tra người dùng có phải trưởng nhóm không.
6. Kiểm tra tên file tại thư mục đích chưa bị trùng.
7. Cập nhật `parent_id` của file thành ID thư mục đích (`NULL` nếu ID đích là `0`) và cập nhật `path`.
8. Ghi log hoạt động.

**Trả về:**

- `248 File Moved`: Di chuyển thành công.
- `525 File Not Found`: Không tìm thấy file nguồn.
- `526 Directory Not Found`: Không tìm thấy thư mục đích.
- `527 File Already Exists`: File đã tồn tại tại vị trí đích.
- `535 Not Group Owner`: Không đủ quyền di chuyển.
- `500 Server Error`: Lỗi Server.

---

## 6. Ngắt kết nối

### 6.1. Thoát khỏi Server

**Request:**

```text
QUIT
```

**Quy trình xử lý:**

1. Kiểm tra Session hiện tại.
2. Đóng Data Connection nếu đang tồn tại.
3. Đóng Control Connection.
4. Xóa Session khỏi linked list.
5. Giải phóng bộ nhớ của Session.

**Trả về:**

- `201 User Disconnected`: Ngắt kết nối thành công.

---

## 7. Quy định về quyền truy cập

Tất cả thao tác truy cập tài nguyên đều phải được kiểm tra tại Server.

| Chức năng | Trưởng nhóm | Thành viên |
|---|:---:|:---:|
| Xem danh sách file | Có | Có |
| Download file | Có | Có |
| Upload file | Có | Có |
| Tạo thư mục con | Có | Có |
| Đổi tên file | Có | Không |
| Xóa file | Có | Không |
| Copy file | Có | Không |
| Move file | Có | Không |
| Đổi tên thư mục | Có | Không |
| Xóa thư mục | Có | Không |
| Copy thư mục | Có | Không |
| Move thư mục | Có | Không |
| Xem danh sách thành viên | Có | Có |
| Mời thành viên | Có | Không |
| Phê duyệt yêu cầu tham gia | Có | Không |
| Xóa thành viên | Có | Không |

**Lưu ý:** Quyền copy và move được giới hạn cho trưởng nhóm trong thiết kế này để tránh thành viên tự ý thay đổi cấu trúc chia sẻ. Đây là quyết định thiết kế bổ sung vì yêu cầu ban đầu chưa chỉ rõ quyền đối với hai thao tác này.

---

## 8. Quy định về truyền dữ liệu

### 8.1. Control Connection

- Sử dụng TCP để truyền command và response.
- Command kết thúc bằng `\r\n`.
- Server phải xử lý dữ liệu theo luồng; không giả định một lần `recv()` sẽ nhận đủ một command.
- Mỗi Session có một Control Connection riêng.

### 8.2. Data Connection

Mỗi `UPLOAD` hoặc `DOWNLOAD` thiết lập Data Connection riêng. Sau khi nhận transfer command, Server mở listener tạm thời và gửi endpoint qua Control Connection.

**Response:**

```text
264 Passive Data Connection Ready\r\n
h1|h2|h3|h4|p1|p2\r\n
\r\n
```

Client kết nối đến địa chỉ IP và port do Server cung cấp trước khi bắt đầu truyền file.

Port được xác định bằng:

```text
port = p1 * 256 + p2
```

Data Connection chỉ mang đúng số byte của file, không có CRLF ở cuối. Server đóng Data Connection trước khi gửi kết quả qua Control Connection.

### 8.3. Truyền file có kích thước lớn

- Client gửi tên file và kích thước file trước khi truyền.
- Server xác nhận đã sẵn sàng nhận file.
- Client truyền dữ liệu theo từng buffer.
- Server ghi từng buffer trực tiếp xuống ổ đĩa.
- Không cấp phát vùng nhớ có kích thước bằng toàn bộ file.
- Sau khi nhận đủ dữ liệu, Server kiểm tra kích thước và hoàn tất thao tác.
- Nếu kết nối bị ngắt, Server đóng file và xử lý dữ liệu upload chưa hoàn tất theo chính sách đã định.

**Ví dụ:**

```text
Client -> Server (Control Connection):
UPLOAD 4 0 report.pdf 104857600

Server -> Client (Control Connection):
264 Passive Data Connection Ready
127|0|0|1|195|80


Client -> Server (Data Connection):
[Client connects to port 50000]

Server -> Client (Control Connection):
260 Transfer Ready

Server -> Client (Control Connection):
261 Transfer Started 104857600

Client -> Server (Data Connection):
[Binary Data - 104857600 bytes]

Server -> Client (Control Connection):
252 File Upload Successful
```

---

## 9. Ghi log hoạt động

Server ghi lại các hoạt động quan trọng của người dùng:

- Đăng ký và đăng nhập.
- Tạo nhóm.
- Gửi yêu cầu tham gia nhóm.
- Chấp nhận hoặc từ chối yêu cầu.
- Mời thành viên.
- Rời nhóm hoặc xóa thành viên.
- Upload và download file.
- Tạo, đổi tên, xóa, copy và move thư mục.
- Đổi tên, xóa, copy và move file.

Thông tin log tối thiểu:

| Thuộc tính | Ý nghĩa |
|---|---|
| `user_id` | Người thực hiện thao tác. |
| `action` | Loại thao tác. |
| `target_id` | ID đối tượng bị tác động. |
| `group_id` | Nhóm liên quan. |
| `created_at` | Thời gian thực hiện. |
| `status` | Kết quả thao tác. |

Log được ghi phía Server; Client không được tự gửi log thay cho Server.

---

## 10. Quy ước triển khai

1. Mỗi Control Connection được quản lý bởi một Session riêng trong linked list.
2. Chỉ Session đã xác thực mới được sử dụng chức năng quản lý nhóm và file.
3. Mỗi request phải được kiểm tra quyền truy cập trước khi thực hiện.
4. Mọi thao tác thay đổi dữ liệu phải được ghi log sau khi hoàn thành.
5. Server phải kiểm tra đường dẫn nội bộ để ngăn truy cập ra ngoài thư mục lưu trữ của ứng dụng.
6. File được truyền dưới dạng binary data, không xử lý như chuỗi ký tự.
7. Upload và download phải hỗ trợ file lớn bằng cách truyền dữ liệu theo từng buffer.
8. Server không được tin tưởng `user_id` do Client gửi lên. Danh tính phải được lấy từ Session đã xác thực.
9. Các thao tác database và filesystem phải xử lý lỗi nhất quán, tránh metadata và file thực tế bị lệch nhau.
10. Khi Client ngắt kết nối bất thường, Server phải giải phóng Session và các tài nguyên liên quan.
11. Các command thao tác thư mục sử dụng ID entry; không nhận `path` từ Client để định danh thư mục.
12. Các thao tác copy/move thư mục phải cập nhật đầy đủ cây entry và metadata liên quan.

