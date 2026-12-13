#!/usr/bin/env bash
# Destructive package operations: only inside the disposable CI job container.
set -euo pipefail
[[ ${GITHUB_ACTIONS:-} == true && -f /.dockerenv && $EUID == 0 ]] || exit 2
pkg=fcitx5-unikey-qduc
stock=/usr/share/fcitx5/inputmethod/unikey.conf
fork=/usr/share/fcitx5/inputmethod/unikey-qduc.conf
source /etc/os-release
echo "Testing $PRETTY_NAME"
case $ID in
    fedora)
        suffix=.fc$VERSION_ID.x86_64.rpm
        add=(dnf install -y --setopt=best=False)
        remove=(dnf remove -y --no-autoremove)
        tools=(dbus-daemon glib2 xorg-x11-server-Xvfb xorg-x11-xauth xclip xdotool dejavu-sans-fonts desktop-file-utils)
        version() { rpm -q "$pkg"; }
        ;;
    ubuntu)
        suffix=_amd64.deb
        export DEBIAN_FRONTEND=noninteractive
        apt-get update
        add=(apt-get install -y --no-install-recommends)
        remove=(apt-get remove -y)
        tools=(dbus-daemon libglib2.0-bin xauth xclip xdotool xvfb desktop-file-utils fonts-dejavu-core)
        version() { dpkg-query -W -f='${Version}' "$pkg"; }
        ;;
    arch)
        suffix=-x86_64.pkg.tar.zst
        pacman -Syu --noconfirm
        add=(pacman -S --needed --noconfirm)
        remove=(pacman -R --noconfirm)
        tools=(dbus glib2 xorg-server-xvfb xorg-xauth xclip xdotool ttf-dejavu desktop-file-utils)
        version() { pacman -Q "$pkg"; }
        ;;
    *) exit 2 ;;
esac
install_file() {
    local files=(./"$1"/fcitx5-unikey-qduc*"$suffix")
    [[ ${#files[@]} == 1 && -f ${files[0]} ]]
    if [[ $ID == arch ]]; then
        pacman -U --noconfirm "${files[0]}"
    else
        "${add[@]}" "${files[0]}"
    fi
}
uninstall() {
    "${remove[@]}" "$pkg"
    [[ -s $stock && ! -e $fork && ! -e /usr/bin/unikey-qduc-setup && ! -e $addon ]]
}
echo '::group::Clean installation without test tools or stock UniKey'
[[ ! -e $fork && ! -e $stock ]]
install_file candidate
current=$(version)
echo "$current"
[[ -s $fork && -x /usr/bin/unikey-qduc-setup ]]
command -v fcitx5
addons=(/usr/lib*/fcitx5/libunikey-qduc.so /usr/lib/*/fcitx5/libunikey-qduc.so)
for addon in "${addons[@]}"; do [[ -f $addon ]] && break; done
ldd "$addon" /usr/bin/unikey-qduc-setup > libraries.txt
if grep 'not found' libraries.txt; then exit 1; fi
echo '::endgroup::'
echo '::group::Install test tools'
"${add[@]}" "${tools[@]}"
dbus-uuidgen --ensure
desktop-file-validate /usr/share/applications/unikey-qduc-setup.desktop
echo '::endgroup::'
[[ ! -e $stock ]]
WITHOUT_STOCK=1 bash setup/test.sh
"${add[@]}" fcitx5-unikey
TEST_PROFILE="$PWD/standalone-profile" bash setup/test.sh
TEST_PROFILE="$PWD/standalone-profile" EXPECT_SAVED_METHOD=VIQR bash setup/test.sh
uninstall
if [[ -d previous ]]; then
    echo '::group::Upgrade with saved settings'
    install_file previous
    old=$(version)
    [[ $old != "$current" ]]
    TEST_PROFILE="$PWD/profile" bash setup/test.sh
    conf="$PWD/profile/.config/fcitx5/conf/unikey-qduc.conf"
    cp "$conf" before.conf
    install_file candidate
    [[ $(version) == "$current" ]]
    cmp before.conf "$conf"
    TEST_PROFILE="$PWD/profile" EXPECT_SAVED_METHOD=VIQR bash setup/test.sh
    bash setup/test.sh
    uninstall
    echo '::endgroup::'
fi
echo "✅ $PRETTY_NAME: $current — install, typing, coexistence, removal" >> "$GITHUB_STEP_SUMMARY"
if [[ -d previous ]]; then echo "Upgrade from $old passed" >> "$GITHUB_STEP_SUMMARY"; fi
