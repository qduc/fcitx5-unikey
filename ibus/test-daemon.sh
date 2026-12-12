#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu

runtime=$(mktemp -d /tmp/unikey-ibus.XXXXXX)
cleanup() {
    if [ -n "${daemon_pid:-}" ]; then
        kill "$daemon_pid" 2>/dev/null || true
        wait "$daemon_pid" 2>/dev/null || true
    fi
    rm -rf "$runtime"
}
trap cleanup EXIT
trap 'exit 1' INT TERM

export XDG_CACHE_HOME="$runtime/cache"
export XDG_CONFIG_HOME="$runtime/config"
export XDG_DATA_HOME="$runtime/data"
export XDG_RUNTIME_DIR="$runtime"
export GSETTINGS_BACKEND=memory
unset IBUS_USE_PORTAL DISPLAY WAYLAND_DISPLAY
export IBUS_COMPONENT_PATH="$2"
export IBUS_ADDRESS_FILE="$runtime/bus-address"
export IBUS_ADDRESS="unix:path=$runtime/bus"
daemon_log=${UNIKEY_IBUS_LOG:-"$runtime/daemon.log"}
if [ "${UNIKEY_IBUS_TRACE:-}" = 1 ]; then
    daemon_verbose=--verbose
fi
"$1" --address="$IBUS_ADDRESS" --single --emoji-extension=disable --cache=none ${daemon_verbose:-} >"$daemon_log" 2>&1 &
daemon_pid=$!

shift 2
if ! "$@"; then
    cat "$daemon_log"
    exit 1
fi
