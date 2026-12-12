#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(realpath "${BUILD_DIR:-build}")
CCACHE_DISABLE=1 cmake --build "$build" --parallel 6 >"$build/browser-build.log"
home=$(mktemp -d /tmp/unikey-browser.XXXXXXXX)
trap 'rm -rf -- "$home"' EXIT
logs=$(mktemp -d "$build/browser-test.XXXXXXXX")
echo "Logs: $logs"
mkdir -p "$home/.config/fcitx5/conf" "$home/.local/share/fcitx5/"{addon,inputmethod}
cp "$build/src/unikey-addon.conf" "$home/.local/share/fcitx5/addon/unikey.conf"
cp "$build/src/unikey.conf" "$home/.local/share/fcitx5/inputmethod/"
cat >"$home/.config/fcitx5/profile" <<'EOF'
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
EOF
printf 'InputMethod=VNI\nImmediateCommit=True\nMacro=False\nProcessWAtBegin=False\nModifySurroundingText=True\nSpellCheck=True\nAutoNonVnRestore=True\n' >"$home/.config/fcitx5/conf/unikey.conf"
if [[ ${TRACE_EDITS:-0} == 1 ]]; then
  printf '%s\n' '#!/bin/sh' 'exec /usr/bin/fcitx5 --verbose unikey=5' >"$home/trace-fcitx"
  chmod +x "$home/trace-fcitx"
fi
status=0
env -i PASSAGE_REPEATS="${PASSAGE_REPEATS:-20}" TRACE_WAYLAND="${TRACE_WAYLAND:-0}" \
  FIREFOX_DISABLE_WAYLAND_VSYNC="${FIREFOX_DISABLE_WAYLAND_VSYNC:-0}" \
  PATH=/usr/bin:/bin LANG=C.UTF-8 HOME="$home" XDG_RUNTIME_DIR="$home" \
  FCITX_ADDON_DIRS="$build/bin:/usr/lib64/fcitx5" LIBGL_ALWAYS_SOFTWARE=1 \
  dbus-run-session -- /usr/bin/python3 -Bu scripts/browser/run.py "$logs" "$@" >"$logs/results.txt" 2>"$logs/session.log" || status=$?
cat "$logs/results.txt"
exit "$status"
