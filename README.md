# UniKey cho Linux

[English](README.en.md) · [Cài đặt](docs/cai-dat.md) · [Cách gõ dấu](docs/go-tieng-viet.md) · [Xử lý lỗi](docs/go-tieng-viet.md#khi-gặp-lỗi)

Đây là bản do qduc phát triển độc lập từ [fcitx5-unikey](https://github.com/fcitx/fcitx5-unikey), bộ gõ tiếng Việt cho Fcitx 5. Bạn có thể dùng Telex, VNI hoặc VIQR.

So với bản gốc, bản này bổ sung hai tùy chọn trên các ứng dụng hỗ trợ.

- **Gõ trực tiếp** giúp trình duyệt nhận chữ và hiện gợi ý tìm kiếm ngay khi bạn đang gõ dở một từ.
- **Sửa dấu trên từ đã gõ** cho phép bạn đặt con trỏ sau một từ để đổi dấu. Ví dụ, với VNI, đặt con trỏ sau **má** rồi bấm `2` để đổi thành **mà**.

Mặc định cả hai tùy chọn này đều tắt. [Cách bật và tắt từng tùy chọn](docs/go-tieng-viet.md#tùy-chọn-gõ).

## Cài đặt

**UniKey (qduc)** hoạt động trên Fcitx 5 và có thể cài song song với bản UniKey có sẵn của hệ điều hành. Các gói dưới đây đang được thử nghiệm trên máy Intel hoặc AMD 64 bit. Hiện dự án chưa có bản phát hành chính thức.

| Hệ điều hành | Cách cài UniKey (qduc) |
| --- | --- |
| Fedora 44, 45 | [Gói RPM cho Fedora](docs/cai-dat.md#fedora) |
| Arch Linux | [Gói pacman](docs/cai-dat.md#arch-linux) |
| Ubuntu 26.04 | [Gói DEB cho Ubuntu](docs/cai-dat.md#ubuntu) |

Nếu chỉ cần gõ tiếng Việt thông thường, bạn có thể [dùng UniKey có sẵn trong Ubuntu](docs/cai-dat.md#cài-bộ-gõ-trên-ubuntu). Nếu chưa có tệp cài đặt, xem [cách tạo gói UniKey (qduc)](packaging/README.md) (tiếng Anh).

## Gõ thử

Mở **Thiết lập UniKey (qduc)** và bấm **Bật UniKey (qduc)**. Nếu dùng bản của Ubuntu, [chọn Unikey trong Fcitx 5](docs/cai-dat.md#thêm-unikey-vào-danh-sách-bộ-gõ). Mở một ứng dụng ghi chú (hoặc trình soạn thảo bất kỳ) và gõ theo kiểu bạn quen dùng. Mặc định là Telex.

| Kiểu gõ | Phím cần gõ | Kết quả |
| --- | --- | --- |
| Telex | `Chaof car nhaf` | Chào cả nhà |
| VNI | `Chao2 ca3 nha2` | Chào cả nhà |

Nếu chữ vẫn không có dấu, thử **Ctrl + phím cách** để chuyển bộ gõ rồi gõ lại. Bạn cũng có thể [đổi giữa Telex và VNI](docs/go-tieng-viet.md#đổi-giữa-telex-và-vni).

Khi đang gõ một từ, bấm **Shift + phím cách** để khôi phục các phím vừa gõ và thêm khoảng trắng. Ví dụ, nếu Telex đổi `as` thành **á**, tổ hợp này sẽ trả lại **as** kèm một khoảng trắng.

## Tài liệu kỹ thuật

[Biên dịch và cài đặt](docs/building.md) · [Sơ đồ hoạt động](docs/architecture.md) · [Kết quả thử nghiệm](docs/compatibility-results.md) · [Hạn chế đã biết](KNOWN_ISSUES.md)

Dự án sử dụng giấy phép GPL phiên bản 2 trở lên. Xem thêm [thông tin về giấy phép của UniKey](README.en.md#license).
