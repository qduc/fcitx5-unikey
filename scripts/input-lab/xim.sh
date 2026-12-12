#!/usr/bin/env bash
set -euo pipefail
fixture=$1
shift
case $fixture in
    java)
        report_name=swing
        label=Swing
        version=(java -version)
        ;;
    wine)
        report_name=notepad
        label='Wine Notepad'
        version=(wine --version)
        ;;
esac
cd "$(dirname "$0")/../.."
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
test_home=$(mktemp -d "/tmp/unikey-$report_name.XXXXXXXX")
trap 'rm -rf -- "$test_home"' EXIT
logs=$(mktemp -d "$build/$report_name-lab.XXXXXXXX")
echo "$label XIM reports: $logs"
{ "${version[@]}"; fcitx5 --version; sha256sum "$build/bin/libunikey.so"; } >"$logs/versions.txt" 2>&1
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
ImmediateCommit=True
ModifySurroundingText=True
SpellCheck=True
AutoNonVnRestore=True
Macro=False
ProcessWAtBegin=False
CONF
    echo "$composer"
    result=0
    env -i PATH=/usr/bin:/bin LANG=C.UTF-8 HOME="$home" XDG_RUNTIME_DIR="$home/runtime" \
        PYTHONPATH="$PWD/scripts/browser:$PWD/scripts/input-lab" XVFB="${XVFB:-Xvfb}" \
        FCITX_ADDON_DIRS="$build/bin:$(pkg-config --variable=libdir Fcitx5Core)/fcitx5" \
        LIBGL_ALWAYS_SOFTWARE=1 APP_COMPOSER="$composer" \
        dbus-run-session -- /usr/bin/python3 -Bu "scripts/input-lab/$fixture/run.py" "$report" "$@" \
        >"$report/results.txt" 2>"$report/session.log" || result=$?
    cat "$report/results.txt"
    if (( result )); then
        status=$result
        tail -12 "$report/session.log" >&2
    fi
done
exit "$status"
