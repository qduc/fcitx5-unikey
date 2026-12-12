#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(realpath "${BUILD_DIR:-build}")
immediate_commit=${IMMEDIATE_COMMIT:-True}
case "$immediate_commit" in
  True|False) ;;
  *) echo 'IMMEDIATE_COMMIT must be True or False.' >&2; exit 2 ;;
esac
for required in bin/libunikey.so src/unikey-addon.conf src/unikey.conf; do
  if [[ ! -r "$build/$required" ]]; then
    echo "Missing $build/$required. Build the project first." >&2
    exit 1
  fi
done
home=$(mktemp -d /tmp/unikey-apps.XXXXXXXX)
trap 'rm -rf -- "$home"' EXIT
logs=$(mktemp -d "$build/apps-test.XXXXXXXX")
echo "VNI ImmediateCommit=$immediate_commit. Logs: $logs"
mkdir -p "$home/.config/fcitx5/conf" "$home/.local/share/fcitx5/"{addon,inputmethod}
cp "$build/src/unikey-addon.conf" "$home/.local/share/fcitx5/addon/unikey.conf"
cp "$build/src/unikey.conf" "$home/.local/share/fcitx5/inputmethod/"
cat >"$home/.config/fcitx5/profile" <<'PROFILE'
[Groups/0]
Name=Default
Default Layout=us
DefaultIM=unikey

[Groups/0/Items/0]
Name=keyboard-us

[Groups/0/Items/1]
Name=unikey

[GroupOrder]
0=Default
PROFILE
printf 'InputMethod=VNI\nImmediateCommit=%s\nModifySurroundingText=True\nSpellCheck=True\nAutoNonVnRestore=True\nMacro=False\nProcessWAtBegin=False\n' "$immediate_commit" >"$home/.config/fcitx5/conf/unikey.conf"
status=0
env -i PATH=/usr/bin:/bin LANG=C.UTF-8 HOME="$home" XDG_RUNTIME_DIR="$home" \
  FCITX_ADDON_DIRS="$build/bin:/usr/lib64/fcitx5" LIBGL_ALWAYS_SOFTWARE=1 \
  dbus-run-session -- /usr/bin/python3 -Bu scripts/browser/apps.py "$logs" "$@" >"$logs/results.txt" 2>"$logs/session.log" || status=$?
cat "$logs/results.txt"
if (( status )); then
  tail -12 "$logs/session.log" >&2
fi
exit "$status"
