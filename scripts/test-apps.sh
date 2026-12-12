#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(realpath "${BUILD_DIR:-build}")
immediate_commit=${IMMEDIATE_COMMIT:-True}
writer_fcitx=False
for option in "$@"; do
  if [[ $option == --writer-fcitx ]]; then
    writer_fcitx=True
  fi
done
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
app_composer=${APP_COMPOSER:-all}
case "$app_composer" in
  all) composers=(unikey-vni standalone-vni telex) ;;
  unikey-vni|standalone-vni|telex) composers=("$app_composer") ;;
  *) echo 'APP_COMPOSER must be all, unikey-vni, standalone-vni or telex.' >&2; exit 2 ;;
esac
test_home=$(mktemp -d /tmp/unikey-apps.XXXXXXXX)
trap 'rm -rf -- "$test_home"' EXIT
logs=$(mktemp -d "$build/apps-test.XXXXXXXX")
echo "Desktop app reports: $logs"
{
  kwin_wayland --version
  fcitx5 --version
  sha256sum "$build/bin/libunikey.so"
  if command -v rpm >/dev/null; then
    rpm -q kwrite kate code konsole libreoffice-writer libreoffice-gtk3 libreoffice-kf6 \
      gtk3 qt6-qtbase qt6-qtwayland fcitx5-qt6 || true
  fi
} >"$logs/versions.txt"
status=0
for composer in "${composers[@]}"; do
  home="$test_home/$composer"
  config="$home/.config/fcitx5"
  data="$home/.local/share/fcitx5"
  session_logs="$logs/$composer"
  mkdir -m700 -p "$home/runtime" "$config/conf" "$data/"{addon,inputmethod} "$session_logs"
  cp "$build/src/unikey-addon.conf" "$data/addon/unikey.conf"
  cp "$build/src/unikey.conf" "$data/inputmethod/"
  printf '[Hotkey]\nAltTriggerKeys=\n' >"$config/config"
  cat >"$config/profile" <<'PROFILE'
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
  input_method=VNI
  standalone=False
  case "$composer" in
    standalone-vni) standalone=True ;;
    telex) input_method=Telex ;;
  esac
  cat >"$config/conf/unikey.conf" <<CONF
InputMethod=$input_method
StandaloneVNI=$standalone
ImmediateCommit=$immediate_commit
ModifySurroundingText=$immediate_commit
LibreOfficeDirectEditing=$writer_fcitx
SpellCheck=True
AutoNonVnRestore=True
Macro=False
ProcessWAtBegin=False
CONF
  if [[ ${TRACE_EDITS:-0} == 1 ]]; then
    printf '%s\n' '#!/bin/sh' 'exec /usr/bin/fcitx5 --verbose unikey=5' >"$home/trace-fcitx"
    chmod +x "$home/trace-fcitx"
  fi
  echo "$composer ImmediateCommit=$immediate_commit"
  session_status=0
  env -i PATH=/usr/bin:/bin LANG=C.UTF-8 HOME="$home" XDG_RUNTIME_DIR="$home/runtime" \
    FCITX_ADDON_DIRS="$build/bin:$(pkg-config --variable=libdir Fcitx5Core)/fcitx5" \
    LIBGL_ALWAYS_SOFTWARE=1 APP_COMPOSER="$composer" IMMEDIATE_COMMIT="$immediate_commit" \
    dbus-run-session -- /usr/bin/python3 -Bu scripts/browser/apps.py "$session_logs" "$@" \
      >"$session_logs/results.txt" 2>"$session_logs/session.log" || session_status=$?
  cat "$session_logs/results.txt"
  if (( session_status )); then
    status=$session_status
    tail -12 "$session_logs/session.log" >&2
  fi
done
exit "$status"
