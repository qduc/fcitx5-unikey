#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "$0")/qduc-source.sh"

if (( $# > 1 )) || { (( $# == 1 )) && [[ $1 != --prepare ]]; }; then
    echo "Usage: $0 [--prepare]" >&2
    exit 2
fi

mkdir -p build-qduc-arch
cd build-qduc-arch
qduc_source "$PWD"
digest=$(sha256sum "$archive")
sed -e "s/@VERSION@/$version/g" -e "s/@SHA256@/${digest%% *}/g" \
    "$root/packaging/PKGBUILD.in" > PKGBUILD
if [[ ${1:-} != --prepare ]]; then
    makepkg --cleanbuild --force
fi
