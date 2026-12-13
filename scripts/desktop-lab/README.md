# Fedora Workstation live desktop check

This local KVM probe complements [package CI](../../packaging/README.md#verification).
It boots a **live ISO**, not an installed OS. All changes inside the guest vanish
on power-off. It cannot demonstrate reboot persistence. The guest has outbound
network access, no shared host disk, and a root debug shell on a private Unix
socket. Run as an ordinary user. Never expose the console or monitor over TCP.

## Reproduce

Requires `/dev/kvm`, QEMU x86 with virtio VGA, curl, xorriso, socat, ImageMagick
7, Python 3, 6 GiB guest RAM and about 4 GiB free cache space. From the repo root:

```bash
lab=scripts/desktop-lab
bash "$lab/fedora-live.sh" start
bash "$lab/fedora-live.sh" screen
```

Inspect `screen.png` under `${XDG_CACHE_HOME:-$HOME/.cache}/unikey-desktop-lab`.
The first start downloads the Fedora 45 Workstation ISO and checks its SHA256
against the value from Fedora's releases.json. Wait for the GNOME welcome screen.
`guest.py` reads a short shell script from stdin, executes it **as guest root**
and returns its status. Run desktop programs as `liveuser` instead:

```bash
python3 "$lab/guest.py" <<'GUEST'
set -e
cd /tmp
pkg=fcitx5-unikey-qduc-5.1.13-1.qduc.fc45.x86_64.rpm
curl -fsSL -o "$pkg" "https://github.com/qduc/fcitx5-unikey/releases/download/qduc-5.1.13-1/$pkg"
echo "2e5c095be19f5695f83747b1546eaf41cda80758be6cd147bfc5f63fe4f75865  $pkg" | sha256sum -c -
dnf install -y --setopt=cachedir=/tmp/cache "./$pkg" >/tmp/install.log 2>&1 || { tail /tmp/install.log; exit 1; }
GUEST
desktop() {
    printf 'runuser -u liveuser -- env XDG_RUNTIME_DIR=/run/user/1000 systemd-run --user -p ExitType=cgroup %s\n' "$*" | python3 "$lab/guest.py"
}
python3 "$lab/keys.py" esc
desktop gtk-launch unikey-qduc-setup
```

Check `screen` between actions. Dismiss the live welcome window if it takes
focus. With the assistant focused, start `desktop fcitx5 -r` **inside the
guest**, then send `alt-k` (retry) and `alt-b` (enable Telex) separately with
`python3 "$lab/keys.py"`. Open an existing empty file with GNOME Text Editor,
or focus an empty Firefox textarea. If `desktop` has launched a new application,
check the current engine with `fcitx5-remote -n` in the live user's environment.
Use `ctrl-spc` only when switching from the US keyboard is needed.

```bash
python3 "$lab/keys.py" shift-c h a o f spc c a r spc n h a f spc
```

Save the file with `ctrl-s` and compare its contents, or compare the textarea's
`value` with `"Chào cả nhà "`. Confirm native Wayland by matching the application's
socket inode to the peer of `wayland-0` in `ss -xnp`. For removal use the
[documented steps](../../docs/cai-dat.md#gỡ-unikey-qduc) inside the guest.
Always finish with `bash "$lab/fedora-live.sh" stop`. The ISO, boot files and
screenshots remain in the cache for reuse.

## Observed 2026-12-13 — qduc-5.1.13-1

Fedora Workstation Live 45-1.4 x86_64, GNOME Shell 51.0, Wayland, SELinux
enforcing. DNF installed Fcitx 5.1.25 and Qt frontend 5.1.17. Initially IBus
was running and Fcitx was absent. Installing the RPM did not replace IBus.
The launcher reported **Fcitx 5 chưa chạy**. Explicit `fcitx5 -r` replaced
IBus for this session. After retry and activation, `cas` plus Space gave `cá`.

- GNOME Text Editor 51.0: saved `Chào cả nhà ` plus a final newline.
- Firefox 158.0.1: a local textarea's DOM value matched `Chào cả nhà ` exactly.
  Both clients had native Wayland sockets. These are basic Telex checks only,
  not [full application qualification](../../docs/compatibility.md).
- Restarting GDM for a fresh login restored IBus. The Fcitx group retained
  UniKey and Telex, but Fcitx did not automatically start.
- After starting Fcitx again, removing UniKey via the assistant retained
  `keyboard-us`. DNF removal cleared the package and launcher. A fresh login
  ran IBus. Two attempts left an empty file with the live welcome app present;
  after dismissing that app, the editor saved `cas ` plus newline unchanged.
  The cause of the earlier focus/input problem was not established.
