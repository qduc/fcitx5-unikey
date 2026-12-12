# fcitx5-unikey

A Vietnamese input method engine for [Fcitx 5](https://github.com/fcitx/fcitx5), based on the Unikey engine.

## Origin and Rationale

This project is a fork of the official [fcitx5-unikey](https://github.com/fcitx/fcitx5-unikey).

The primary motivation for this fork is to implement **Immediate Commit Mode**. In the official version, text remains in "preedit" mode until committed, which often prevents browsers (like Firefox and Chromium) from accurately reading the input field for URL bar autocompletion and search suggestions.

By committing characters immediately to the application while still maintaining the Vietnamese composition state internally, this fork makes typed text available to browser suggestions. Reliability depends on how the application reports and applies edits.

## Features

- **Multiple Input Methods**: Supports Telex, VNI, VIQR, and Simple Telex variants.
- **Modern Vietnamese Support**: Built-in spell checking, modern tone placement, and macro support.
- **Rich Integration**:
    - Per-context state management.
    - **Surrounding Text** support: Rebuilds composition state from existing text, critical for apps like Firefox and Chromium.
    - **Immediate Commit Mode**: Direct character commits for applications with limited preedit support.
- **Interactive Editors**: Includes Qt6-based editors for Macros and Custom Keymaps.
- **Smart Shortcuts**:
    - `Shift` + `Shift`: Restoration of previous keystrokes for quick editing.
    - `Shift` + `Space`: Commit current composition with a space.

## Application compatibility

Our goal is **reliable Vietnamese typing on Linux**. We support immediate
commits and editing previously committed words where the application can
safely apply those edits. Standard preedit is a supported way to type
Vietnamese when those capabilities are missing or unreliable. Check the
[tested configurations](docs/compatibility-results.md) and
[known limitations](KNOWN_ISSUES.md) before enabling direct editing.
The [compatibility guide](docs/compatibility.md) explains how we evaluate
each field.

Fcitx5 defaults to preedit. Both `ImmediateCommit` and
`ModifySurroundingText` are off. Immediate Commit requires Unicode and
surrounding-text support. Even when enabled, the addon uses preedit in
contexts marked as terminals, Konsole and recognized VS Code and
LibreOffice clients. [Writer](scripts/browser/README.md#writer-with-the-direct-fcitx-module)
and [VS Code](scripts/input-lab/electron-fixes/README.md) have separate
experimental options.

When the client identifies a password field, the addon passes through
the original keys. A sensitive field uses preedit. A change in these
hints clears pending input and cached text even without a focus change.
Some input modules omit the hints. Preedit alone cannot restore them.

If a client reports the original word followed by the replacement at
the expected cursor, the addon can detect the ignored deletion and
switch to preedit until the context resets. The first duplicate may
need manual correction.

To prevent the first bad rewrite in a particular app, add its exact Fcitx
program name to the end of `~/.config/fcitx5/conf/unikey.conf`. For example,
if Fcitx identifies two troublesome clients as `my-editor` and
`gtk3-im:my-editor`, use

```ini
[PreeditApplications]
0=my-editor
1=gtk3-im:my-editor
```

Use the program shown for the focused context in Fcitx DebugInfo. Names
are case-sensitive, including any frontend prefix. This list is empty by
default. A match disables both immediate commits and re-editing existing
text, including the experimental Writer and VS Code options. Other apps
keep their own delivery mode. Reload the Fcitx configuration after editing.

In ordinary Firefox Wayland fields, the addon checks the word and caret
before rewriting. If feedback is too late or ambiguous, a tone digit may
remain literal or Shift+Shift may leave the word intact. For consistent
preedit throughout a session, disable both Immediate Commit and Modify
Surrounding Text. See the [editing decisions](docs/adr/0003-composition-and-client-editing.md)
and the [application tests](scripts/input-lab/README.md).

## Portable editing core

The [C++20 editor](core/README.md) supports two hosts and two Vietnamese
composers. The defaults remain Fcitx5 and UniKey.

| Host | UniKey | [Standalone VNI](vni/README.md) |
| --- | --- | --- |
| Fcitx5 | Existing input methods and settings | Select VNI, Unicode and enable `StandaloneVNI` |
| [Native IBus](ibus/README.md) | `fcitx5-unikey-telex` or `fcitx5-unikey-vni` | `viet-vni` |

The independent composer is experimental. It uses traditional tone placement
and supports NFC Vietnamese text. UniKey-specific options such as spell
checking, macros and modern tone placement have no effect on it. Other
input methods and character sets continue to use UniKey.

Configure `-DENABLE_IBUS=ON` to build the native IBus host. The engines
listed above use preedit. [Immediate Commit variants](ibus/README.md)
are available separately.
The [input compatibility lab](scripts/input-lab/README.md) exercises each
combination in private desktop sessions.

## Requirements

This project requires a modern Linux environment with Fcitx 5 development headers.

- **Fcitx 5**: Version 5.1.13 or newer is recommended.
- **C++ Standard**: C++20 (GCC 12+ or Clang 14+).
- **Qt 6**: For macro and keymap editors (optional, can be disabled).

### Verified Distributions
- **Arch Linux**: Builds successfully with latest `fcitx5` (5.1.17+).
- **Debian Testing/Unstable (Sid)**: Verified to work with Fcitx 5 (5.1.17).
- **Fedora**: Supported.
- *Note: Ubuntu 24.04 and earlier may require manual backporting of Fcitx 5 as they ship older versions (5.1.7).*

## Build and Install

> [!IMPORTANT]
> This package provides the same components as the official `fcitx5-unikey`. To avoid file conflicts and ensure correct behavior, you **must uninstall the official package** before installing this fork.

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

### Building

```bash
mkdir build && cd build
cmake .. -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
sudo make install
```

### Build Options

- `-DENABLE_QT=On/Off`: Enable/Disable Qt6-based editors (Default: `On`).
- `-DENABLE_TEST=On/Off`: Build unit tests (Default: `On`).

## Development

To run tests:
```bash
cd build
ctest --output-on-failure
```

For more detailed development information, see [AGENTS.md](AGENTS.md).

## License

This project is released under **GPLv2+**.
The core Unikey engine included in the `unikey/` directory may have its own licensing terms; please refer to the files in that directory for details.
