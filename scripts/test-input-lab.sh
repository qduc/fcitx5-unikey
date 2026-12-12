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
method=VNI
immediate=True
ibus_immediate=False
addon_dir="$home"
for option in "$@"; do
    case "$option" in
        --vni) im=unikey ;;
        --telex) im=unikey; method=Telex ;;
        --preedit) immediate=False ;;
        --ibus-immediate) ibus_immediate=True ;;
    esac
done
composer=${VNI_COMPOSER:-unikey}
preedit_app=${LAB_PREEDIT_APPLICATION:-}
if [[ -n $preedit_app ]]; then
    if [[ ${VNI_HOST:-fcitx} != fcitx || $im != unikey || $preedit_app =~ [[:cntrl:]] ||
          $preedit_app == *\\* || $preedit_app == ' '* || $preedit_app == *' ' ]]; then
        echo 'LAB_PREEDIT_APPLICATION needs a single plain Fcitx program name and --vni or --telex.' >&2
        exit 2
    fi
fi
client_env=(LAB_WEBKIT_ADAPTER="${LAB_WEBKIT_ADAPTER:-0}"
            LAB_PREEDIT_APPLICATION="$preedit_app"
            LAB_WEBKIT_LIBRARY_DIR="${LAB_WEBKIT_LIBRARY_DIR:-}"
            LAB_GTK3_MODULE_CACHE="${LAB_GTK3_MODULE_CACHE:-}"
            LAB_GTK4_MODULE_PATH="${LAB_GTK4_MODULE_PATH:-}"
            LAB_GTK4_LIBRARY_DIR="${LAB_GTK4_LIBRARY_DIR:-}"
            LAB_QT_IBUS_PORTAL="${LAB_QT_IBUS_PORTAL:-0}"
            XVFB="${XVFB:-Xvfb}" SWAY="${SWAY:-sway}" TRACE_WAYLAND="${TRACE_WAYLAND:-0}"
            LAB_QT5_PYTHON="${LAB_QT5_PYTHON:-}" LAB_QT5_PATH="${LAB_QT5_PATH:-}"
            LAB_QT5_PLUGINS="${LAB_QT5_PLUGINS:-}" LAB_QT6_PLUGINS="${LAB_QT6_PLUGINS:-}")
record_build() {
    local artifact=$1
    shift
    {
        printf 'host=%s composer=%s command=' "${VNI_HOST:-fcitx}" "$composer"
        printf '%q ' scripts/test-input-lab.sh "$@"
        printf '\n'
        if git rev-parse --verify HEAD 2>/dev/null; then
            git diff --quiet HEAD -- src core vni ibus unikey scripts || echo "modified checkout"
        fi
        sha256sum "$artifact"
        printf 'LAB_PREEDIT_APPLICATION=%q\n' "$preedit_app"
        printf 'LAB_GTK3_MODULE_CACHE=%s\n' "${LAB_GTK3_MODULE_CACHE:-}"
        printf 'LAB_GTK4_MODULE_PATH=%s\n' "${LAB_GTK4_MODULE_PATH:-}"
        printf 'LAB_GTK4_LIBRARY_DIR=%s\n' "${LAB_GTK4_LIBRARY_DIR:-}"
        printf 'LAB_WEBKIT_LIBRARY_DIR=%s\n' "${LAB_WEBKIT_LIBRARY_DIR:-}"
        printf 'LAB_QT_IBUS_PORTAL=%s LAB_WEBKIT_ADAPTER=%s\n' \
            "${LAB_QT_IBUS_PORTAL:-0}" "${LAB_WEBKIT_ADAPTER:-0}"
        printf 'LAB_QT5_PLUGINS=%s LAB_QT6_PLUGINS=%s LAB_FCITX_IBUS_DIR=%s\n' \
            "${LAB_QT5_PLUGINS:-}" "${LAB_QT6_PLUGINS:-}" "${LAB_FCITX_IBUS_DIR:-}"
    } >> "$logs/versions.txt"
}
case "$composer" in
    unikey) standalone=False; engine=fcitx5-unikey-vni ;;
    standalone) standalone=True; engine=viet-vni ;;
    *) echo "Unknown VNI_COMPOSER: $composer" >&2; exit 2 ;;
esac
if [[ $method == Telex ]]; then
    if [[ $standalone == True ]]; then
        echo "Telex requires the UniKey composer" >&2
        exit 2
    fi
    engine=fcitx5-unikey-telex
fi
if [[ ${VNI_HOST:-fcitx} == ibus && $im == unikey ]]; then
    if [[ $ibus_immediate == True ]]; then
        engine="$engine-immediate"
    fi
    CCACHE_DISABLE=1 flock "$build/.input-lab-build.lock" cmake --build "$build" --target ibus-engine-fcitx5-unikey --parallel 6 >"$logs/build.log" 2>&1 || {
        cat "$logs/build.log" >&2
        exit 1
    }
    component=$(find "$build/ibus/components" -name fcitx5-unikey.xml -print -quit)
    test -n "$component" || { echo "Configure ENABLE_IBUS=ON and ENABLE_TEST=ON" >&2; exit 2; }
    ibus-daemon --version >"$logs/versions.txt"
    if [[ -n ${LAB_IBUS_SYNC_MODE:-} ]]; then
        if [[ ! $LAB_IBUS_SYNC_MODE =~ ^[012]$ ]]; then
            echo "LAB_IBUS_SYNC_MODE must be 0, 1 or 2" >&2
            exit 2
        fi
        client_env+=(IBUS_ENABLE_SYNC_MODE="$LAB_IBUS_SYNC_MODE")
        printf 'IBUS_ENABLE_SYNC_MODE=%s\n' "$LAB_IBUS_SYNC_MODE" >>"$logs/versions.txt"
    fi
    record_build "$build/bin/ibus-engine-fcitx5-unikey" "$@"
    env -i "${client_env[@]}" ELECTRON="${ELECTRON:-electron}" PATH=/usr/bin:/bin HOME="$home" LANG=C.UTF-8 \
        PYTHONPATH="$PWD/scripts/browser" LIBGL_ALWAYS_SOFTWARE=1 VNI_COMPOSER="$composer" \
        VNI_IMMEDIATE_COMMIT="$ibus_immediate" NATIVE_IBUS="$engine" \
        UNIKEY_IBUS_TRACE=1 UNIKEY_IBUS_LOG="$logs/ibus.log" \
        dbus-run-session -- sh ibus/test-daemon.sh /usr/bin/ibus-daemon "$(dirname "$component")" \
        /usr/bin/python3 -Bu scripts/input-lab/run.py "$logs" "$@" 2>"$logs/session.log"
    exit 0
elif [[ ${VNI_HOST:-fcitx} != fcitx ]]; then
    echo "VNI_HOST must be fcitx or ibus (requires --vni or --telex)" >&2
    exit 2
fi
data="$home/.local/share/fcitx5"
config="$home/.config/fcitx5"
mkdir -p "$data"/{addon,inputmethod} "$config/conf"
if [[ $im == unikey ]]; then
    CCACHE_DISABLE=1 flock "$build/.input-lab-build.lock" cmake --build "$build" --parallel 6 >"$logs/build.log" 2>&1 || {
        cat "$logs/build.log" >&2
        exit 1
    }
    cp "$build/src/unikey-addon.conf" "$data/addon/unikey.conf"
    cp "$build/src/unikey.conf" "$data/inputmethod/unikey.conf"
    addon_dir="$build/bin"
    # Let the engine receive both Shift taps instead of toggling keyboard-us.
    printf '[Hotkey]\nAltTriggerKeys=\n' > "$config/config"
    cat > "$config/conf/unikey.conf" <<CONF
InputMethod=$method
StandaloneVNI=$standalone
ImmediateCommit=$immediate
Macro=False
ProcessWAtBegin=False
ModifySurroundingText=$immediate
SpellCheck=True
AutoNonVnRestore=True
CONF
    if [[ -n $preedit_app ]]; then
        printf '\n[PreeditApplications]\n0=%s\n' "$preedit_app" >> "$config/conf/unikey.conf"
    fi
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
    printf "FIREFOX_DISABLE_WAYLAND_VSYNC=%s\n" "${FIREFOX_DISABLE_WAYLAND_VSYNC:-0}"
    printf "Fcitx5 "
    fcitx5 --version
} > "$logs/versions.txt"
if [[ $im == unikey ]]; then
    record_build "$addon_dir/libunikey.so" "$@"
elif [[ -n ${LAB_WEBKIT_LIBRARY_DIR:-} ]]; then
    record_build "$home/libinputprobe.so" "$@"
fi
if [[ -n ${LAB_FCITX_IBUS_DIR:-} ]]; then
    addon_dir="$addon_dir:$(realpath -e "$LAB_FCITX_IBUS_DIR")"
fi
if [[ ${TRACE_EDITS:-0} == 1 ]]; then
  printf '%s\n' '#!/bin/sh' 'exec /usr/bin/fcitx5 --verbose unikey=5' >"$home/trace-fcitx"
  chmod +x "$home/trace-fcitx"
fi
env -i "${client_env[@]}" FIREFOX_DISABLE_WAYLAND_VSYNC="${FIREFOX_DISABLE_WAYLAND_VSYNC:-0}" ELECTRON="${ELECTRON:-electron}" PATH=/usr/bin:/bin HOME="$home" XDG_RUNTIME_DIR="$home" LANG=C.UTF-8 \
    PYTHONPATH="$PWD/scripts/browser" LIBGL_ALWAYS_SOFTWARE=1 \
    VNI_COMPOSER="$composer" VNI_IMMEDIATE_COMMIT="$immediate" FCITX_ADDON_DIRS="$addon_dir:$(pkg-config --variable=libdir Fcitx5Core)/fcitx5" \
    dbus-run-session -- /usr/bin/python3 -Bu scripts/input-lab/run.py "$logs" "$@" 2>"$logs/session.log"
