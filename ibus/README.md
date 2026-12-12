# Native IBus host

Build the optional host with the regular project dependencies and the
`ibus-1.0` development package.

```sh
cmake -S . -B build-ibus -DENABLE_IBUS=ON -DENABLE_QT=OFF
cmake --build build-ibus --parallel
ctest --test-dir build-ibus -R '^testibus$' --output-on-failure
```

The test needs `ibus-daemon` and `dbus-run-session`. It starts a private
session bus and daemon, loads the build-tree component, and drives IBus
input contexts through D-Bus. It does not need a graphical session or
modify the active input method.

With `ENABLE_IBUS=ON`, the normal install includes the
`ibus-engine-fcitx5-unikey` executable under `CMAKE_INSTALL_LIBEXECDIR` and
its XML under `CMAKE_INSTALL_DATADIR/ibus/component`. Configure
`CMAKE_INSTALL_PREFIX` for a prefix scanned by the intended IBus daemon.
The component XML records the executable's configured absolute path.
Once IBus reloads its components, add **UniKey (Telex)**, **UniKey (VNI)** or **Standalone VNI**
from the Vietnamese input sources. Their engine IDs are
`fcitx5-unikey-telex`, `fcitx5-unikey-vni` and `viet-vni`.

The IBus host uses the shared editor in preedit mode and commits UTF-8.
Navigation and shortcuts finish composition before passing through.
Escape, focus loss and reset clear pending preedit. Tap Shift twice
to restore the typed keys, or use Shift+Space to commit the raw spelling
with a space. The host does not expose Fcitx settings, macros, custom
layouts or surrounding-text editing.
