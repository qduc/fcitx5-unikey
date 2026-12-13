#!/usr/bin/env bash
# A disposable Fedora Workstation guest. Never attach host disks or a TCP console.
set -euo pipefail
umask 077
lab=${XDG_CACHE_HOME:-$HOME/.cache}/unikey-desktop-lab
mkdir -p "$lab"
chmod 700 "$lab"
cd "$lab"
iso=Fedora-Workstation-Live-45-1.4.x86_64.iso
digest=68338c6bfe4f0d64151f2e47efe9f44a8855ad05b460e56b844fb3fa2c9a3beb
case ${1:-} in
    start)
        if [[ -s guest.pid ]] && kill -0 "$(<guest.pid)" 2>/dev/null; then
            echo 'A guest is already running.' >&2
            exit 1
        fi
        if [[ ! -f $iso ]]; then
            curl -fsSL --proto '=https' --proto-redir '=https' --retry 2 \
                "https://download.fedoraproject.org/pub/fedora/linux/releases/45/Workstation/x86_64/iso/$iso" -o "$iso.part"
            mv "$iso.part" "$iso"
        fi
        echo "$digest  $iso" | sha256sum -c -
        xorriso -osirrox on -indev "$iso" -extract /boot/x86_64/loader boot
        qemu-system-x86_64 -name unikey-fedora-live -accel kvm -cpu host -smp 4 -m 6144 \
            -kernel boot/linux -initrd boot/initrd -cdrom "$iso" \
            -append 'root=live:CDLABEL=Fedora-WS-Live-45 rd.live.image systemd.debug_shell=ttyS0 quiet' \
            -display none -vga virtio -nic user,model=virtio-net-pci \
            -serial unix:serial.sock,server=on,wait=off \
            -monitor unix:monitor.sock,server=on,wait=off -daemonize -pidfile guest.pid
        ;;
    console) exec socat - UNIX-CONNECT:serial.sock ;;
    monitor) exec socat - UNIX-CONNECT:monitor.sock ;;
    screen)
        frame=$(mktemp --suffix=.ppm "$lab/frame.XXXXXX")
        trap 'rm -f "$frame"' EXIT
        printf 'screendump "%s"\n' "$frame" | socat - UNIX-CONNECT:monitor.sock >/dev/null
        magick "$frame" -resize '900x>' screen.png
        ;;
    stop) printf 'quit\n' | socat - UNIX-CONNECT:monitor.sock >/dev/null ;;
    *) echo "Usage: $0 start|console|monitor|screen|stop" >&2; exit 2 ;;
esac
