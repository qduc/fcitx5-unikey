# Qt input-context patches for the input lab

These patches target Fcitx5 Qt 5.1.17 and Qt Base 6.12.1. The patched Qt 6
plugins were tested with the input lab's QLineEdit and QPlainTextEdit under
private Xvfb on Fedora 45. Both builds use the Qt 6.12.1 runtime and matching
private development headers.

For the Qt 5 builds, see [direct Fcitx D-Bus](Qt5-Fcitx.md) and
[IBus and the Fcitx IBus portal](Qt5-IBus.md).

- Fcitx's Qt plugin refreshes surrounding text and caret positions on a
  deferred focus update. This sends the new widget's text to the engine even
  when both widgets share a D-Bus input context.
- Qt's IBus plugin subscribes to context signals before advertising its
  capabilities. It then refreshes surrounding text when an editable widget
  gains focus and the service has requested updates. It checks the widget's
  hidden-text and sensitive-data hints before sending text. A second patch
  serializes the `IBusText` attribute list as the variant that the Fcitx IBus
  bridge expects. The privacy patch publishes those widget hints through the
  IBus `ContentType` property and keeps protected keystrokes local to Qt.
- The optional Fcitx IBus bridge patches translate Qt's UTF-16 offsets into
  code-point offsets for the engine and translate deletion ranges back to
  UTF-16 for Qt. The bridge identifies the offset convention using the IBus client ID.
  The privacy patch maps IBus private and hidden hints to Fcitx capabilities
  and clears cached surrounding text when entering a protected field.
- The Firefox bridge patch waits for Firefox's GTK input context to gain
  focus before requesting surrounding text. An earlier request makes GTK
  withdraw its surrounding-text capability when Firefox has no editor to query.

## Build in the workspace

Run from the repository root with a C++ compiler, CMake, Ninja, Qt 6 Core,
GUI, Widgets and D-Bus development files, ECM, and X11, XCB and xkbcommon
development files. Build against the exact Qt package build used by the
client because these plugins depend on private Qt APIs.

Keep the following two paths for the build.

```sh
qt_work="$PWD/build/qt-plugin-repro"
qt_fix="$PWD/scripts/input-lab/qt-fixes"
mkdir -p "$qt_work"
```

If the Qt private headers are already present, omit the two
`-DQt6*Private_DIR` options from each configure command. Alternatively,
download your matching distro package and extract it into the build
directory. The following package was used on Fedora 45.

```sh
qt_rpm="qt6-qtbase-private-devel-6.12.1-1.fc45.x86_64.rpm"
curl -fL "https://download-ib01.fedoraproject.org/pub/fedora/linux/updates/45/Everything/x86_64/Packages/q/$qt_rpm" \
  -o "$qt_work/$qt_rpm" &&
  rpmkeys --checksig "$qt_work/$qt_rpm" &&
  mkdir -p "$qt_work/private" &&
  (cd "$qt_work/private" && rpm2cpio "../$qt_rpm" | cpio -id --quiet)
qt_private_cmake="$qt_work/private/usr/lib64/cmake"
```

Fetch the release sources and apply the patches.

```sh
curl -fL https://codeload.github.com/fcitx/fcitx5-qt/tar.gz/refs/tags/5.1.17 \
  -o "$qt_work/fcitx5-qt-5.1.17.tar.gz"
curl -fL https://codeload.github.com/qt/qtbase/tar.gz/refs/tags/v6.12.1 \
  -o "$qt_work/qtbase-6.12.1.tar.gz"

(cd "$qt_work" && sha256sum -c <<'SUMS'
6c919e9e5a4c5525aaf11727bfb37cb92b3107a8a880f3e331443816806c54f9  fcitx5-qt-5.1.17.tar.gz
70407e008298e9c5f2be993bc380ee7753774ed206aab31cf727d0e3c6dbe380  qtbase-6.12.1.tar.gz
SUMS
)
ibus_src="qtbase-6.12.1/src/plugins/platforminputcontexts/ibus"
tar -xzf "$qt_work/fcitx5-qt-5.1.17.tar.gz" -C "$qt_work"
tar -xzf "$qt_work/qtbase-6.12.1.tar.gz" -C "$qt_work" "$ibus_src"
patch -d "$qt_work/fcitx5-qt-5.1.17" -p1 < "$qt_fix/fcitx5-qt-5.1.17-focus-surrounding.patch"
patch -d "$qt_work/qtbase-6.12.1" -p1 < "$qt_fix/qtbase-6.12.1-ibus-surrounding.patch"
patch -d "$qt_work/qtbase-6.12.1" -p1 < "$qt_fix/qtbase-6.12.1-ibus-text-variant.patch"
patch -d "$qt_work/qtbase-6.12.1" -p1 < "$qt_fix/qtbase-6.12.1-ibus-privacy.patch"
```

Build and stage the plugins in isolated Qt plugin directories. This Fcitx
build disables its optional Qt Wayland workaround for the X11 test.

```sh
cmake -S "$qt_work/fcitx5-qt-5.1.17" -B "$qt_work/fcitx" -G Ninja \
  -DQt6CorePrivate_DIR="$qt_private_cmake/Qt6CorePrivate" \
  -DQt6GuiPrivate_DIR="$qt_private_cmake/Qt6GuiPrivate" \
  -DENABLE_QT5=OFF -DENABLE_QT6=ON -DENABLE_QT6_WAYLAND_WORKAROUND=OFF \
  -DBUILD_ONLY_PLUGIN=ON
cmake --build "$qt_work/fcitx" --target fcitx5platforminputcontextplugin-qt6

mkdir -p "$qt_work/fcitx/plugins/platforminputcontexts"
ln -sfn ../../qt6/platforminputcontext/libfcitx5platforminputcontextplugin.so \
  "$qt_work/fcitx/plugins/platforminputcontexts/libfcitx5platforminputcontextplugin.so"

cmake -S "$qt_fix" -B "$qt_work/ibus" -G Ninja \
  -DQt6CorePrivate_DIR="$qt_private_cmake/Qt6CorePrivate" \
  -DQt6GuiPrivate_DIR="$qt_private_cmake/Qt6GuiPrivate" \
  -DIBUS_SOURCE_DIR="$qt_work/$ibus_src"
cmake --build "$qt_work/ibus"
```

## Exercise the patched clients

Set `XVFB` to your Xvfb executable as described in [X11.md](../X11.md).
The launcher gives the selected plugin path only to the lab's Qt 6 client.
For IBus, configure the project with `ENABLE_IBUS=ON` and `ENABLE_TEST=ON`.
See the [input lab guide](../README.md) for the build directory and runtime
requirements.

```sh
LAB_QT6_PLUGINS="$qt_work/fcitx/plugins" \
  scripts/test-input-lab.sh --qt 6 --display x11 --module fcitx --vni

VNI_HOST=ibus LAB_QT6_PLUGINS="$qt_work/ibus/plugins" \
  scripts/test-input-lab.sh --qt 6 --display x11 --module ibus --vni --ibus-immediate
```

For the focus regression, add `--operation retone-after-field-replacement`
and compare with the same command using an empty `LAB_QT6_PLUGINS`. Check
`results.jsonl` in the printed report directory for each field.

With the patched Fcitx client both widgets passed the full immediate suite.
QPlainTextEdit passed 10 of 10 field-replacement retones with the patched
plugin and 0 of 10 with the distro plugin when rerun with
`--repeat 10 --key-delay-ms 0`. QLineEdit passed 10 of 10 on both versions.
A private D-Bus trace of the patched plugin showed
`SetSurroundingText("má", 2, 2)` after the replacement widget gained focus
and before the VNI key.

With the native IBus daemon and UniKey's normalized Qt editing offsets, both
stock and patched Qt clients passed all 39 immediate cases across the two
widgets.

## Exercise Qt through the Fcitx IBus portal

Use the Qt IBus plugin with all three patches applied. In the private portal trace,
the plugin subscribed to `RequireSurroundingText` before `SetCapabilities`
and sent `má` after the widget gained focus. Fcitx 5.1.25 checks for the
`(sa{sv}sv)` signature with a variant-wrapped attribute list. When Qt sent
`(sa{sv}s(sa{sv}av))` with the list inline, the bridge dropped the update and
the retone key produced `má2`. With the variant, Fcitx dispatched the update
and UniKey changed `má` to `mà`.

To cover Qt's UTF-16 offsets through the Fcitx portal as well, build the
optional bridge against the Fcitx 5.1.25 development files. This test build
uses Fcitx's built-in UUID fallback.

```sh
curl -fL https://codeload.github.com/fcitx/fcitx5/tar.gz/refs/tags/5.1.25 \
  -o "$qt_work/fcitx5-5.1.25.tar.gz"
(cd "$qt_work" && sha256sum -c <<'SUMS'
b23ee86542c6edb85d6a90036d93501d16c6d9ebd5d84e9b72b8be72cca12c05  fcitx5-5.1.25.tar.gz
SUMS
)
tar -xzf "$qt_work/fcitx5-5.1.25.tar.gz" -C "$qt_work"
patch -d "$qt_work/fcitx5-5.1.25" -p1 \
  < "$qt_fix/fcitx-ibus-bridge/fcitx5-5.1.25-qt-utf16-offsets.patch"
patch -d "$qt_work/fcitx5-5.1.25" -p1 \
  < "$qt_fix/fcitx-ibus-bridge/fcitx5-5.1.25-private-content.patch"
patch -d "$qt_work/fcitx5-5.1.25" -p1 \
  < "$qt_fix/fcitx-ibus-bridge/fcitx5-5.1.25-firefox-surrounding-focus.patch"
cmake -S "$qt_fix/fcitx-ibus-bridge" -B "$qt_work/fcitx-ibus-bridge" -G Ninja \
  -DFCITX_SOURCE_DIR="$qt_work/fcitx5-5.1.25"
cmake --build "$qt_work/fcitx-ibus-bridge"
```

Enable the IBus portal for the Qt client and load the rebuilt bridge in the
private Fcitx process. Run from the checkout root.

```sh
VNI_HOST=fcitx LAB_QT_IBUS_PORTAL=1 \
  LAB_FCITX_IBUS_DIR="$qt_work/fcitx-ibus-bridge" \
  LAB_QT6_PLUGINS="$qt_work/ibus/plugins" \
  scripts/test-input-lab.sh --qt 6 --display x11 --module ibus --vni
```

Set `LAB_FCITX_IBUS_DIR` to an empty value to compare with the stock bridge.
With the Qt surrounding-text and variant patches and the stock Fcitx bridge,
the two emoji-prefix retone cases failed. With the rebuilt bridge, both widgets
passed all 39 immediate cases and GTK4 kept passing its emoji-prefix trials.
An input probe requesting deletion of one emoji sent offset `-2` and length
`2` to Qt and removed the whole emoji.

Add `--field sensitive --field password` to either Qt IBus command to check
private typing and recovery on return to a public field. With the privacy
patches, QLineEdit and QPlainTextEdit kept protected typing local and resumed
Vietnamese composition in the public field through both hosts. The rebuilt
Fcitx bridge also recognized the private hint from the stock GTK4 IBus module.

## Exercise Firefox through the Fcitx IBus bridge

Point the lab at the same bridge build. The lab launches Firefox with a
temporary profile and connects it to a private Fcitx process.

```sh
for display in x11 xwayland; do
  LAB_FCITX_IBUS_DIR="$qt_work/fcitx-ibus-bridge" \
    scripts/test-input-lab.sh --app firefox --display "$display" --module ibus \
      --field input --field textarea --field contenteditable --field password --vni
done
```

The patched bridge requests surrounding text after `FocusIn` and Firefox
replies with `SetSurroundingText`. The public fields use preedit for new words
and surrounding text to retone committed words. The password suite checks
literal input, selection replacement and return to public composition.

With `--display wayland --telex`, one run missed the tone after a change
to a textarea. See the [repetitions and D-Bus checks](../../../docs/compatibility-results.md#firefox-over-the-private-ibus-bridge).
The cause is unresolved. Use preedit and retype selected text on that path.
