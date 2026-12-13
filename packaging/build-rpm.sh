#!/usr/bin/env bash
set -euo pipefail
source "$(dirname -- "$0")/plus-source.sh"

out=${1:-build-plus-rpm}
mkdir -p -- "$out"
out=$(cd -- "$out" && pwd)
spec="$root/packaging/$name.spec"
if [[ $(rpmspec -q --srpm --qf '%{version}' "$spec") != "$version" ]]; then
    echo "Update the RPM spec version to $version." >&2
    exit 1
fi
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
plus_source "$work"
rpmbuild -ba --define "_tmppath $work" --define "_topdir $work" --define "_sourcedir $work" \
    --define "_rpmdir $out" --define "_srcrpmdir $out" \
    --define "_smp_ncpus_max ${CMAKE_BUILD_PARALLEL_LEVEL:-4}" "$spec"
