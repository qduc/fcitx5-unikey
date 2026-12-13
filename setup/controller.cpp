// SPDX-License-Identifier: GPL-2.0-or-later
#include "controller.h"
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusVariant>
#include <algorithm>

namespace {
using Item = QPair<QString, QString>;
using Items = QList<Item>;
const QString service = "org.fcitx.Fcitx5";
const QString id = "unikey-qduc";
const QString addon = "fcitx://config/addon/unikey-qduc";

QVariantList call(const QString &name, const QVariantList &args = {}) {
    auto request = QDBusMessage::createMethodCall(
        service, "/controller", "org.fcitx.Fcitx.Controller1", name);
    request.setAutoStartService(false);
    request.setArguments(args);
    auto reply = QDBusConnection::sessionBus().call(request, QDBus::Block, 2000);
    if (reply.type() != QDBusMessage::ReplyMessage) {
        throw QString("Fcitx 5 không thực hiện được thao tác %1. Hãy kiểm tra lại cấu hình.\n%2")
            .arg(name, reply.errorMessage());
    }
    return reply.arguments();
}

QVariantMap config(const QString &uri) {
    auto result = call("GetConfig", {uri}).value(0).value<QDBusVariant>();
    return qdbus_cast<QVariantMap>(result.variant());
}

struct Group {
    QString name;
    QString layout;
    Items items;
    bool containsFork() const {
        return std::any_of(items.begin(), items.end(),
                           [](const auto &item) { return item.first == id; });
    }
};

Group currentGroup() {
    const auto name = call("CurrentInputMethodGroup").value(0).toString();
    const auto info = call("InputMethodGroupInfo", {name});
    Group group{name, info.value(0).toString(), qdbus_cast<Items>(info.value(1))};
    if (name.isEmpty() || group.layout.isEmpty() || group.items.isEmpty()) {
        throw QString("Không đọc được nhóm bàn phím. Hãy kiểm tra Cấu Hình Fcitx 5.");
    }
    return group;
}
} // namespace

static bool isRegistered(const QString &name) {
    auto *bus = QDBusConnection::sessionBus().interface();
    return bus && bus->isServiceRegistered(name).value();
}

bool running() {
    return isRegistered(service);
}

bool ibusRunning() {
    return isRegistered("org.freedesktop.IBus");
}

Status inspect() {
    qDBusRegisterMetaType<Item>();
    qDBusRegisterMetaType<Items>();
    if (!running()) {
        throw QString("Fcitx 5 chưa chạy. Bấm Kiểm tra lại sau khi bật Fcitx 5.");
    }
    if (call("AddonForIM", {id}).value(0).toString() != id) {
        throw QString("Fcitx 5 chưa nhận UniKey (qduc). Nếu vừa cài đặt, hãy lưu công việc, "
                      "đăng xuất rồi đăng nhập lại và mở Thiết lập UniKey (qduc).");
    }
    auto group = currentGroup();
    auto method = config(addon).value("InputMethod").toString();
    if (method.isEmpty()) {
        throw QString("Không đọc được kiểu gõ của UniKey (qduc).");
    }
    const auto keys = qdbus_cast<QVariantMap>(config("fcitx://config/global").value("Hotkey"));
    auto shortcut = qdbus_cast<QVariantMap>(keys.value("TriggerKeys")).value("0").toString();
    return {group.name, method, shortcut.replace("Control+", "Ctrl+").replace("+space", "+Space"),
            group.containsFork()};
}

void updateGroup(const QString &expectedGroup, const QString &method, bool enable) {
    auto group = currentGroup();
    if (group.name != expectedGroup) {
        throw QString("Nhóm bàn phím đã thay đổi. Bấm Kiểm tra lại trước khi tiếp tục.");
    }
    if (enable) {
        // Fcitx merges partial configuration updates. Leave unrelated settings intact.
        const QVariantMap patch{{"InputMethod", method}, {"OutputCharset", "Unicode"}};
        call("SetConfig", {addon, QVariant::fromValue(QDBusVariant(patch))});
        auto saved = config(addon);
        if (saved.value("InputMethod") != method || saved.value("OutputCharset") != "Unicode") {
            throw QString("Không lưu được kiểu gõ. Hãy kiểm tra Cấu Hình Fcitx 5.");
        }
    }
    if (group.containsFork() != enable) {
        if (enable) {
            group.items.append(Item{id, {}});
        } else {
            group.items.removeIf([](const Item &item) { return item.first == id; });
            if (group.items.isEmpty()) {
                throw QString("Hãy thêm bàn phím khác trong Cấu Hình Fcitx 5 trước khi gỡ UniKey (qduc).");
            }
        }
        call("SetInputMethodGroupInfo",
             {group.name, group.layout, QVariant::fromValue(group.items)});
        if (currentGroup().containsFork() != enable) {
            throw QString("Không kiểm tra lại được danh sách bộ gõ. Hãy kiểm tra Cấu Hình Fcitx 5.");
        }
    }
}

void activateFork() {
    call("SetCurrentIM", {id});
}

bool usingFork() {
    return call("CurrentInputMethod").value(0).toString() == id;
}
