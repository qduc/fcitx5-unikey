#!/usr/bin/env bash
set -euo pipefail
work=$(dirname "$(realpath "$0")")
if [[ ${1:-} != --version ]]; then
    [[ -n ${XDG_RUNTIME_DIR:-} && $HOME == /tmp/unikey-* ]]
    config="$HOME/.config"
    mkdir -p "$config"
    {
        printf '[Plugins]\n'
        shopt -s nullglob
        for plugin in "$(qtpaths6 --query QT_INSTALL_PLUGINS)"/kwin/plugins/*.so; do
            name=${plugin##*/}
            if [[ $name != eis.so ]]; then
                printf '%sEnabled=false\n' "${name%.so}"
            fi
        done
    } > "$config/kwinrc"
fi
export QT_PLUGIN_PATH="$work/build-kwin/bin"
exec "$work/build-kwin/bin/kwin_wayland" "$@"
