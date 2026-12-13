# UniKey (qduc) packages

Run from the repository root on the target distribution. These are local,
unsigned test builds. They use the `ENABLE_QDUC` profile, with separate
`unikey-qduc` registrations, configuration and setup app. The original
`fcitx5-unikey` can remain installed. See the [Vietnamese setup and removal
guide](../docs/cai-dat.md#cài-unikey-qduc).

## Fedora

Build on the Fedora release you target. The workflow targets Fedora 44 and
45 on x86_64. Local verification covered the Fedora 45 package payload.

```bash
sudo dnf install rpm-build redhat-rpm-config gcc-c++ cmake make ninja-build \
  extra-cmake-modules pkgconf-pkg-config gettext fcitx5-devel qt6-qtbase-devel \
  desktop-file-utils tar gzip
bash packaging/build-rpm.sh
sudo dnf install ./build-qduc-rpm/x86_64/fcitx5-unikey-qduc-[0-9]*.x86_64.rpm
```

The builder produces a source RPM and binary RPMs under `build-qduc-rpm/`.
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
sudo pacman -U ./build-qduc-arch/fcitx5-unikey-qduc-[0-9]*-x86_64.pkg.tar.zst
```

Use `bash packaging/build-arch.sh --prepare` to generate just the PKGBUILD
and its source tarball in `build-qduc-arch/`. To compile that snapshot on Arch,
run `makepkg --cleanbuild` in that directory. Local builds include uncommitted
source changes. The digest checks that the snapshot matches the recipe. It cannot verify publisher identity.

## Ubuntu 26.04

Build the UniKey (qduc) package on Ubuntu 26.04 with the Universe repository enabled.

```bash
sudo apt update
sudo apt install build-essential cmake dpkg-dev extra-cmake-modules gettext \
  libfcitx5core-dev libfcitx5utils-dev pkg-config qt6-base-dev
bash packaging/build-deb.sh
```

The script builds a Release configuration with `ENABLE_QDUC=ON`, stages the
installation under `/usr`, and resolves the shared-library dependencies from
the compiled addon and assistant with `dpkg-shlibdeps`. It writes
`fcitx5-unikey-qduc_<version>-1qduc1_<architecture>.deb` to `build-qduc-deb/`. Pass an
output directory as the first argument to choose a different location.

```bash
sudo apt install ./build-qduc-deb/fcitx5-unikey-qduc_*.deb
unikey-qduc-setup
```

The `Thiết lập UniKey (qduc)` launcher is available from the desktop applications menu.
The package can be installed alongside Ubuntu's `fcitx5-unikey`. Use
`sudo apt remove fcitx5-unikey-qduc` to remove the fork.

## Verification

Every recipe runs the desktop guidance tests. To run them separately on any
supported build host with the development packages installed, use

```bash
cmake -S . -B build-qduc -DENABLE_QDUC=ON
cmake --build build-qduc --target check-unikey-qduc-setup
```

The [package workflow](../.github/workflows/qduc.yml) builds per distribution
and runs the installed-package test with the distribution's UniKey addon.
See the workflow for the Xvfb, D-Bus and clipboard tools for each platform.
With both addons and these tools installed, run `bash setup/test.sh`.

The test uses a temporary home, a private session bus and Xvfb. It verifies
Telex, VNI and VIQR in the assistant, removes the fork from the group and compares
the remaining input methods and original UniKey settings with their initial
values. It does not test login integration, Wayland or browser behavior.
The [acceptance workflow](../.github/workflows/verify-release.yml) tests the
same package files in separate Fedora 44/45, Ubuntu 26.04 and Arch base
containers. It installs the fork with the native package manager and checks
linked libraries before installing test tools. It tests typing without stock
UniKey, then with it, reloads VIQR settings in a fresh Fcitx session, and
removes the fork while checking the stock registration. Never run
`verify-package.sh` on a workstation: it installs and removes system packages.

To test the **published** binaries rather than build from source, run
`gh workflow run verify-release.yml --ref master` in this repository. This
downloads the latest release anonymously, checks the four filenames and
checksums, and checks the five README links. If an earlier release exists,
it also installs that version, saves settings, upgrades to the latest package
and checks the saved configuration and typing. See the job summaries for
results. [5.1.13-1 passed on all four targets](https://github.com/qduc/fcitx5-unikey/actions/runs/49097009887);
there was no previous release to upgrade from. These are Xvfb tests, not
desktop, Wayland, reboot or browser qualification.

The [weekly check](../.github/workflows/weekly.yml) runs the same public
verification on Tuesdays at 04:23 UTC. A failure opens or updates one tracking
issue; the next successful scheduled run closes it. Inspect the failing step
before treating network, mirror or runner problems as package regressions.

## Publishing

Update the source and package versions first. For revision N use RPM
`N.qduc`, Arch `pkgrel=N` and Debian `1qducN`. Push a new `qduc-X.Y.Z-N`
tag higher than the latest release. Branch builds run clean acceptance but
keep artifacts in Actions. Release tags additionally check filenames and
upgrade from the latest public version before publishing the tested files
and `SHA256SUMS` to [GitHub Releases](https://github.com/qduc/fcitx5-unikey/releases).
After publication the workflow downloads the files again, compares checksums
with the tested bundle and updates the version and links in [README.md](../README.md)
on `master`. If that final step fails, the release is already public: check
the downloads and repair the README rather than recreating the tag.
