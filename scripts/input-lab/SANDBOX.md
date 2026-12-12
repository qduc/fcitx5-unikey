# Sandboxed GTK composition

Run the native GTK composition suite inside Bubblewrap with the same fixture,
keystrokes and assertions as the regular Wayland run. Use a configured build,
the host GTK and PyGObject packages, Bubblewrap and unprivileged user namespaces.

```sh
scripts/test-input-lab.sh --vni --gtk 3.0 --gtk 4.0 --sandbox
VNI_COMPOSER=standalone scripts/test-input-lab.sh --vni --gtk 3.0 --gtk 4.0 --sandbox
scripts/test-input-lab.sh --telex --gtk 3.0 --gtk 4.0 --sandbox
scripts/test-input-lab.sh --vni --gtk 3.0 --gtk 4.0 --module wayland
```

`--sandbox` selects the native Wayland path to the private KWin compositor
and its Fcitx5 daemon. Reports keep the `sandbox: bwrap` tag, as well as the
editor runtime and Fcitx frontend, in `build/input-lab.*/results.jsonl`.
Set `TRACE_WAYLAND=1` to record the editor's Wayland messages in its log.

The editor has fresh home and temporary directories and a private PID and
network namespace. Its read-only mounts contain the fixture, Python, system
libraries, and toolkit and font assets. The private compositor's Wayland
socket is its only mounted socket. The test driver and Fcitx5 operate outside
the editor sandbox, inside the lab's disposable desktop session. They interact
with the editor through Wayland and the fixture's stdin and stdout.

The available `org.freedesktop.Platform` Flatpak runtime 26.08 carries GTK3
and Python 3.14. The fixture needs PyGObject, which was absent from that runtime
and was installed for Python 3.15 on the host. Bubblewrap uses the host toolkit
and Python in read-only mounts. Flatpak packaging, input method portals and
sandboxed X11 require separate runs.

Verification on Fedora KDE exercised GTK 3.24.52 and GTK 4.24.2 with KWin
6.8.4, Fcitx5 5.1.25 and Bubblewrap 0.13.1. All 90 checks passed for each of
UniKey VNI, standalone VNI and UniKey Telex in the sandbox. The earlier
78-check suite also passed with UniKey VNI outside the sandbox. Each run tested `Gtk.Entry` and
`Gtk.TextView` on both GTK versions through `GdkWaylandDisplay`.

A sandbox probe confirmed a fresh home, a single lab socket under `/run`,
no session or system D-Bus endpoint, and a separate network namespace
containing only loopback.
