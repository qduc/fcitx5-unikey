// SPDX-License-Identifier: GPL-2.0-or-later
#include "guidance.h"

#include <QRegularExpression>

namespace {
QStringList releaseIds(const QString &osRelease, const QString &key) {
    const QRegularExpression line("^" + key + "=([^\\n]*)",
                                 QRegularExpression::MultilineOption);
    auto value = line.match(osRelease).captured(1).trimmed().toLower();
    if (value.size() >= 2 &&
        ((value.front() == '"' && value.back() == '"') ||
         (value.front() == '\'' && value.back() == '\''))) {
        value = value.mid(1, value.size() - 2);
    }
    return value.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
}

enum class Distribution { Fedora, Debian, Arch, Other };

Distribution distribution(const QString &release) {
    const auto ids = releaseIds(release, "ID") + releaseIds(release, "ID_LIKE");
    for (const auto &id : ids) {
        if (id == "fedora") {
            return Distribution::Fedora;
        }
        if (id == "ubuntu" || id == "debian") {
            return Distribution::Debian;
        }
        if (id == "arch" || id == "manjaro" || id == "endeavouros") {
            return Distribution::Arch;
        }
    }
    return Distribution::Other;
}
} // namespace

SetupGuidance setupGuidance(const SetupEnvironment &environment,
                            const std::function<QString(const QString &)> &findExecutable) {
    const auto desktops = environment.desktop.toLower().split(':');
    const bool wayland = environment.sessionType.compare("wayland", Qt::CaseInsensitive) == 0;
    const bool x11 = environment.sessionType.compare("x11", Qt::CaseInsensitive) == 0;
    const bool gnome = desktops.contains("gnome");
    const bool plasma = desktops.contains("kde") || desktops.contains("plasma");
    SetupGuidance guidance;
    if (wayland && plasma) {
        guidance.message = "Mở System Settings, tìm Virtual Keyboard (Bàn phím ảo), "
                           "chọn Fcitx 5 hoặc Fcitx 5 Wayland Launcher rồi bấm Apply (Áp dụng). "
                           "Muốn quay lại, chọn mục đã dùng trước đó.";
        guidance.executable = findExecutable("systemsettings");
        if (guidance.executable.isEmpty()) {
            guidance.executable = findExecutable("systemsettings5");
        }
        guidance.button = "Mở Bàn phím ảo";
        guidance.arguments = {"kcm_virtualkeyboard"};
    } else if (wayland && gnome) {
        guidance.message = "GNOME trên Wayland thường dùng IBus. Nếu muốn dùng UniKey (qduc), "
                           "hãy làm theo mục GNOME trong hướng dẫn bên dưới. "
                           "Việc bật Fcitx 5 tự khởi động có thể thay thế IBus. "
                           "Nếu muốn giữ các bộ gõ đang dùng trên GNOME, hãy giữ nguyên thiết lập.";
        guidance.guideUrl = "https://fcitx-im.org/wiki/Using_Fcitx_5_on_Wayland#GNOME";
        guidance.guideLabel = "Hướng dẫn Fcitx 5 trên GNOME";
    } else {
        switch (distribution(environment.osRelease)) {
        case Distribution::Fedora:
            if (x11) {
                guidance.executable = findExecutable("im-chooser");
            }
            if (!guidance.executable.isEmpty()) {
                guidance.button = "Mở Input Method Selector";
                guidance.message = "Trong Input Method Selector, chọn Fcitx 5. "
                                   "Lưu công việc rồi đăng xuất và đăng nhập lại. "
                                   "Muốn quay lại, chọn bộ gõ trước đó trong chính cửa sổ này.";
            } else if (x11) {
                guidance.message = "Trên Fedora, dùng Input Method Selector (im-chooser) hoặc "
                                   "kiểm tra gói fcitx5-autostart. Sau khi thiết lập, "
                                   "lưu công việc rồi đăng xuất và đăng nhập lại.";
            } else {
                guidance.message = "Trên Fedora, kiểm tra cách bật Fcitx 5 cho phiên làm việc "
                                   "của bạn theo hướng dẫn bên dưới.";
            }
            break;
        case Distribution::Debian:
            guidance.executable = findExecutable("im-config");
            guidance.button = "Mở Input Method (im-config)";
            guidance.message = "Mở Input Method (im-config), chọn fcitx5 rồi xác nhận. "
                               "Lưu công việc rồi đăng xuất và đăng nhập lại. "
                               "Muốn quay lại, mở im-config và chọn mục đã dùng trước đó.";
            if (guidance.executable.isEmpty()) {
                guidance.message.prepend("Kiểm tra xem đã cài gói im-config chưa. ");
            }
            break;
        case Distribution::Arch:
            guidance.message = "Trên Arch Linux và các bản phân phối dựa trên Arch, xem mục Fcitx5 "
                               "trong ArchWiki để bật Fcitx 5 cho môi trường đang dùng.";
            guidance.guideUrl = "https://wiki.archlinux.org/title/fcitx5";
            guidance.guideLabel = "Fcitx5 trên ArchWiki";
            if (x11) {
                guidance.message += " Bạn có thể mở Fcitx 5 từ menu ứng dụng để thử trong phiên này.";
            }
            break;
        case Distribution::Other:
            guidance.message = "Xem hướng dẫn “Setup Fcitx 5” tại fcitx-im.org để bật "
                               "Fcitx 5 cho môi trường đang dùng.";
            if (x11) {
                guidance.message += " Bạn có thể mở Fcitx 5 từ menu ứng dụng để thử trong phiên này.";
            }
            break;
        }
        if (gnome || environment.ibusActive) {
            guidance.message += "\nNếu đang dùng IBus, chỉ chuyển sang Fcitx 5 khi bạn muốn đổi bộ gõ.";
        }
    }
    if (guidance.executable.isEmpty() && guidance.guideUrl.isEmpty()) {
        guidance.guideUrl = wayland ? "https://fcitx-im.org/wiki/Using_Fcitx_5_on_Wayland"
                                   : "https://fcitx-im.org/wiki/Setup_Fcitx_5";
        guidance.guideLabel = wayland ? "Hướng dẫn Fcitx 5 trên Wayland"
                                     : "Hướng dẫn thiết lập Fcitx 5";
    }
    guidance.message.prepend("Fcitx 5 chưa chạy.\n\n");
    guidance.message += "\n\nKhi Fcitx 5 đã chạy, mở lại cửa sổ này nếu cần rồi bấm Kiểm tra lại.";
    return guidance;
}

QString practiceKeys(const QString &method) {
    if (method == "VIQR") {
        return "ca'";
    }
    if (method == "VNI") {
        return "ca1";
    }
    return "cas";
}
