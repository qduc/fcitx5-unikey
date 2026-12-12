# VS Code and Electron on Linux

The Fedora 45 test used VS Code 1.150.0, Electron 43.8.13, Chromium
150.0.7871.250, KWin 6.8.4, Fcitx 5.1.25, and GTK 3.24.52. VS Code launched
with a new temporary profile, extensions disabled, and a fresh synthetic file
for each saved-file test. The normal UniKey policy keeps VS Code in preedit.
The experimental VS Code option keeps ordinary composition in preedit and
allows tone keys to retone marked Vietnamese text in the native Wayland editor.
The runner uses a private profile for every setting change.

| Route | Observed result |
| --- | --- |
| Stock VS Code, Ozone text-input-v3 | Ordinary preedit works. Navigation and existing-text retone preserve the original tone and insert the literal modifier. |
| Diagnostic addon, text-input-v3, immediate commit | Fresh VNI `ca1 ` produced `cacá ` with EditContext enabled and `ccacá ` with it disabled. EditContext enabled allowed retone of a prepared sentence and a sentence with an emoji before the caret. |
| Production addon, text-input-v3, experimental surrounding editing | Fresh composition stays in preedit. With the default EditContext setting, all 12 saved-file cases passed for each of UniKey VNI, standalone VNI, and Telex. This includes navigation, existing-text retone, and selection replacement. |
| Ozone X11 with GTK 3 Fcitx or GTK 3 IBus | With both EditContext settings, preedit works and retone after caret movement inserts the literal modifier. XWayland with EditContext enabled gives the same result. |
| Native Wayland with `GTK_IM_MODULE=fcitx` | With default Ozone IME selection, this build still uses text-input-v3. With `--disable-wayland-ime`, neither GTK module produced a focused Fcitx context in this compositor. |
| Ozone text-input-v1 | This private KWin advertises v2 and v3. Chromium logged that v1 was unavailable. |

The direct Fcitx GTK module loaded in the X11 Code process. Fcitx identified it
as `program:code frontend:dbus cap:6000000032`. The GTK IBus module loaded and
registered `program:gtk3-im:code frontend:ibus cap:12`. Both omitted the
surrounding-text capability. At the matching Chromium revision, the GTK
backend leaves `SetSurroundingText` empty and wires commit and preedit signals
only. Supporting surrounding text through GTK requires Chromium to publish
the editor selection and handle GTK retrieve/delete requests.
[Chromium GTK input method implementation](https://chromium.googlesource.com/chromium/src/+/refs/tags/150.0.7871.250/ui/gtk/input_method_context_impl_gtk.cc)

Native Wayland v3 reports `program:com.microsoft.VSCode frontend:wayland cap:72`
and sends surrounding text. With the experimental option enabled, the seeded
sentence and emoji cases advertised the exact seed and caret, then processed
`delete_surrounding_text(3, 0)` and saved the expected edit. The navigation
trial also saved `cà ` and processed the deletion, though the editor advertised
`cáac` at byte offsets 1 and 3 while navigating through the recently
composed word. The extra suffix existed in the surrounding-text report and
was absent from the saved document. With EditContext disabled, the
surrounding-edit retone failed in the VS Code editor. VS Code documents
EditContext as enabled by default since 1.101.
[VS Code EditContext release notes](https://code.visualstudio.com/updates/v1_101#_edit-context)

A separate stock Electron 43.8.13 binary at the same Chromium revision
reproduced immediate-commit duplication in the input lab. Its HTML input and
textarea recorded `cacá ` for `ca1 `, while the seeded Unicode retone passed.
The DOM recorded an insertion of `ca` followed by an insertion of `cá` with
no intervening deletion. The protocol and editor reports are needed together
to distinguish missing deletions from wrong edits in a specific application.

## Switching fields while composing on Wayland

The Fcitx5 addon now uses preedit for new words and allows direct
retone of confirmed text when Ozone reports the exact program name
`Electron` or `electron` on Wayland. Branded Electron applications have
their own identities and need separate tests. The VS Code policy stays
independent.

On a new window, Electron 39.2.4 and 43.8.13 both lost the first `c`
in direct mode. All six cold starts failed. Composing the new word in
preedit passed 54/54 trials across six new sessions. There was a second failure when changing
fields during a live composition. With preedit for new words and direct
retone, 15 of 18 rapid switches replaced `má` with `m` instead of `mà`.
One trace recorded both `delete_surrounding_text(2, 0)` and
`commit_string("à")` in the same Wayland update, about 95 ms after enable.
Only the deletion reached the DOM.

[Chromium's Linux input method](https://chromium.googlesource.com/chromium/src/+/HEAD/ui/base/ime/linux/input_method_auralinux.cc)
suppresses asynchronous commits and preedit updates for 100 ms after
resetting an active composition. The deletion path lacks that check.
On ordinary Wayland fields the addon waits out that interval when Fcitx
observes a reset or focus loss with live client preedit. It holds up to
64 key presses and never sends the deletion ahead of a deferred edit.
Opening a window by itself adds no timer. A further reset or changed
document cancels the held input. A shortcut can deliver the pending prefix
literally. A reset that the client keeps internal is invisible to Fcitx.

To exercise the same field switch with a disposable Electron binary, run

```sh
export ELECTRON=/absolute/path/to/electron
TRACE_WAYLAND=1 TRACE_EDITS=1 scripts/test-input-lab.sh --vni \
  --app electron --module wayland --display wayland --key-delay-ms 1 \
  --operation retone-after-field-replacement \
  --operation restore-after-field-replacement \
  --operation preedit-after-field-replacement --repeat 4
scripts/test-input-lab.sh --vni --app electron --module wayland \
  --key-delay-ms 1 --repeat 4 --operation left-after-field-replacement \
  --operation backspace-after-field-replacement \
  --operation select-after-field-replacement
```

Repeat with `VNI_COMPOSER=standalone` or replace `--vni` with `--telex`.
For Chrome use `--app chromium --preedit` in the second command. Across
the two Electron versions the first group passed 216/216. The second
group passed 216/216 across both Electron versions and Chrome 157 with
UniKey VNI and Telex. Forced preedit on Chrome and Electron also passed
90/90 rapid switches across the three composer choices. These filtered
trials supplement the standard field suite.

## Password hint loss in Electron

Electron 43.8.13 on the native Wayland route sent
`set_content_type(192, 8)` for an empty password input. After the first
character, the same focused widget disabled and enabled text-input-v3
without sending its content type again. The same Fcitx context dropped
from `0x100000007a` to `0x72`. New keystrokes could enter composition,
even with immediate commits disabled. Electron 39.2.4 retained the hint
in the same test.

The Fcitx addon keeps password input literal across that transition on
Wayland for `electron` and `Electron`. It ignores surrounding text until
the context supplies a field hint again. A public editor that never
supplies another hint can stay in literal mode. Branded applications
can expose different program names and need separate verification.

```sh
ELECTRON=/absolute/path/to/electron scripts/test-input-lab.sh --vni \
  --app electron --module wayland --field password --repeat 4
```

Repeat with `--preedit` for the other mode. Both modes passed the four
protected-field operations across all three composer choices. The lab
uses disposable synthetic text. `TRACE_WAYLAND=1` also enables raw
protocol logs for Chromium and Electron and can include field data.

## Lost keys during rapid password entry on KWin

On KWin 6.8.4 with Fcitx 5.1.25, a synthetic burst of `ca1 ` in a native
Wayland password field sometimes produced `c1 `. Both Electron 43.8.13
and Google Chrome 157 disabled and re-enabled text-input-v3 after `c`.
There was no DOM composition. Chrome even resent the password hint.

A KWin server trace showed keycode 30 (`a`) going to Fcitx on the old
keyboard grab. KWin retired that grab on disable, then received the
reply on the old input-method context. The browser received no
`wl_keyboard.key` press for that key. Without Fcitx the same field
transition occurred, and the key went straight to the browser.

| Configuration | Interval per event | Electron password failures | Chrome password failures |
| --- | --- | --- | --- |
| Standalone VNI in Electron, UniKey VNI in Chrome | 12 ms | 0/25 | 0/25 |
| Same engines | 1 ms | 4/25 | 4/25 |
| Fcitx keyboard-us, UniKey unloaded | 1 ms | 9/30 | 5/30 |
| KWin without Fcitx | 1 ms | 0/30 | 0/30 |

Repeating the last two controls gave 6/30 and 5/30 password failures
with keyboard-us, and zero in either browser without Fcitx. Ordinary
fields in the first keyboard-us run also occasionally lost their first
key (Electron 1/30, Chrome 2/30). These are observations of a timing
race. Neither the rates nor the 12 ms interval are guarantees.

For automation, avoid millisecond bursts across focus or input-mode
transitions. Wait for the field to settle and pace the keystrokes.
Selecting the US keyboard inside Fcitx alone does not avoid the race.
The addon cannot recover a missing keystroke safely in a password field.

### Reproducing the controls

Use disposable data only. The controls run a private KWin session,
record Wayland logs that can contain field contents, and print their
report directory. They check that the addon is unloaded or that Fcitx
is absent, collect both ordinary and password trials, and exit nonzero
on any mismatch. The JSON summaries omit field contents.

```sh
export ELECTRON=/absolute/path/to/electron
VNI_COMPOSER=standalone scripts/test-input-lab.sh --vni --app electron \
  --module wayland --field password --operation private-typing --repeat 25
scripts/test-input-lab.sh --vni --app chromium --module wayland \
  --field password --operation private-typing --repeat 25

control=scripts/input-lab/electron-fixes/password-controls.sh
"$control" keyboard-us electron chromium --delay-ms 1 --repeat 30
"$control" no-fcitx electron chromium --delay-ms 1 --repeat 30
```

Add `--key-delay-ms 1` to each UniKey command for the fast comparison.
Inspect `kwin.log` around the disable/enable and compare the key press
and release with `electron-wayland.log` or `chromium-wayland.log`.

## Reproduce with a private VS Code editor

The runner needs a built UniKey addon, VS Code, and the same KWin and Fcitx
dependencies as `scripts/test-apps.sh`. It checks the loaded addon and the
Wayland frontend. Each case opens a fresh VS Code process and synthetic file,
compares the saved file bytes with the expected edit, and logs Wayland
composition, caret snapshots, and deletion events for inspection. The stock
suite expects the documented preedit behavior, including literal modifiers
when editing already committed text. The hybrid suite sets
`VSCodeSurroundingEditing=True`, `ModifySurroundingText=True`, and
`ImmediateCommit=False` in the temporary profile. It expects preedit during
ordinary composition and surrounding deletion during retone. This policy
matches the native Wayland program `com.microsoft.VSCode` and accepts only
marked text whose spelling can be reproduced in preedit. The GTK routes lack
the required surrounding capability. The 12-case stock control passed on the
same production build, with the expected literal retone modifiers.

Rapid navigation can put the tone key ahead of the editor's caret report.
With the experimental option, Home, End, Left and Right stay native.
For a following tone key the addon waits up to 180 ms for the predicted
moves on the same text. Several arrows over simple characters may
share one report if a separate final report confirms the last step.
Missing or reordered positions can produce a literal modifier.
Losing focus, changing documents or entering
a protected field cancels held input. If a tone key appears literally,
select the word and type it again.

The rapid test sends the arrows after setup, the tone key and Space at
1 ms intervals. For hybrid retone, `rewrite_verified` requires the
correct caret and anchor before and after the edit, one deletion of
the original word and the expected commit, all on the same Wayland
text input. Offsets and lengths are in UTF-8 bytes. A missing confirmation
leaves the result unverified. An incorrect saved document fails.

VS Code can report `cáac` while the file contains `cá`. The separate
`carets` field compares the whole reported buffer and can therefore be
false even with correct offsets. The checker accepts a trailing fragment
only after the entire expected document. It requires the same report
text for the Left and Right steps, and exact saved file contents.
This exception applies to the test's interpretation of VS Code reports.
It grants the addon no additional permission to delete text.

During one overloaded session the emoji case saved `giữ 🙂 má2 ; cuối` twice in
30 navigation trials. In both traces the first new caret report followed
the literal commit. The original CLI launcher left detached editors alive
until the private display closed. The runner now starts the installed
Linux GUI directly when available and closes it after each trial.

With the separate launcher, 89 of 90 checks passed before the final
caret change. One editor combined two Left events over `ữ ` into one
report. After accounting for that sequence and rejecting stale reports
from a preceding commit, all 180 checks passed across the three input
methods and three navigation cases, 20 repetitions per combination.

```sh
/usr/bin/python3 -B scripts/browser/vscode-surrounding.py stock --build-dir build
for composer in unikey-vni standalone-vni telex; do
    /usr/bin/python3 -B scripts/browser/vscode-surrounding.py hybrid \
        --build-dir build --composer "$composer"
    /usr/bin/python3 -B scripts/browser/vscode-surrounding.py hybrid \
        --build-dir build --composer "$composer" --rapid-navigation 20
done
```

### Historical diagnostic

To reproduce the original experiment and the failure in immediate mode,
build a separate copy under the repository's ignored `build/` directory.
These commands pin the engine revision used in the initial tests and remove
only the VS Code guard in the copy.

```sh
experiment=$(mktemp -d "$PWD/build/vscode-experiment.XXXXXXXX")
mkdir "$experiment/source"
git archive c7ec845400e3b70813832e5f13baef1fb91a6655 | tar -x -C "$experiment/source"
python3 - "$experiment/source/core/client-policy.cpp" <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
source = path.read_text()
before = 'if (prog == "com.microsoft.VSCode" || prog == "code" ||\n        prog =='
if source.count(before) != 1:
    raise SystemExit("Expected VS Code policy was absent")
path.write_text(source.replace(before, "if (prog =="))
PY
cmake -S "$experiment/source" -B "$experiment/build" \
  -DENABLE_TEST=OFF -DENABLE_QT=OFF -DENABLE_IBUS=OFF
cmake --build "$experiment/build" --parallel
/usr/bin/python3 -B scripts/browser/vscode-surrounding.py hybrid \
  --build-dir "$experiment/build"
```

Use `--composer standalone-vni` or `--composer telex` to repeat the diagnostic
with the other composers. Omitting `--edit-context` leaves the profile setting
at its default. Use `--edit-context on` or `--edit-context off` to compare the
explicit values. The `preedit` mode uses both editing switches set to false.
The `immediate` mode uses both switches set to true and exposes the observed
duplication in the diagnostic addon.

Use the diagnostic addon in the private test. The normal hybrid suite uses
the opt-in limited to the verified VS Code program and Wayland frontend.
