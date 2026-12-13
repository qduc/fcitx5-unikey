#!/usr/bin/env bash
# Test the installed package without connecting to the user's desktop.
set -euo pipefail
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export HOME="${TEST_PROFILE:-$tmp}" XDG_RUNTIME_DIR="$tmp" QT_IM_MODULE=fcitx QT_QPA_PLATFORM=xcb
mkdir -p "$HOME"
unset XDG_CURRENT_DESKTOP QT_QPA_PLATFORMTHEME WAYLAND_DISPLAY XDG_DATA_HOME XDG_CONFIG_HOME XDG_CACHE_HOME XAUTHORITY
export LC_ALL=C.UTF-8

dbus-run-session -- xvfb-run -a bash -eu <<'SESSION'
ctl() {
    gdbus call --session -d org.fcitx.Fcitx5 -o /controller \
        -m org.fcitx.Fcitx.Controller1."$@"
}
fcitx5 -k --disable=all --enable=keyboard,dbus,dbusfrontend,unikey,unikey-qduc >"$HOME/log" 2>&1 &
server=$!
trap 'kill "$server" || true' EXIT
trap 'echo "Setup check failed at: $BASH_COMMAND" >&2; cat "$HOME/log" >&2' ERR
gdbus wait --session --timeout 5 org.fcitx.Fcitx5
if [[ -n ${EXPECT_SAVED_METHOD:-} ]]; then
    ctl GetConfig fcitx://config/addon/unikey-qduc | grep -Fq "'InputMethod': <'$EXPECT_SAVED_METHOD'>"
    exit 0
fi
group=$(ctl CurrentInputMethodGroup | cut -d"'" -f2)
if [[ ${WITHOUT_STOCK:-} == 1 ]]; then
    ctl SetInputMethodGroupInfo "$group" us "[('keyboard-us','')]"
else
    ctl SetInputMethodGroupInfo "$group" us "[('keyboard-us',''),('unikey','')]"
    stock=$(ctl GetConfig fcitx://config/addon/unikey)
fi
original=$(ctl InputMethodGroupInfo "$group")
unikey-qduc-setup &
app=$!
window=$(timeout 5 xdotool search --sync --onlyvisible --pid "$app" --name 'Thiết lập UniKey \(qduc\)' | head -1)
test -n "$window"
xdotool windowfocus --sync "$window"
for method in Telex VNI VIQR; do
    keys=cas
    if [ "$method" != Telex ]; then
        xdotool key alt+k sleep 0.25 key Down
        keys=ca1
        if [ "$method" = VIQR ]; then keys="ca'"; fi
    fi
    xdotool key alt+b sleep 0.2
    # Qt reports focus asynchronously. Wait for activation, never retry typing.
    for attempt in {1..40}; do
        active=$(ctl CurrentInputMethod)
        config=$(ctl GetConfig fcitx://config/addon/unikey-qduc)
        if [[ $active == *"'unikey-qduc'"* && $config == *"'InputMethod': <'$method'>"* ]]; then break; fi
        sleep 0.05
    done
    entries=$(ctl InputMethodGroupInfo "$group")
    echo "$method: active=$active group=$entries"
    [[ "$entries" == *"'unikey-qduc'"* ]]
    if [[ -n ${stock:-} ]]; then [[ "$entries" == *"'unikey'"* ]]; fi
    [[ $config == *"'InputMethod': <'$method'>"* ]]
    [[ $active == *"'unikey-qduc'"* ]]
    xdotool type --delay 100 "$keys"
    xdotool key space sleep 0.3 key ctrl+a ctrl+c sleep 0.2
    text=$(timeout 3 xclip -selection clipboard -o)
    echo "$method: $text"
    test "$text" = "cá "
done
test -s "$HOME/.config/fcitx5/conf/unikey-qduc.conf"
xdotool key alt+g sleep 0.4
test "$(ctl InputMethodGroupInfo "$group")" = "$original"
if [[ -n ${stock:-} ]]; then
    test "$(ctl GetConfig fcitx://config/addon/unikey)" = "$stock"
fi
kill "$app"
SESSION
