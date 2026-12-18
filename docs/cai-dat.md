# Cài và bật UniKey trên Linux

[← Trang chính](../README.md) · [Chọn Telex hoặc VNI](go-tieng-viet.md) · [Quay lại bản cũ](#quay-lại-bản-cũ)

[Fedora](#fedora) · [Arch Linux](#arch-linux) · [Ubuntu](#ubuntu) · [Bật và gõ thử](#bật-và-gõ-thử) · [Gỡ UniKey (qduc)](#gỡ-unikey-qduc)

## Cài UniKey (qduc)

[Tải gói cho hệ điều hành của bạn](https://github.com/qduc/fcitx5-unikey/releases/latest) trong mục **Assets**. Nếu đã có UniKey, bạn có thể giữ lại và chuyển qua lại giữa hai bộ gõ. Các gói này dành cho máy Intel hoặc AMD 64 bit. Chỉ cài tệp từ nguồn bạn tin cậy.

### Fedora

Chọn tệp `.rpm` có chữ `fc44` cho Fedora 44 hoặc `fc45` cho Fedora 45. Mở tệp bằng **Software** hoặc **Discover** rồi chọn **Cài đặt** (Install). Đừng dùng tệp có chữ `debuginfo`, `debugsource` hoặc đuôi `.src.rpm`.

Nếu dùng Terminal, mở thư mục chứa gói và chạy lệnh sau trên Fedora 45. Với Fedora 44, thay `fc45` bằng `fc44`.

```bash
sudo dnf install ./fcitx5-unikey-qduc-[0-9]*.fc45.x86_64.rpm
```

Sau đó, xem bước [bật và gõ thử](#bật-và-gõ-thử). Nếu Fedora báo xung đột phiên bản Qt, hãy chờ bản cập nhật phù hợp của `fcitx5-qt6`. Tránh hạ phiên bản Qt của hệ thống.

### Arch Linux

Gói Arch chưa có trên AUR. Nếu đã có tệp `.pkg.tar.zst`, mở Terminal trong thư mục chứa đúng một tệp gói và chạy lệnh sau:

```bash
sudo pacman -U ./fcitx5-unikey-qduc-[0-9]*-x86_64.pkg.tar.zst
```

Sau đó [bật và gõ thử](#bật-và-gõ-thử). Nếu muốn tự tạo gói, xem [hướng dẫn cho Arch](../packaging/README.md#arch-linux).

### Ubuntu

Trên Ubuntu 26.04, bấm đúp vào tệp `fcitx5-unikey-qduc_…_amd64.deb` rồi chọn **Cài đặt** (Install). Nếu máy mở trình giải nén, bấm chuột phải vào tệp và chọn mở bằng **App Center**.

Nếu chỉ cần bộ gõ thông thường, bạn có thể [cài UniKey từ kho phần mềm Ubuntu](#cài-bộ-gõ-trên-ubuntu).

### Bật và gõ thử

Mở **Thiết lập UniKey (qduc)** trong danh sách ứng dụng. Nếu đã thấy ô **Kiểu gõ**, bạn có thể bỏ qua bảng này. Nếu Fcitx 5 chưa nhận bản vừa cài, hãy lưu công việc, đăng xuất và đăng nhập lại.

Khi thấy **Fcitx 5 chưa chạy**, hãy ghi lại lựa chọn hiện tại trước khi đổi. Việc chuyển từ IBus sang Fcitx 5 có thể ảnh hưởng đến các bộ gõ khác bạn đang dùng.

| Nếu thấy nút | Cách làm |
| --- | --- |
| **Mở Bàn phím ảo** trên KDE Plasma dùng Wayland | Chọn **Fcitx 5** hoặc **Fcitx 5 Wayland Launcher** rồi bấm **Apply** (Áp dụng). |
| **Hướng dẫn Fcitx 5 trên GNOME** | Xem hướng dẫn trước khi thay đổi. Nếu muốn giữ IBus, bạn có thể đóng cửa sổ mà không đổi gì. |
| **Mở Input Method Selector** trên Fedora dùng X11 | Chọn Fcitx 5, lưu công việc, đăng xuất rồi đăng nhập lại. |
| **Mở Input Method (im-config)** trên Ubuntu | Chọn **fcitx5**, xác nhận, đăng xuất rồi đăng nhập lại. |
| **Fcitx5 trên ArchWiki** hoặc nút hướng dẫn khác | Làm theo hướng dẫn cho môi trường đang dùng. Các trang này viết bằng tiếng Anh. |

**Nếu chỉ muốn thử trong phiên hiện tại trên Fedora 45 GNOME Wayland:** Lưu công việc trước. Khi thấy **Fcitx 5 chưa chạy**, bạn có thể chạy `fcitx5 -r` trong Terminal, không dùng `sudo`. Lệnh này có thể thay IBus trong phiên đang dùng. Giữ Terminal mở trong lúc thử. Nếu muốn giữ IBus, đừng chạy lệnh này. Trên Fedora Workstation 45 dùng thiết lập mặc định, đăng xuất rồi đăng nhập lại sẽ đưa bạn về IBus. Muốn dùng Fcitx 5 sau mỗi lần đăng nhập, xem **Hướng dẫn Fcitx 5 trên GNOME**. Cài gói và chọn kiểu gõ không tự bật Fcitx 5 khi đăng nhập.

1. Khi Fcitx 5 đã chạy, mở lại **Thiết lập UniKey (qduc)** hoặc bấm **Kiểm tra lại**.
2. Chọn **Telex**, **VNI** hoặc **VIQR**, rồi bấm **Bật UniKey (qduc)**. Nếu đã thêm từ trước, bấm **Bật và gõ thử**.
3. Trong ô gõ thử, gõ `cas` với Telex, `ca1` với VNI hoặc `ca'` với VIQR rồi bấm phím cách. Kết quả là **cá**.
4. Mở ứng dụng thường dùng, chọn **UniKey (qduc)** trong menu bộ gõ và thử lại.

![Cửa sổ UniKey (qduc) sau khi gõ ca1 bằng VNI](images/unikey-qduc.png)

### Gỡ UniKey (qduc)

Mở **Thiết lập UniKey (qduc)** và bấm **Gỡ khỏi nhóm bàn phím**. Thao tác này chỉ gỡ UniKey (qduc) khỏi nhóm bàn phím hiện tại. Nếu muốn xóa gói phần mềm, dùng trình quản lý phần mềm hoặc chạy lệnh tương ứng.

| Hệ điều hành | Lệnh gỡ |
| --- | --- |
| Fedora | `sudo dnf remove fcitx5-unikey-qduc` |
| Arch Linux | `sudo pacman -R fcitx5-unikey-qduc` |
| Ubuntu | `sudo apt remove fcitx5-unikey-qduc` |

Nếu đã đổi bộ gõ của hệ thống, mở lại phần cài đặt đã dùng và chọn mục cũ trước khi đăng xuất và đăng nhập lại.

## Thêm Unikey vào danh sách bộ gõ

1. Trong **Cấu Hình Fcitx 5**, nhìn danh sách bộ gõ đang dùng. Nếu đã thấy **Unikey** ở đó, sang bước 4.
2. Tìm **Unikey** ở danh sách bộ gõ có thể thêm. Nếu có ô **Only Show Current Language** (chỉ hiện ngôn ngữ đang dùng), bỏ chọn để thấy cả tiếng Việt. Một số giao diện có nút **+** để mở danh sách này.
3. Chọn **Unikey** rồi bấm mũi tên chuyển sang danh sách đang dùng. Giữ lại bàn phím hiện có để còn chuyển về gõ không dấu. Bấm **Apply** (Áp dụng) hoặc **OK**.
4. Mở một ứng dụng ghi chú hoặc ô nhập chữ bất kỳ. Bấm vào vùng viết, chọn **Unikey** từ biểu tượng bàn phím của Fcitx hoặc thử **Ctrl + phím cách**.
5. Gõ `cas` rồi bấm phím cách. Với Telex, kết quả là **cá**. Nếu quen gõ `ca1`, hãy [chọn VNI](go-tieng-viet.md#đổi-giữa-telex-và-vni).

Không có **Unikey** trong cả hai danh sách? Máy có thể đã có Fcitx 5 nhưng còn thiếu gói **fcitx5-unikey**.

## Cài bộ gõ trên Ubuntu

Đây là cách cài **UniKey có sẵn trong kho phần mềm Ubuntu**. Bản này đủ để gõ tiếng Việt thông thường và là bước chuẩn bị để dùng phiên bản của dự án. Nếu không chắc máy dùng phiên bản nào, mở **Cài đặt** (Settings), tìm **Giới thiệu** (About) và xem tên hệ điều hành.

1. Mở ứng dụng **Terminal** bằng cách bấm cùng lúc **Ctrl + Alt + T**.
2. Sao chép cả dòng dưới đây. Trong Terminal, bấm **Ctrl + Shift + V** để dán, rồi bấm **Enter**.

   ```bash
   sudo apt update && sudo apt install fcitx5 fcitx5-unikey fcitx5-config-qt im-config
   ```

3. Nếu máy hỏi mật khẩu, nhập mật khẩu đăng nhập máy rồi bấm **Enter**. Khi gõ, màn hình không hiện dấu sao, điều này là bình thường. Kiểm tra danh sách gói trước khi đồng ý. Nếu máy báo sẽ gỡ phần mềm bạn đang dùng, hãy dừng lại.
4. Khi máy chạy xong, gõ `im-config` rồi bấm **Enter**. Ghi lại lựa chọn hiện tại để sau này có thể đổi lại nếu cần. Chọn **OK**, đồng ý thay đổi nếu được hỏi, chọn **fcitx5** rồi xác nhận.
5. **Lưu tài liệu đang mở**, đăng xuất khỏi tài khoản rồi đăng nhập lại.
6. [Thêm Unikey và thử gõ chữ cá](#thêm-unikey-vào-danh-sách-bộ-gõ).

Nếu máy báo không tìm thấy gói, hãy kiểm tra kết nối mạng và xem kho **Universe** đã được bật trong **Software & Updates** chưa. [Gói UniKey của Ubuntu](https://packages.ubuntu.com/noble/fcitx5-unikey) có trong kho này.

### Nếu máy dùng hệ điều hành Linux khác

Tìm **fcitx5-unikey** trong trình quản lý phần mềm của máy. Nếu dùng KDE Plasma trên Wayland, mở **System Settings** → **Virtual Keyboard**, chọn **Fcitx 5** và áp dụng. Xem thêm [hướng dẫn thiết lập Fcitx 5 theo từng hệ thống](https://fcitx-im.org/wiki/Setup_Fcitx_5) (tiếng Anh).

## Cài phiên bản của dự án

**Cách biên dịch thủ công.** Cách này thay thế bộ gõ Unikey trong tài khoản của bạn. Nếu đã cài gói UniKey (qduc) ở trên, hãy bỏ qua phần này.

Hướng dẫn này dành cho máy chạy **Ubuntu 26.04** đã gõ được tiếng Việt bằng UniKey trên Fcitx 5. Bạn sẽ biên dịch bộ gõ từ mã nguồn và cài riêng cho tài khoản đang dùng. **Giữ lại gói UniKey của Ubuntu** để có thể quay lại bản cũ.

1. Mở Terminal và chạy `fcitx5 --version`. Cần phiên bản **5.1.13 trở lên**. Nếu phiên bản thấp hơn, chẳng hạn **5.1.7**, hãy tiếp tục dùng bản của Ubuntu.
2. Cài các công cụ cần thiết bằng cách sao chép dòng sau, dán bằng **Ctrl + Shift + V** rồi bấm **Enter**.

   ```bash
   sudo apt install git build-essential cmake extra-cmake-modules gettext pkg-config libfcitx5core-dev libfcitx5utils-dev fcitx5-modules-dev
   ```

3. Sao chép **cả khối** sau vào Terminal. Máy sẽ tải mã nguồn của dự án vào thư mục `unikey-cai-tien` trong thư mục cá nhân, biên dịch bộ gõ và chỉ bật bản mới nếu các bước trước thành công. Việc này có thể mất vài phút.

   ```bash
   git clone --depth 1 https://github.com/qduc/fcitx5-unikey.git "$HOME/unikey-cai-tien" &&
   cd "$HOME/unikey-cai-tien" &&
   cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$HOME/.local" -DENABLE_QT=OFF -DENABLE_TEST=OFF -DCMAKE_BUILD_TYPE=Release &&
   cmake --build build --parallel 2 &&
   cmake --install build
   ```

4. Khi thấy dòng **Installed … for next login**, lưu công việc rồi đăng xuất và đăng nhập lại. Giữ thư mục `unikey-cai-tien` để có thể quay lại bản cũ.
5. Trong phần cài đặt **Unikey**, tìm dòng **Immediate Commit Mode**. Nếu thấy dòng này, bạn có thể [xem cách bật từng tùy chọn](go-tieng-viet.md#tùy-chọn-gõ).

Nếu không thấy thông báo thành công, hãy dừng lại tại bước này. Nếu máy báo `already exists`, thư mục tải về đã có sẵn. Đừng xóa thư mục khi chưa biết bên trong có gì. Bạn có thể [gửi thông báo lỗi cho dự án](https://github.com/qduc/fcitx5-unikey/issues/new) sau khi che tên tài khoản và thông tin riêng tư.

## Quay lại bản cũ

Nếu đã cài UniKey (qduc), xem [cách gỡ theo hệ điều hành](#gỡ-unikey-qduc). Nếu đã biên dịch thủ công và muốn dùng lại UniKey của Ubuntu, mở Terminal và chạy lệnh sau:

```bash
cmake --build "$HOME/unikey-cai-tien/build" --target rollback
```

Khi thấy **System UniKey will load at next login**, lưu công việc, đăng xuất và đăng nhập lại. Lệnh này tắt phiên bản của dự án cho tài khoản của bạn, vẫn giữ các tệp đã tải và tùy chọn gõ.

Nếu trước đây bạn dùng bộ gõ khác và đã chuyển sang Fcitx 5 bằng `im-config`, mở lại `im-config`, chọn mục đã ghi ở bước 4, lưu rồi đăng xuất và đăng nhập lại. Nếu chỉ muốn gõ không dấu tạm thời, chọn bàn phím tiếng Anh trong menu Fcitx là đủ.
