# Qt 6.12.1 text-input-v3 state on enable

Text-input-v3 resets the compositor's surrounding text, content hints and
cursor rectangle on `enable` or `disable`. The next `commit` applies the
pending state. Qt 6.12.1 caches those fields across widget focus changes.
When their values match the cache, Qt can omit them and leave `enable`
uncommitted. This can make ordinary edits append to stale state or keep a
new field from activating on Sway. The patch republishes state and commits
each enable. Qt already maps `ImhSensitiveData` to the Wayland sensitive
content hint. [Patch](qtbase-6.12.1-text-input-v3-enable-state.patch)

## Build in the checkout

The build uses the exact version of the installed Qt runtime and its
matching public and private development files. CMake builds the native
Wayland platform plugin and its Qt Wayland client library against the
installed Qt Core, Gui and D-Bus libraries. The tested Fedora 45 setup
used `qt6-qtbase-devel` for Qt BuildInternals and the Wayland scanner,
`wayland-devel`, a C++ compiler, CMake and Ninja. The source and private
headers can be unpacked from RPMs in the build tree. Run from the checkout
root.

```sh
work="$PWD/build/qt-native-repro"
fix="$PWD/scripts/input-lab/wlroots/qt-native"
export CCACHE_DISABLE=1
mkdir -p "$work/rpms" "$work/src" "$work/deps"
dnf download --destdir="$work/rpms" --source qt6-qtbase-6.12.1-1.fc45
dnf download --destdir="$work/rpms" qt6-qtbase-private-devel-6.12.1-1.fc45.x86_64
rpm2cpio "$work/rpms/qt6-qtbase-6.12.1-1.fc45.src.rpm" | \
  (cd "$work/src" && cpio -id --quiet ./qtbase-everywhere-src-6.12.1.tar.xz)
rpm2cpio "$work/rpms/qt6-qtbase-private-devel-6.12.1-1.fc45.x86_64.rpm" | \
  (cd "$work/deps" && cpio -id --quiet)
tar -xf "$work/src/qtbase-everywhere-src-6.12.1.tar.xz" -C "$work/src"
source_dir="$work/src/qtbase-everywhere-src-6.12.1"
patch -d "$source_dir" -p1 --fuzz=0 < "$fix/qtbase-6.12.1-text-input-v3-enable-state.patch"
cmake -S "$fix" -B "$work/build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$work/stage" \
  -DQTBASE_SOURCE="$source_dir" \
  -DQt6CorePrivate_DIR="$work/deps/usr/lib64/cmake/Qt6CorePrivate" \
  -DQt6GuiPrivate_DIR="$work/deps/usr/lib64/cmake/Qt6GuiPrivate"
cmake --build "$work/build" --target QWaylandIntegrationPlugin --parallel 6
```

The lab uses the resulting plugin directly from the build tree. Its
runpath resolves the matching build-tree `libQt6WaylandClient`. The
`runtime.platform_plugin` and `runtime.wayland_client` fields record
the loaded paths in `results.jsonl`. Use the `BUILD_DIR` and `SWAY`
settings from the [Sway fixture](../README.md).

```sh
export LAB_QT6_PLUGINS="$work/build/lib64/qt6/plugins"
TRACE_WAYLAND=1 scripts/test-input-lab.sh --display sway --vni --qt 6 \
  --field password --field sensitive --key-delay-ms 25
TRACE_WAYLAND=1 scripts/test-input-lab.sh --display wayland --vni --qt 6 \
  --module wayland --field password --field sensitive --key-delay-ms 25
```

All eight protected-field trials passed on Sway 1.12 and KWin 6.8.4.
The protected capability reached Fcitx before typing in the protected
field. On Sway, the patched client sent `enable()`, initial surrounding
text and content type, then `commit()` when switching between widgets
with the same initial state. The patched client also passed all 45
ordinary VNI trials on Sway and the KWin commit-boundary and existing-word
retoning controls in QLineEdit and QPlainTextEdit.

## When the next widget does not activate

On Sway 1.12 and wlroots 0.20.2, compare the same preedit run with and
without the private Qt 6.12.1 plugin. Use the `SWAY` and `work` settings
above. The GTK clients in this command establish the same test order as
the full matrix. Only the Qt observations are counted here.

```sh
for plugin in "" "$work/build/lib64/qt6/plugins"; do
    TRACE_WAYLAND=1 LAB_QT6_PLUGINS="$plugin" scripts/test-input-lab.sh \
      --gtk 3.0 --gtk 4.0 --qt 6 --display sway --module wayland \
      --field input --field textarea --field password --field sensitive \
      --vni --preedit
done
```

Inspect outgoing `zwp_text_input_v3` events in `qt6-wayland.log`. After
each `enable()`, look for the next `commit()` on that object. The
client must commit the new state to activate input on the new widget.

With the stock client, 13 of 38 enables waited about 4.1 seconds for
the commit at teardown and the last enable had no commit. The suite
timed out on nine textarea, four password and one sensitive trial.
The engine had no active context in which to complete the test.
With the private plugin, all 52 enables had a commit within 1 ms.
All 28 ordinary and eight protected checks passed. The 15 skipped
committed-word checks were outside the scope of preedit.

The stock immediate suite also completed both ordinary fields, but
its protected controls failed. Neither setting establishes reliable
widget switching on this stock path. The private plugin changes Qt
only and is never installed by the addon.
