# Qt 5 focus updates through Fcitx D-Bus

Fcitx5 Qt 5.1.17 shares its focus handler between Qt 5 and Qt 6. The
existing focus-surrounding patch also refreshes the Qt 5 editor's text,
caret and selection anchor after focus changes.

## Build the Qt 5 plugin

Run from the checkout root. Use the Fcitx5 Qt 5.1.17 release archive and
check its SHA256 as described in [the Qt build guide](README.md). Extract
it in a separate build directory and apply the focus patch once. Qt 5
Core, GUI, Widgets and D-Bus development files and Qt GUI private headers
must match the client's Qt installation. The tested build used Fedora 45
Qt 5.15.18-7.

```sh
qt5_work="$PWD/build/qt5-fcitx-repro"
qt_fix="$PWD/scripts/input-lab/qt-fixes"
mkdir -p "$qt5_work"
curl -fL https://codeload.github.com/fcitx/fcitx5-qt/tar.gz/refs/tags/5.1.17 \
  -o "$qt5_work/fcitx5-qt-5.1.17.tar.gz"
(cd "$qt5_work" && sha256sum -c <<'SUMS'
6c919e9e5a4c5525aaf11727bfb37cb92b3107a8a880f3e331443816806c54f9  fcitx5-qt-5.1.17.tar.gz
SUMS
)
tar -xzf "$qt5_work/fcitx5-qt-5.1.17.tar.gz" -C "$qt5_work"
patch -d "$qt5_work/fcitx5-qt-5.1.17" -p1 --fuzz=0 \
  < "$qt_fix/fcitx5-qt-5.1.17-focus-surrounding.patch"
cmake -S "$qt5_work/fcitx5-qt-5.1.17" -B "$qt5_work/build" -G Ninja \
  -DENABLE_QT5=ON -DENABLE_QT6=OFF -DBUILD_ONLY_PLUGIN=ON
cmake --build "$qt5_work/build" --target fcitx5platforminputcontextplugin

qt5_plugins="$qt5_work/build/plugins"
mkdir -p "$qt5_plugins/platforminputcontexts"
ln -sfn ../../qt5/platforminputcontext/libfcitx5platforminputcontextplugin.so \
  "$qt5_plugins/platforminputcontexts/libfcitx5platforminputcontextplugin.so"
```

If using relocated development packages, set `Qt5_DIR` to their `cmake/Qt5`
directory when configuring CMake. If PyQt5 lacks the runtime's XCB platform
plugin in its search path, add the matching runtime's `platforms`
directory to `qt5_plugins`. For the tested Fedora package use
`ln -sfn /usr/lib64/qt5/plugins/platforms "$qt5_plugins/platforms"`.

## Exercise field replacement

Set `XVFB`, `LAB_QT5_PYTHON` and `LAB_QT5_PATH` for your environment as
described in the [input lab guide](../README.md).

```sh
LAB_QT5_PLUGINS="$qt5_plugins" scripts/test-input-lab.sh \
  --qt 5 --display x11 --module fcitx --vni \
  --operation retone-after-field-replacement --repeat 10 --key-delay-ms 0
```

For the stock comparison, set `LAB_QT5_PLUGINS` to the system's Qt 5
plugin directory. QLineEdit passed 10 of 10 with both plugins.
QPlainTextEdit passed 10 of 10 with the patch and zero with the distro
plugin. The patched client passed all 43 immediate composition cases
under Xvfb. A D-Bus trace showed `SetSurroundingText("má", 2, 2)` after
replacement, before the VNI retone key.
