# Cách gõ tiếng Việt

[← Trang chính](../README.md) · [Cài và bật UniKey](cai-dat.md)

## Đổi giữa Telex và VNI

Với gói **UniKey (qduc)**, mở **Thiết lập UniKey (qduc)**, chọn kiểu gõ rồi bấm **Bật và gõ thử**. Với bản **Unikey** của Ubuntu, làm theo các bước dưới đây.

1. Mở danh sách ứng dụng trên máy, tìm **Cấu Hình Fcitx 5** (Fcitx 5 Configuration). Nếu có biểu tượng bàn phím của Fcitx trên thanh công cụ, bạn cũng có thể bấm chuột phải vào đó và chọn **Configure** (Cấu hình).
2. Chọn **Unikey** trong danh sách bộ gõ đang dùng, rồi bấm nút có hình bánh răng. [Chưa thấy Unikey?](cai-dat.md#thêm-unikey-vào-danh-sách-bộ-gõ)
3. Ở **Phương Thức Nhập** (Input Method), chọn **Telex** để gõ dấu bằng chữ hoặc **VNI** để gõ dấu bằng số. Giữ **Bảng Mã** (Output Charset) là **Unicode**.
4. Bấm **OK** để lưu. Mở ứng dụng ghi chú hoặc ô nhập chữ bất kỳ, thử gõ `tieengs Vieetj` với Telex hoặc `tie6ng1 Vie6t5` với VNI. Bạn sẽ thấy **tiếng Việt**.

## Bảng gõ dấu

Gõ từ trước rồi thêm dấu ở cuối. Ví dụ, với Telex, gõ `ca` rồi bấm `s` để được **cá**.

| Muốn viết | Telex | VNI |
| --- | --- | --- |
| cá · sắc | `cas` | `ca1` |
| cà · huyền | `caf` | `ca2` |
| cả · hỏi | `car` | `ca3` |
| mã · ngã | `max` | `ma4` |
| mạ · nặng | `maj` | `ma5` |
| ă | `aw` | `a8` |
| â | `aa` | `a6` |
| ê | `ee` | `e6` |
| ô | `oo` | `o6` |
| ơ | `ow` | `o7` |
| ư | `uw` | `u7` |
| đ | `dd` | `d9` |

Để khôi phục các phím vừa gõ khi chưa kết thúc từ, bấm rồi thả **Shift bên trái**, sau đó bấm rồi thả **Shift bên phải**. Nếu muốn thêm luôn một khoảng trắng, dùng **Shift + phím cách**.

## Tùy chọn gõ

Trong **Cấu Hình Fcitx 5**, chọn **UniKey (qduc)** (hoặc **Unikey** nếu đã biên dịch thủ công) rồi bấm nút có hình bánh răng. Hãy thử từng tùy chọn một, bấm **OK** sau mỗi lần thay đổi.

- **Gõ trực tiếp.** Bật **Immediate Commit Mode**. Thử gõ vài chữ vào thanh địa chỉ. Trình duyệt có thể nhận chữ ngay cả khi bạn chưa bấm phím cách. Việc có hiện gợi ý hay không vẫn tùy thuộc vào trình duyệt.
- **Sửa dấu trên từ đã gõ.** Tắt **Immediate Commit Mode**, rồi bật **Cho phép sửa từ đã gõ (thử nghiệm)** (Allow to modify surrounding text). Trong ứng dụng ghi chú, dùng VNI gõ `ma1` rồi bấm phím cách. Bấm mũi tên trái một lần để con trỏ nằm sát sau chữ **á**. Bấm `2`. Nếu ứng dụng hỗ trợ, **má** sẽ thành **mà**.

Nếu không thấy **Immediate Commit Mode**, có thể bạn đang dùng bản có sẵn trên hệ điều hành. Cả hai tùy chọn đều có thể để tắt khi gõ bình thường.

## Khi gặp lỗi

| Bạn thấy gì? | Thử cách này |
| --- | --- |
| Gõ `cas` vẫn ra `cas` | Chọn **Unikey** từ biểu tượng bộ gõ, kiểm tra đang chọn **Telex**. Nếu đang dùng VNI, hãy gõ `ca1`. |
| Bấm Ctrl + phím cách nhưng không đổi được | Chọn bộ gõ bằng chuột. Trong **Fcitx 5 Configuration**, xem **Global Options** → **Trigger Input Method** để biết phím tắt trên máy. |
| Chữ có gạch dưới | Đây là từ đang gõ. Bấm phím cách để kết thúc từ. |
| Bị lặp chữ, chẳng hạn `mámà`, hoặc thấy `má2` | Tắt cả hai tùy chọn ở [phần trên](#tùy-chọn-gõ), bấm **OK**, xóa từ sai rồi gõ lại. |
| Gõ được trong ghi chú nhưng không gõ được trong một ứng dụng | Lưu nội dung đang làm, mở lại ứng dụng, tắt cả hai tùy chọn trên rồi thử lại. Nếu đang cần gửi ngay, gõ trong ứng dụng ghi chú rồi sao chép sang. |
| Muốn dùng lại bộ gõ trước đây | [Làm theo cách quay lại tương ứng với cách đã cài](cai-dat.md#quay-lại-bản-cũ). |

Nếu vẫn gặp lỗi, bạn có thể [báo lỗi bằng tiếng Việt](https://github.com/qduc/fcitx5-unikey/issues/new). Hãy ghi tên ứng dụng, kiểu gõ, các phím đã bấm và chữ hiện ra. Ví dụ “Trong Firefox, tôi dùng VNI, gõ ca1 nhưng vẫn thấy ca1”. Nên dùng câu ví dụ thay vì nội dung thật, tránh gửi mật khẩu hoặc thông tin riêng tư.
