# Qt 5 through IBus and the Fcitx IBus portal

The Qt 5.15.18 patch refreshes surrounding text at public widget focus,
serializes `IBusText` for the Fcitx IBus portal, and publishes protected field
hints through the IBus `ContentType` property. Qt handles keystrokes locally
while the focused widget has hidden-text or sensitive-data hints.

## Build the plugin

Use Qt 5.15.18 runtime and matching development packages with the Qt GUI
private headers and the QtXkbCommonSupport static library. The following
Fedora 45 procedure uses the matching RPMs in a private prefix. With the
development packages already installed, omit `-DCMAKE_PREFIX_PATH`.

```sh
qt5_work="$PWD/build/qt5-ibus-repro"
qt_fix="$PWD/scripts/input-lab/qt-fixes"
fedora_updates=https://dl.fedoraproject.org/pub/fedora/linux/updates/45/Everything
mkdir -p "$qt5_work"/{src-rpm,devel}

src_rpm=qt5-qtbase-5.15.18-7.fc45.src.rpm
curl -fsSL "$fedora_updates/source/tree/Packages/q/$src_rpm" -o "$qt5_work/$src_rpm"
rpmkeys --checksig "$qt5_work/$src_rpm"
(cd "$qt5_work/src-rpm" && rpm2cpio "../$src_rpm" | cpio -id --quiet)
ibus_src=qtbase-everywhere-src-5.15.18/src/plugins/platforminputcontexts/ibus
tar -xJf "$qt5_work/src-rpm/qtbase-everywhere-opensource-src-5.15.18.tar.xz" \
  -C "$qt5_work" "$ibus_src"
patch -d "$qt5_work/qtbase-everywhere-src-5.15.18" -p1 --fuzz=0 \
  < "$qt_fix/qtbase-5.15.18-ibus.patch"

for part in devel private-devel static; do
  rpm_file="qt5-qtbase-$part-5.15.18-7.fc45.x86_64.rpm"
  curl -fsSL "$fedora_updates/x86_64/Packages/q/$rpm_file" -o "$qt5_work/$rpm_file" &&
    rpmkeys --checksig "$qt5_work/$rpm_file" &&
    (cd "$qt5_work/devel" && rpm2cpio "../$rpm_file" | cpio -idu --quiet) || exit 1
done
for module in Core Gui DBus; do
  library="libQt5$module.so.5.15.18"
  ln -sfn "/usr/lib64/$library" "$qt5_work/devel/usr/lib64/$library"
done

cmake -S "$qt_fix" -B "$qt5_work/plugin" -G Ninja \
  -DQT_IBUS_MAJOR=5 -DCMAKE_PREFIX_PATH="$qt5_work/devel/usr" \
  -DIBUS_SOURCE_DIR="$qt5_work/$ibus_src"
cmake --build "$qt5_work/plugin"

qt5_plugins="$qt5_work/plugin/plugins"
for plugin_dir in /usr/lib64/qt5/plugins/platforms /usr/lib64/qt5/plugins/wayland-*; do
  ln -sfn "$plugin_dir" "$qt5_plugins/${plugin_dir##*/}"
done
```

## Verify in the input lab

Configure `LAB_QT5_PYTHON` and `LAB_QT5_PATH` as described in the
[input lab guide](../README.md). To exercise the Fcitx portal, also build
the [patched IBus bridge](README.md#exercise-qt-through-the-fcitx-ibus-portal).

```sh
VNI_HOST=ibus LAB_QT5_PLUGINS="$qt5_plugins" \
  scripts/test-input-lab.sh --qt 5 --module ibus --vni --ibus-immediate \
  --field sensitive --field password

VNI_HOST=fcitx LAB_QT5_PLUGINS="$qt5_plugins" LAB_QT_IBUS_PORTAL=1 \
  LAB_FCITX_IBUS_DIR="$qt_work/fcitx-ibus-bridge" \
  scripts/test-input-lab.sh --qt 5 --module ibus --vni \
  --field sensitive --field password
```

Both hosts passed all eight protected-field cases on the private Wayland
display. QLineEdit and QPlainTextEdit also passed the public boundary,
navigation, emoji-prefix and field-replacement cases through both hosts.
A D-Bus trace confirmed that Qt sent `SetSurroundingText` and
`ProcessKeyEvent` only while the context had public content hints.
