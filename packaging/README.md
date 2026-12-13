# UniKey Plus packages

Run from the repository root on the target distribution. These are local,
unsigned test builds. They use the `ENABLE_PLUS` profile, with separate
`unikeyplus` registrations, configuration and setup app. The original
`fcitx5-unikey` can remain installed. See the [Vietnamese setup and removal
guide](../docs/cai-dat.md#cài-unikey-plus).

## Fedora

Build on the Fedora release you target. The workflow targets Fedora 44 and
45 on x86_64. Local verification covered the Fedora 45 package payload.

```bash
sudo dnf install rpm-build redhat-rpm-config gcc-c++ cmake make ninja-build \
  extra-cmake-modules pkgconf-pkg-config gettext fcitx5-devel qt6-qtbase-devel \
  desktop-file-utils tar gzip
bash packaging/build-rpm.sh
sudo dnf install ./build-plus-rpm/x86_64/fcitx5-unikey-plus-[0-9]*.x86_64.rpm
```

The builder produces a source RPM and binary RPMs under `build-plus-rpm/`.
The install command excludes the debug packages. Pass a directory as the
builder's first argument to change the output location. Keep the spec version
in sync with CMake and increment Release when packaging revisions of the same version.

## Arch Linux

The Arch recipe uses a local source archive with a generated SHA-256 digest.
No AUR submission or public source tag is required. Run the builder as a regular
user on Arch x86_64. The workflow tests the package on rolling Arch.

```bash
sudo pacman -Syu --needed base-devel cmake extra-cmake-modules desktop-file-utils fcitx5 fcitx5-qt qt6-base
bash packaging/build-arch.sh
sudo pacman -U ./build-plus-arch/fcitx5-unikey-plus-[0-9]*-x86_64.pkg.tar.zst
```

Use `bash packaging/build-arch.sh --prepare` to generate just the PKGBUILD
and its source tarball in `build-plus-arch/`. To compile that snapshot on Arch,
run `makepkg --cleanbuild` in that directory. Local builds include uncommitted
source changes. The digest checks that the snapshot matches the recipe. It cannot verify publisher identity.

## Ubuntu 26.04

Build the UniKey Plus package on Ubuntu 26.04 with the Universe repository enabled.

```bash
sudo apt update
sudo apt install build-essential cmake dpkg-dev extra-cmake-modules gettext \
  libfcitx5core-dev libfcitx5utils-dev pkg-config qt6-base-dev
bash packaging/build-deb.sh
```

The script builds a Release configuration with `ENABLE_PLUS=ON`, stages the
installation under `/usr`, and resolves the shared-library dependencies from
the compiled addon and assistant with `dpkg-shlibdeps`. It writes
`fcitx5-unikey-plus_<version>_<architecture>.deb` to `build-plus-deb/`. Pass an
output directory as the first argument to choose a different location.

```bash
sudo apt install ./build-plus-deb/fcitx5-unikey-plus_*.deb
unikeyplus-setup
```

The `UniKey Plus` launcher is available from the desktop applications menu.
The package can be installed alongside Ubuntu's `fcitx5-unikey`. Use
`sudo apt remove fcitx5-unikey-plus` to remove Plus.

## Verification

Every recipe runs the desktop guidance tests. To run them separately on any
supported build host with the development packages installed, use

```bash
cmake -S . -B build-plus -DENABLE_PLUS=ON
cmake --build build-plus --target check-unikeyplus-setup
```

The [package workflow](../.github/workflows/plus.yml) builds per distribution
and runs the installed-package test with the distribution's UniKey addon.
See the workflow for the Xvfb, D-Bus and clipboard tools for each platform.
With both addons and these tools installed, run `bash setup/test.sh`.

The test uses a temporary home, a private session bus and Xvfb. It verifies
Telex, VNI and VIQR in the assistant, removes Plus from the group and compares
the remaining input methods and original UniKey settings with their initial
values. It does not test login integration, Wayland or browser behavior.
The Fedora and Arch jobs also remove the package and check that the distribution
registration remains.
