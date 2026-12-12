#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
build=$(realpath "${BUILD_DIR:-build}")
for path in bin/libunikey.so src/unikey-addon.conf src/unikey.conf; do
    if [[ ! -r "$build/$path" ]]; then
        echo "Build the project first. Missing $build/$path." >&2
        exit 1
    fi
done
case ${APP_COMPOSER:-all} in
    all) composers=(unikey-vni standalone-vni telex) ;;
    unikey-vni|standalone-vni|telex) composers=("$APP_COMPOSER") ;;
    *) echo 'APP_COMPOSER must be all, unikey-vni, standalone-vni or telex.' >&2; exit 2 ;;
esac
editing=${SDL_DELIVERY:-preedit}
case $editing in
    preedit) immediate=False ;;
    immediate|stock) editing=immediate; immediate=True ;;
    targeted) immediate=True ;;
    *) echo 'SDL_DELIVERY must be preedit, immediate or targeted.' >&2; exit 2 ;;
esac
fixture=scripts/input-lab/sdl/client.c
logs=$(mktemp -d "$build/sdl-lab.XXXXXXXX")
case ${SDL_API:-3} in
    2)
        pc=sdl2
        if ! pkg-config --exists "$pc"; then
            pc=sdl2-compat
        fi
        if [[ -n ${SDL2_LIBRARY_DIR:-} ]]; then
            sdl2_dir=$(realpath -- "$SDL2_LIBRARY_DIR")
            cc -std=c11 -Wall -Wextra "$fixture" -o "$logs/sdl-client" \
                $(pkg-config --cflags "$pc") -Wl,-rpath,"$sdl2_dir" -L"$sdl2_dir" -l:libSDL2-2.0.so.0
        else
            cc -std=c11 -Wall -Wextra "$fixture" -o "$logs/sdl-client" $(pkg-config --cflags --libs "$pc")
        fi
        ;;
    3)
        if [[ -n ${SDL3_INCLUDE:-} ]]; then
            cc -std=c11 -Wall -Wextra -DLAB_SDL3 -I"$SDL3_INCLUDE" "$fixture" \
                -o "$logs/sdl-client" -l:libSDL3.so.0
        else
            pc=sdl3
            cc -std=c11 -Wall -Wextra -DLAB_SDL3 "$fixture" \
                -o "$logs/sdl-client" $(pkg-config --cflags --libs "$pc")
        fi
        ;;
    *) echo 'SDL_API must be 2 or 3.' >&2; exit 2 ;;
esac
echo "SDL reports: $logs"
{
    printf 'SDL_DELIVERY=%s\n' "$editing"
    fcitx5 --version
    sha256sum "$build/bin/libunikey.so"
    ldd "$logs/sdl-client"
} >"$logs/versions.txt" 2>&1
test_home=$(mktemp -d /tmp/unikey-sdl.XXXXXXXX)
trap 'rm -rf -- "$test_home"' EXIT
status=0
for composer in "${composers[@]}"; do
    home="$test_home/$composer"
    config="$home/.config/fcitx5"
    data="$home/.local/share/fcitx5"
    report="$logs/$composer"
    mkdir -m700 -p "$home/runtime" "$config/conf" "$data/"{addon,inputmethod} "$report"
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
    method=VNI
    standalone=False
    case $composer in
        standalone-vni) standalone=True ;;
        telex) method=Telex ;;
    esac
    cat >"$config/conf/unikey.conf" <<CONF
InputMethod=$method
StandaloneVNI=$standalone
ImmediateCommit=$immediate
ModifySurroundingText=$immediate
SpellCheck=True
AutoNonVnRestore=True
Macro=False
ProcessWAtBegin=False
CONF
    if [[ $editing == targeted ]]; then
        printf '\n[PreeditApplications]\n0=sdl-client\n' >>"$config/conf/unikey.conf"
    fi
    if [[ ${SDL_TRACE_ENGINE:-0} == 1 ]]; then
        cat >"$home/trace-fcitx" <<'TRACE'
#!/bin/sh
exec /usr/bin/fcitx5 --verbose 'unikey=5,waylandim=5,wayland=5' "$@"
TRACE
        chmod +x "$home/trace-fcitx"
    fi
    echo "$composer"
    result=0
    env -i PATH=/usr/bin:/bin LANG=C.UTF-8 HOME="$home" XDG_RUNTIME_DIR="$home/runtime" \
        PYTHONPATH="$PWD/scripts/browser:$PWD/scripts/input-lab" XVFB="${XVFB:-Xvfb}" \
        FCITX_ADDON_DIRS="$build/bin:$(pkg-config --variable=libdir Fcitx5Core)/fcitx5" \
        LIBGL_ALWAYS_SOFTWARE=1 APP_COMPOSER="$composer" \
        dbus-run-session -- /usr/bin/python3 -Bu scripts/input-lab/sdl/run.py \
        "$report" "$logs/sdl-client" "$@" >"$report/results.txt" 2>"$report/session.log" || result=$?
    cat "$report/results.txt"
    if (( result )); then
        status=$result
        tail -12 "$report/session.log" >&2
    fi
done
exit "$status"
