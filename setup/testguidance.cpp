// SPDX-License-Identifier: GPL-2.0-or-later
#include "guidance.h"

#include <QMap>
#include <cstdlib>
#include <iostream>

namespace {
void check(bool result, const char *caseName) {
    if (!result) {
        std::cerr << caseName << '\n';
        std::exit(EXIT_FAILURE);
    }
}
} // namespace

int main() {
    const QMap<QString, QString> installed{
        {"systemsettings", "/test/systemsettings"},
        {"im-config", "/test/im-config"},
        {"im-chooser", "/test/im-chooser"},
    };
    const auto findInstalled = [&installed](const QString &name) {
        return installed.value(name);
    };
    const auto findNone = [](const QString &) { return QString{}; };

    const auto plasma = setupGuidance({"ID=ubuntu", "KDE", "wayland", false}, findInstalled);
    check(plasma.executable == "/test/systemsettings" &&
              plasma.arguments == QStringList{"kcm_virtualkeyboard"} &&
              plasma.message.contains("Virtual Keyboard"),
          "KDE Wayland takes priority over the distribution tool");

    const auto plasma5 = setupGuidance({"ID=fedora", "Plasma", "wayland", false},
                                       [](const QString &name) {
                                           return name == "systemsettings5" ? "/test/systemsettings5"
                                                                            : QString{};
                                       });
    check(plasma5.executable == "/test/systemsettings5", "Plasma 5 launcher fallback");

    const auto manualPlasma = setupGuidance({"ID=debian", "KDE", "wayland", false}, findNone);
    check(manualPlasma.executable.isEmpty() && manualPlasma.message.contains("Virtual Keyboard") &&
              !manualPlasma.guideUrl.isEmpty(),
          "KDE instructions remain available without a launcher");

    const auto gnome = setupGuidance({"ID=ubuntu", "ubuntu:GNOME", "wayland", false}, findInstalled);
    check(gnome.executable.isEmpty() && gnome.message.contains("IBus") &&
              gnome.guideUrl.endsWith("#GNOME"),
          "GNOME Wayland avoids launching distribution tools");

    const auto debian = setupGuidance({"ID=linuxmint\nID_LIKE=\"ubuntu debian\"", "X-Cinnamon",
                                      "x11", true}, findInstalled);
    check(debian.executable == "/test/im-config" && debian.message.contains("IBus"),
          "Debian derivatives use im-config and warn before switching from IBus");

    const auto noDebianTool = setupGuidance({"ID=debian", "XFCE", "x11", false}, findNone);
    check(noDebianTool.executable.isEmpty() && noDebianTool.message.contains("gói im-config") &&
              !noDebianTool.guideUrl.isEmpty(),
          "Missing Debian tool offers manual steps");

    const auto fedora = setupGuidance({"ID=fedora\nID_LIKE=debian", "XFCE", "x11", false},
                                      findInstalled);
    check(fedora.executable == "/test/im-chooser", "Fedora X11 uses its installed selector");

    const auto fedoraWayland = setupGuidance({"ID=fedora", "Sway", "wayland", false}, findInstalled);
    check(fedoraWayland.executable.isEmpty(), "Fedora Wayland does not open the X11 selector");

    const auto arch = setupGuidance({"ID=custom\nID_LIKE='arch'", "XFCE", "x11", false},
                                    findInstalled);
    check(arch.executable.isEmpty() && arch.message.contains("ArchWiki") &&
              arch.guideUrl == "https://wiki.archlinux.org/title/fcitx5",
          "Arch derivatives get the ArchWiki guidance");

    const auto generic = setupGuidance({{}, {}, {}, true}, findInstalled);
    check(generic.executable.isEmpty() && generic.message.contains("Setup Fcitx 5") &&
              generic.message.contains("IBus"),
          "Unknown sessions get directions without an arbitrary launcher");

    check(practiceKeys("Telex") == "cas" && practiceKeys("VNI") == "ca1" &&
              practiceKeys("VIQR") == "ca'",
          "Each typing method has its own example for cá");
}
