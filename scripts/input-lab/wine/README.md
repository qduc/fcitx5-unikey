# Wine Notepad through XIM

Build the Fcitx5 addon, then run Wine's bundled Notepad through Xvfb or
XWayland.

```sh
scripts/input-lab/wine/test.sh --display x11
scripts/input-lab/wine/test.sh --display xwayland
APP_COMPOSER=telex BUILD_DIR=build scripts/input-lab/wine/test.sh --display x11
```

The launcher needs `wine`, `wineboot`, `wineserver`, `xprop`, the
`en_US.UTF-8` locale, and the [X11 lab dependencies](../X11.md). Use
`XVFB` to point to a local Xvfb binary. Xvfb is the default and XWayland
starts inside the lab's virtual KWin compositor. The default suite runs
UniKey VNI, standalone VNI and Telex.

Each composer gets a private D-Bus session, authenticated display and
temporary home with a fresh Wine prefix. The runner disables Wine's Mono
and Gecko installers, checks the focused XIM context and verifies that the
private Fcitx process loaded the build-tree addon. Cleanup stops Notepad
and shuts down and waits for the server associated with the private prefix
before removing it.

Each case opens a fresh UTF-16 document in Notepad, sends real keys via
XTest, saves with Ctrl+S and verifies the saved BOM and text. The
`notepad-lab.*` report directory under the build directory contains the
saved files, per-case `notepad.jsonl`, process logs, Wine and Fcitx
versions, and the addon digest. The checks cover rapid input, Backspace,
double Shift, selection replacement, seeded Vietnamese and emoji,
multiline CRLF and retone fallback.

On Wine 11.23 (Staging) and Fcitx5 5.1.25, all 42 cases passed on each
display, 14 per composer. Fcitx reported `wine-preloader` through XIM with
capability flags `0x4000000000` (`ReportKeyRepeat` only). The saved files
confirmed word composition through the Space boundary. After navigation
or on prefilled text, retone keys were inserted literally.
These results cover committed output in Notepad through XIM. Visual
preedit, Wine's native Wayland driver, and other Windows applications
remain unmeasured.
