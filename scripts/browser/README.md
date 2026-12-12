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
with Ctrl+L and Ctrl+A so Firefox has the same selection in both modes. The
driver checks ca1, ca12, can1 and xa1 by copying the resulting address without
submitting a search.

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

Run `scripts/test-apps.sh` after building. It uses the same isolation and
checks the final sentence in KWrite, VS Code and Konsole. Use
`IMMEDIATE_COMMIT=False scripts/test-apps.sh` for a preedit control.
VS Code and Konsole deliberately use preedit even with Immediate Commit
enabled because these clients can ignore or reorder surrounding deletions.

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
