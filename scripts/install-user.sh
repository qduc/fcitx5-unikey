#!/usr/bin/env bash
# Override an existing system Fcitx5 UniKey installation for this account.
set -euo pipefail
cd "$(dirname "$0")/.."
build=${BUILD_DIR:-build}
lib="$HOME/.local/lib/fcitx5-unikey"
addon="${XDG_DATA_HOME:-$HOME/.local/share}/fcitx5/addon"
conf="$addon/unikey.conf"
managed="Library=$lib/libunikey"
if [[ -e "$conf" || -L "$conf" ]]; then
    grep -Fxq "$managed" "$conf" || { echo "Unmanaged $conf, stopping." >&2; exit 1; }
fi
case ${1:-install} in
    rollback)
        if [[ -f "$conf" ]]; then
            mv --backup=numbered "$conf" "$conf.disabled"
        fi
        echo 'System UniKey will load at next login.'
        ;;
    install)
        [[ -f "$build/bin/libunikey.so" ]]
        grep -Fxq 'Library=libunikey' "$build/src/unikey-addon.conf"
        mkdir -p "$lib" "$addon"
        module=$(mktemp "$lib/.stage.XXXXXXXX")
        descriptor=$(mktemp "$addon/.stage.XXXXXXXX")
        trap 'rm -f -- "$module" "$descriptor"' EXIT
        install -m755 "$build/bin/libunikey.so" "$module"
        while IFS= read -r line || [[ -n "$line" ]]; do
            if [[ "$line" == Library=libunikey ]]; then line=$managed; fi
            printf '%s\n' "$line"
        done <"$build/src/unikey-addon.conf" >"$descriptor"
        mv -T "$module" "$lib/libunikey.so"
        mv -T "$descriptor" "$conf"
        echo "Installed $lib/libunikey.so for next login."
        ;;
    *) echo "Usage: $0 [install|rollback]" >&2; exit 2 ;;
esac
