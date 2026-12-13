#!/usr/bin/env bash
# Run on the Actions host, not in the distribution under test.
set -euo pipefail
tag=$1
dir=$2
[[ $tag =~ ^qduc-([0-9]+\.[0-9]+\.[0-9]+)-([0-9]+)$ ]]
v=${BASH_REMATCH[1]}
r=${BASH_REMATCH[2]}
p=fcitx5-unikey-qduc
files=("$p-$v-$r.qduc.fc"{44,45}.x86_64.rpm "$p-$v-$r-x86_64.pkg.tar.zst" "${p}_${v}-1qduc${r}_amd64.deb")
mkdir -p "$dir"
cd "$dir"
if [[ ${3:-} == download ]]; then
    for file in SHA256SUMS "${files[@]}"; do
        curl -q -fsSL --retry 3 --max-time 90 -o "$file" \
            "https://github.com/$GITHUB_REPOSITORY/releases/download/$tag/$file"
    done
fi
# Check exactly the expected paths, not arbitrary filenames from a manifest.
sha256sum "${files[@]}" | sort > ../expected-sums
sort SHA256SUMS | diff -u ../expected-sums -
sha256sum --check SHA256SUMS
