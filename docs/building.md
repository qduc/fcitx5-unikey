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
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Try it for one account

Keep the system Fcitx5 UniKey package installed. After a successful build,
run `bash scripts/install-user.sh install`, then sign out and back in. This
overrides the addon library for your account only. The system still provides
the input method registration, translations and optional editors.

To restore the system addon, run `bash scripts/install-user.sh rollback`
from the same checkout, then sign out and back in. The script disables the
override. It leaves the local library and user preferences in place.

### System-wide installation

This installs files under the configured prefix. Remove the distribution's
`fcitx5-unikey` package first to avoid overwriting package-managed files.
Disable any per-user override before testing a system installation.

```bash
sudo cmake --install build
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
