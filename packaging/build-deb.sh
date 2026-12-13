#!/usr/bin/env bash
set -euo pipefail

source_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
output_dir=${1:-build-qduc-deb}
mkdir -p -- "$output_dir"
output_dir=$(cd -- "$output_dir" && pwd)

package=fcitx5-unikey-qduc
architecture=$(dpkg-architecture -qDEB_HOST_ARCH)
multiarch=$(dpkg-architecture -qDEB_HOST_MULTIARCH)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

cmake -S "$source_dir" -B "$work/build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_INSTALL_LIBDIR="lib/$multiarch" \
    -DENABLE_QDUC=ON
cmake --build "$work/build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
cmake --build "$work/build" --target check-unikey-qduc-setup

version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$work/build/CMakeCache.txt")
version="$version-1qduc1"
dpkg --validate-version "$version"

stage="$work/stage"
DESTDIR="$stage" cmake --install "$work/build" --strip

doc_dir="$stage/usr/share/doc/$package"
install -Dm644 "$source_dir/packaging/copyright" "$doc_dir/copyright"
install -m644 "$source_dir"/LICENSES/*.txt "$doc_dir/"

# dpkg-shlibdeps reads the source control file to identify the package.
mkdir -p "$work/debian" "$stage/DEBIAN"
cat > "$work/debian/control" <<EOF
Source: $package
Section: utils
Priority: optional
Maintainer: Duc Nguyen <qduc159@gmail.com>

Package: $package
Architecture: any
Description: Vietnamese input method for Fcitx 5 with a setup assistant
EOF

shlibs=$(cd "$work" && dpkg-shlibdeps -O \
    -e"$stage/usr/lib/$multiarch/fcitx5/libunikey-qduc.so" \
    -e"$stage/usr/bin/unikey-qduc-setup")
shlibs=${shlibs#shlibs:Depends=}
test -n "$shlibs"

cat > "$stage/DEBIAN/control" <<EOF
Package: $package
Version: $version
Architecture: $architecture
Section: utils
Priority: optional
Maintainer: Duc Nguyen <qduc159@gmail.com>
Depends: fcitx5 (>= 5.1.13), fcitx5-frontend-qt6, im-config, zenity, qt6-qpa-plugins, $shlibs
Recommends: fcitx5-config-qt, fcitx5-frontend-gtk3, fcitx5-frontend-gtk4, qt6-wayland
Homepage: https://github.com/qduc/fcitx5-unikey
Description: Vietnamese input method for Fcitx 5 with a setup assistant
 UniKey (qduc) provides Vietnamese typing and an assistant for registering
 the input method in Fcitx 5. It can be installed alongside fcitx5-unikey.
EOF

filename="${package}_${version}_${architecture}.deb"
dpkg-deb --root-owner-group --build "$stage" "$work/$filename"
mv -f -- "$work/$filename" "$output_dir/$filename"
printf '%s\n' "$output_dir/$filename"
