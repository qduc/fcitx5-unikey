#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
default_build=build
if [[ ${VNI_HOST:-fcitx} == ibus ]]; then
    default_build=build-ibus
fi
mkdir -p "${BUILD_DIR:-$default_build}"
build=$(realpath "${BUILD_DIR:-$default_build}")
logs=$(mktemp -d "$build/input-lab.XXXXXXXX")
home=$(mktemp -d /tmp/unikey-lab.XXXXXXXX)
trap 'rm -rf -- "$home"' EXIT
echo "Input lab reports: $logs"
im=inputprobe
immediate=True
addon_dir="$home"
for option in "$@"; do
    case "$option" in
        --vni) im=unikey ;;
        --preedit) immediate=False ;;
    esac
done
composer=${VNI_COMPOSER:-unikey}
case "$composer" in
    unikey) standalone=False; engine=fcitx5-unikey-vni ;;
    standalone) standalone=True; engine=viet-vni ;;
    *) echo "Unknown VNI_COMPOSER: $composer" >&2; exit 2 ;;
esac
if [[ ${VNI_HOST:-fcitx} == ibus && $im == unikey ]]; then
    CCACHE_DISABLE=1 cmake --build "$build" --target ibus-engine-fcitx5-unikey --parallel 6 >"$logs/build.log" 2>&1 || {
        cat "$logs/build.log" >&2
        exit 1
    }
    component=$(find "$build/ibus/components" -name fcitx5-unikey.xml -print -quit)
    test -n "$component" || { echo "Configure ENABLE_IBUS=ON and ENABLE_TEST=ON" >&2; exit 2; }
    { kwin_wayland --version; ibus-daemon --version; } >"$logs/versions.txt"
    env -i ELECTRON="${ELECTRON:-electron}" PATH=/usr/bin:/bin HOME="$home" LANG=C.UTF-8 \
        PYTHONPATH="$PWD/scripts/browser" LIBGL_ALWAYS_SOFTWARE=1 VNI_COMPOSER="$composer" \
        VNI_IMMEDIATE_COMMIT=False NATIVE_IBUS="$engine" \
        dbus-run-session -- sh ibus/test-daemon.sh /usr/bin/ibus-daemon "$(dirname "$component")" \
        /usr/bin/python3 -Bu scripts/input-lab/run.py "$logs" "$@" 2>"$logs/session.log"
    exit 0
elif [[ ${VNI_HOST:-fcitx} != fcitx ]]; then
    echo "VNI_HOST must be fcitx or ibus (requires --vni)" >&2
    exit 2
fi
data="$home/.local/share/fcitx5"
config="$home/.config/fcitx5"
mkdir -p "$data"/{addon,inputmethod} "$config/conf"
if [[ $im == unikey ]]; then
    CCACHE_DISABLE=1 cmake --build "$build" --parallel 6 >"$logs/build.log" 2>&1 || {
        cat "$logs/build.log" >&2
        exit 1
    }
    cp "$build/src/unikey-addon.conf" "$data/addon/unikey.conf"
    cp "$build/src/unikey.conf" "$data/inputmethod/unikey.conf"
    addon_dir="$build/bin"
    # Let the engine receive both Shift taps instead of toggling keyboard-us.
    printf '[Hotkey]\nAltTriggerKeys=\n' > "$config/config"
    cat > "$config/conf/unikey.conf" <<CONF
InputMethod=VNI
StandaloneVNI=$standalone
ImmediateCommit=$immediate
Macro=False
ProcessWAtBegin=False
ModifySurroundingText=$immediate
SpellCheck=True
AutoNonVnRestore=True
CONF
else
    c++ -std=c++20 -shared -fPIC scripts/input-lab/probe.cpp \
        $(pkg-config --cflags --libs Fcitx5Core) -o "$home/libinputprobe.so"
    cat > "$data/addon/inputprobe.conf" <<'CONF'
[Addon]
Name=Input probe
Category=InputMethod
Library=libinputprobe
Type=SharedLibrary
OnDemand=True
Enabled=True
CONF
    cat > "$data/inputmethod/inputprobe.conf" <<'CONF'
[InputMethod]
Name=Input probe
LangCode=vi
Addon=inputprobe
CONF
fi
cat > "$config/profile" <<CONF
[Groups/0]
Name=Default
Default Layout=us
DefaultIM=$im
[Groups/0/Items/0]
Name=keyboard-us
[Groups/0/Items/1]
Name=$im
[GroupOrder]
0=Default
CONF
{
    kwin_wayland --version
    printf "FIREFOX_DISABLE_WAYLAND_VSYNC=%s\n" "${FIREFOX_DISABLE_WAYLAND_VSYNC:-0}"
    printf "Fcitx5 "
    fcitx5 --version
} > "$logs/versions.txt"
if [[ ${TRACE_EDITS:-0} == 1 ]]; then
  printf '%s\n' '#!/bin/sh' 'exec /usr/bin/fcitx5 --verbose unikey=5' >"$home/trace-fcitx"
  chmod +x "$home/trace-fcitx"
fi
env -i TRACE_WAYLAND="${TRACE_WAYLAND:-0}" FIREFOX_DISABLE_WAYLAND_VSYNC="${FIREFOX_DISABLE_WAYLAND_VSYNC:-0}" ELECTRON="${ELECTRON:-electron}" PATH=/usr/bin:/bin HOME="$home" XDG_RUNTIME_DIR="$home" LANG=C.UTF-8 \
    PYTHONPATH="$PWD/scripts/browser" LIBGL_ALWAYS_SOFTWARE=1 \
    VNI_COMPOSER="$composer" VNI_IMMEDIATE_COMMIT="$immediate" FCITX_ADDON_DIRS="$addon_dir:$(pkg-config --variable=libdir Fcitx5Core)/fcitx5" \
    dbus-run-session -- /usr/bin/python3 -Bu scripts/input-lab/run.py "$logs" "$@" 2>"$logs/session.log"
