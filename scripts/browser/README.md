# Native Wayland browser tests

Run `scripts/test-browser.sh` from the checkout. Pass `chrome` or `firefox` to
run one browser. Set `BUILD_DIR` to use another configured CMake build.
The launcher rebuilds the addon without installing it. A nonzero exit means
a failure, an inconclusive control, or a setup error.

The launcher targets Fedora KDE with KWin's virtual backend and EIS plugin,
libei.so.1, system Python 3 with PyGObject, busctl, dbus-run-session,
wl-clipboard, Fcitx5 with Wayland support and modules in /usr/lib64/fcitx5,
and the selected browsers. Use the shell launcher, which creates a fresh home,
runtime directory, session bus, KWin compositor, clipboard and browser profiles.
No sudo or change to the running desktop's input method is needed.

The driver verifies the compositor's bus owner before sending Linux keycodes
and checks the private Fcitx process mapped the build's libunikey.so.
It selects VNI with Immediate Commit enabled. A loopback page records browser
events for each step of ca1, retone after Left and Right, and retone of a
separate, prefilled má using 2. The address-bar test seeds history by visiting
candy.localhost on the fixture port. Ctrl+C samples the selected suffix
after ca (or c when ca has no completion with the regular keyboard).
It compares against keyboard-us in the same profile. Each address trial starts
with Ctrl+L and Ctrl+A so Firefox has the same selection in both modes.
Firefox repeats the completion comparison starting inside the page input,
where moving to the address bar can reset the input context. The driver
checks ca1, ca12, can1 and xa1 by copying the resulting address without
submitting a search.

Firefox 162 on native Wayland reported ordinary text purpose for both
the address bar and a page field. The addon recognizes Ctrl+L for the
first word, including a following Ctrl+A. This keeps browser completion
visible while typing and avoids interpreting the selected suffix as a
page selection. Mouse focus and other location shortcuts have no such
signal in this test. A normal Ctrl+A in a page still starts a replacement
in preedit.

See build/browser-test.*/results.txt for assertions, session.log for driver
errors, kwin.log for Fcitx traces, and chrome.json or firefox.json for page
events in order [type, value, selectionStart, isComposing, firstField, selectionEnd].
Autocomplete depends on browser defaults and history. An empty copy does
not establish whether a suggestion dropdown appeared.

The page tests also move the caret inside a prefilled sentence and use
setSelectionRange to simulate a caret change without a navigation key.
With the caret after má, VNI 2 should produce mà. With the whole word
selected, the driver verifies the range [0, 2] and expects a literal 2
with the caret at position 1. The tests also exercise Backspace, mixed Vietnamese and English, and repeated phrases at
roughly 104, 59 and 24 ms per key. Use
`PASSAGE_REPEATS=100 scripts/test-browser.sh firefox` for a 2,500-key burst.
These are native Wayland tests with clean profiles. They do not cover
XWayland, browser extensions or physical mouse events.

## Desktop applications

Run `scripts/test-apps.sh` after building. It tests UniKey VNI, standalone VNI
and UniKey Telex in separate KWin and Fcitx5 sessions with disposable profiles.
The default app list is `kwrite kate code konsole writer`. The default Writer
launch uses the GTK3 backend. Install the selected apps and
their Wayland backends before running the launcher.

```sh
scripts/test-apps.sh
APP_COMPOSER=standalone-vni scripts/test-apps.sh kwrite writer
IMMEDIATE_COMMIT=False scripts/test-apps.sh
TRACE_EDITS=1 BUILD_DIR=build-unit scripts/test-apps.sh writer
```

The suite checks consecutive tone and shape keys, five consecutive sentences
at roughly 24 ms per key, mixed English and Vietnamese, Backspace before and
after a word boundary, and two Shift taps to restore raw keys. It checks
retoning after Left and Right in every app. The document tests also retone a
word inside an existing sentence and replace selected text with a literal key.
The Konsole case sends completed lines to a Python Readline receiver without
shell interpretation. It has no editable selection or prefilled document.

The driver copies final editor text through the private clipboard or reads the
line received in Konsole. It identifies preedit and commit from native Wayland
events before Space. For a commit containing only the new suffix, the same
text input must report the whole word and a collapsed caret at the end
before Space. For immediately committed editor text the driver also verifies the
reported caret positions for both retoning trials. `LIMITED` records an observed
preedit fallback or literal key where committed-word editing is unavailable.
A mismatch or a missing required observation exits nonzero. Reports under
`build/apps-test.*` contain versions and the addon digest. Each composer folder
has `results.txt`, per-app JSONL reports with focused Fcitx contexts and
Wayland edit events, and raw application and compositor logs.

### Measured in Fedora KDE

KWin 6.8.4 and Fcitx5 5.1.25, with Qt 6.12.1 and GTK 3.24.52. The three
composers were exercised with Immediate Commit enabled.

| Application and field | Input path on Wayland | Both VNI composers | Telex |
| --- | --- | --- | --- |
| KWrite 26.12.0 document | Qt text-input-v2 | Full with UniKey, one preedit fallback with standalone VNI | Full |
| Kate 26.12.0 document | Qt text-input-v2 | Full | Full |
| VS Code 1.150.0 editor | Electron 43.8.13 text-input-v3 | Preedit only | Preedit only |
| Konsole 26.12.0 input line | Qt text-input-v2 | Preedit only | Preedit only |
| LibreOffice Writer 26.8.3.1 document | GTK3 text-input-v3 | Preedit only | Preedit only |
| LibreOffice Writer 26.8.3.1 document | KF6 and direct Fcitx D-Bus, opt-in | Full | Full |

In the [latest desktop tests](../../docs/compatibility-results.md#applications-with-separate-fixtures),
one KWrite trial committed the word on Space. The next six complete
standalone VNI runs committed immediately. The initial Telex runs
inserted a literal `f` after navigation. After
enabling tone changes on previously accented words, KWrite and Kate passed
both the navigation and the seeded sentence tests.

Writer's Fedora GTK3 path reported `libreoffice-startcenter` to Fcitx5. Before
that identifier was included in the preedit policy, retoning the `má` in
`giữ má; cuối` could replace it with `ca2`. The Writer sentence test covers
that case. The table covers ordinary synthetic documents and a terminal line.
Sandboxed app packages and terminal TUI editors need their own runs.

### Writer with the direct Fcitx module

```sh
scripts/test-apps.sh --writer-fcitx
IMMEDIATE_COMMIT=False scripts/test-apps.sh --writer-fcitx
```

This test uses Writer's KF6 backend and the Qt Fcitx module in a disposable
Wayland session. On Fedora it needs `libreoffice-kf6`, `fcitx5-qt6` and
`dbus-monitor`. The launcher enables `LibreOfficeDirectEditing` in the test
profile. It checks for a focused direct Fcitx context, reads the module's
commit, preedit and caret reports on the private bus, and copies the final
document for each trial. An additional retoning trial puts an emoji before
the caret to exercise character offsets. The `writer-dbus.log` file contains
the synthetic typed text.

To use this route, enable **Immediate Commit Mode** and **Allow immediate
editing in LibreOffice with the Fcitx D-Bus module (experimental)** in the
Fcitx5 UniKey settings. The launch variables apply when a new LibreOffice
process starts.

```sh
QT_QPA_PLATFORM=wayland QT_IM_MODULE=fcitx SAL_USE_VCLPLUGIN=kf6 libreoffice --writer
```

The LibreOffice option is off by default. LibreOffice can share a process
and Fcitx application identity across Writer, Calc and other components.
The opt-in has been tested in Writer documents. The ordinary GTK3 Wayland
path still uses preedit. Raw tests of that path received older text and
cursor snapshots even when relative deletion succeeded. Native Wayland VS
Code duplicated text during consecutive rewrites, and the XWayland GTK
Fcitx path exposed no surrounding text. Konsole reported empty surrounding
text on native Wayland, and its direct Qt Fcitx path offered no surrounding
text. Both Konsole paths ignored native deletion in the Readline fixture.

## User override

For a machine with the system UniKey input method already installed,
`scripts/install-user.sh` copies the built module under
`~/.local/lib/fcitx5-unikey` and writes a per-user Fcitx addon descriptor.
This pins the module until you update it or run
`scripts/install-user.sh rollback` to disable the override. Log out and back
in after either change. Neither operation restarts the running input method
or changes your typing preferences.

## Firefox diagnostics

```sh
TRACE_EDITS=1 TRACE_WAYLAND=1 scripts/test-browser.sh firefox
FIREFOX_DISABLE_WAYLAND_VSYNC=1 TRACE_EDITS=1 TRACE_WAYLAND=1 scripts/test-browser.sh firefox
```

Compare the addon's edit requests in `kwin.log`, browser-side Wayland
messages in `firefox.log` and editor events in `firefox.json`. The logs
contain typed text. Protocol tracing applies only to launched browser
processes. The second command changes a preference in the disposable
profile to investigate stalled frame callbacks. Keep its results separate
from normal runs. See [the trace comparison](../../docs/ngosen.md) and
[the input lab](../input-lab/README.md) for further tests.
