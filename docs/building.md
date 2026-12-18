# Building fcitx5-unikey

[Tiếng Việt](cai-dat.md) · [English overview](../README.en.md)

## UniKey (qduc) packages

See the [Fedora, Arch and Ubuntu recipes](../packaging/README.md) for side-by-side packages.
The rest of this guide describes the original addon identity.

## Requirements

This project requires a modern Linux environment with Fcitx 5 development headers.

- **Fcitx 5**: Version 5.1.13 or newer is required for the full build.
- **C++ Standard**: C++20 (GCC 12+ or Clang 14+).
- **Qt 6**: For macro and keymap editors (optional, can be disabled).

Check the installed version with `fcitx5 --version`. If your distribution
provides an older Fcitx5, use the distribution's UniKey package until a
compatible version is available.

## Build and install

Run commands from the repository root. The examples below assume a distribution
with compatible versions of the development packages.

### Dependencies

On Arch Linux:
```bash
sudo pacman -S base-devel cmake extra-cmake-modules gettext fcitx5 fcitx5-qt qt6-base
```

On Debian/Ubuntu (Requires fcitx5 >= 5.1.13):
```bash
sudo apt install build-essential cmake extra-cmake-modules gettext libfcitx5core-dev libfcitx5utils-dev fcitx5-modules-dev libfcitx5-qt6-dev qt6-base-dev
```

On Fedora:
```bash
sudo dnf install gcc-c++ cmake extra-cmake-modules gettext fcitx5-devel fcitx5-qt-devel qt6-qtbase-devel
```

### Build

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$HOME/.local" -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Try it for one account

Keep the system Fcitx5 UniKey package installed. It provides the input method
registration, translations and optional editors. A fresh standard Fcitx5 build
defaults to `$HOME/.local`. The explicit prefix above also updates older build
directories. Select the prefix at configure time, not with `cmake --install --prefix`.
Use separate build directories for the IBus, qduc and system profiles.

After building, run `cmake --install build` without sudo, then restart Fcitx5
or sign out and back in. With Unix Makefiles, `make -C build install` builds
and installs in one step. CMake replaces `~/.local/lib/fcitx5-unikey/libunikey.so`
atomically, keeps the previous distinct library as `libunikey.so.previous`
and sets `Library` in `${XDG_DATA_HOME:-$HOME/.local/share}/fcitx5/addon/unikey.conf`.

On KDE Wayland, restarting the Fcitx5 service alone can leave it without
KWin's input method connection. If that happens, reselect Fcitx 5 in KDE's
virtual keyboard settings or sign out and back in.

To restore the system addon, run `cmake --build build --target rollback`,
then sign out and back in. This disables the override without removing the
local library or changing your preferences.

### System-wide installation

This installs files under the configured prefix. Remove the distribution's
`fcitx5-unikey` package first to avoid overwriting package-managed files.
Disable any per-user override before testing a system installation.

```bash
cmake -S . -B build-system -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_BUILD_TYPE=Release
cmake --build build-system --parallel
sudo cmake --install build-system
```

### Build Options

- `-DENABLE_QDUC=ON` selects the separate Fcitx5 addon and Qt 6 setup assistant.
  This profile excludes the upstream editors, translations, native IBus and
  regular test targets. Run the installed-package smoke test separately.

- `-DENABLE_QT=On/Off`: Enable/Disable Qt6-based editors (Default: `On`).
- `-DENABLE_TEST=On/Off`: Build and register tests (Default: `On`).
- `-DENABLE_IBUS=On/Off`: Build the [native IBus engine](../ibus/README.md) alongside Fcitx5 (Default: `Off`).
- `-DENABLE_COVERAGE=On/Off`: Add the coverage target when tests are enabled (Default: `Off`).

## Development

To run tests:
```bash
cd build
ctest --output-on-failure
```

See the [architecture diagrams](architecture.md) for component ownership and key handling, and the [development guide](../AGENTS.md) for focused test commands.
