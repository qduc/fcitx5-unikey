#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
if (( $# < 2 )); then
    echo "Usage: $0 {keyboard-us|no-fcitx} APP [APP ...] [--repeat N] [--delay-ms N]" >&2
    exit 2
fi
mkdir -p "${BUILD_DIR:-build}"
logs=$(mktemp -d "$(realpath "${BUILD_DIR:-build}")/password-control.XXXXXXXX")
echo "Synthetic password control reports: $logs"
private_profile=$(mktemp -d /tmp/unikey-password.XXXXXXXX)
trap 'rm -rf -- "$private_profile"' EXIT
mkdir -p "$private_profile/.config/fcitx5"
cat > "$private_profile/.config/fcitx5/profile" <<'PROFILE'
[Groups/0]
Name=Default
Default Layout=us
DefaultIM=keyboard-us
[Groups/0/Items/0]
Name=keyboard-us
[GroupOrder]
0=Default
PROFILE
mkdir -p "$private_profile/.config/fcitx5/addon"
printf '%s\n' '[Addon]' 'Enabled=False' > "$private_profile/.config/fcitx5/addon/unikey.conf"
printf '%s\n' '#!/bin/sh' 'exec env WAYLAND_DEBUG=client /usr/bin/fcitx5' > "$private_profile/trace-fcitx"
chmod +x "$private_profile/trace-fcitx"
# Only use disposable inputs. Wayland debug logs can contain field data.
env -i PATH=/usr/bin:/bin HOME="$private_profile" XDG_RUNTIME_DIR="$private_profile" LANG=C.UTF-8 \
    PYTHONPATH="$PWD/scripts/input-lab:$PWD/scripts/browser" LIBGL_ALWAYS_SOFTWARE=1 \
    ELECTRON="${ELECTRON:-electron}" TRACE_WAYLAND=1 WAYLAND_DEBUG=server \
    dbus-run-session -- python3 -Bu "$PWD/scripts/input-lab/electron-fixes/password-controls.py" "$logs" "$@" 2>"$logs/session.log"
