# Input compatibility lab

Run from the repository root with the same virtual KWin, libei and Python
GI setup as [the desktop tests](../browser/README.md). The probe also needs
a C++20 compiler, pkg-config, Fcitx5 development headers, GTK introspection
packages and the GTK input modules under test.

```sh
scripts/test-input-lab.sh
scripts/test-input-lab.sh --gtk 3.0 --module ibus
```

The launcher compiles a temporary Fcitx input method, creates a private home,
D-Bus session and virtual Wayland desktop, then removes the home on exit.
Never install the probe. It requests edits without checking client support and
records surrounding text from the disposable entries. Use the launcher only.
No installed Unikey build or user profile is needed.

## Web editors

Use a standalone Electron executable, Chromium (falls back to Google Chrome)
and Firefox. Electron and Chromium need Xwayland and xauth for GTK3 input
modules. A cached Electron distribution can be unpacked into a temporary
directory and used directly. For example, from the repository root

```sh
runtime=$(mktemp -d)
unzip -q ~/.cache/electron/electron-v39.2.4-linux-x64.zip -d "$runtime"
export ELECTRON="$runtime/electron"
scripts/test-input-lab.sh --app electron --module ibus --field contenteditable
scripts/test-input-lab.sh --app electron --app chromium --app firefox --gap-ms 50
```

Each web app defaults to IBus and Wayland across input, textarea and
contenteditable. Repeat `--module` or `--field` to narrow the matrix.
With no app or GTK version specified, the original GTK matrix runs.
The launcher clears the environment, so use an absolute path for ELECTRON
if the runtime is outside /usr/bin and /bin.

Electron and Chromium use Ozone X11 on a private, authenticated Xwayland
server for GTK3 IBus or Fcitx D-Bus. The Wayland trials use Ozone Wayland
with text-input-v3. Firefox runs on Wayland with the requested GTK module.
This tests the observed frontend and capabilities of a disposable editor.
It does not establish which window system Codex uses or reproduce its
application-level editing code.

[The shared page](editor.html) runs on loopback with a fresh field per
trial. It records DOM input, key, composition, focus and selection events
in order, with milliseconds relative to field creation. Each report also
samples the live DOM. Cursor offsets use UTF-16 units, equal to code point
counts for the single-operation probes. A private browser profile is shared across the
fields for one app/module pair. After setting the text, the runner sends
Left and Right with keyboard-us and checks that the caret moved and
returned. Without that step Electron sometimes reported the previous
field's text to Fcitx.

### WebKitGTK

`--app webkit` runs the same `input`, `textarea` and `contenteditable` trials
in an ephemeral WebKitGTK view. The system Python needs GI bindings for
GTK 3 and the `WebKit2` 4.1 namespace. The view opens the loopback fixture
without a browser profile and uses the requested GTK input module. It runs
on Wayland by default. `--display xwayland` or `--display x11` uses the
corresponding private X display for GTK modules.

```sh
scripts/test-input-lab.sh --vni --app webkit --module wayland
scripts/test-input-lab.sh --vni --app webkit --module fcitx
VNI_HOST=ibus scripts/test-input-lab.sh --vni --app webkit --module ibus --ibus-immediate
```

The `webkit-<module>.log` file records the WebKitGTK version and actual GDK
backend. The browser user-agent string in `results.jsonl` can report X11
even on a Wayland display. Set `TRACE_WAYLAND=1` to capture the WebKitGTK
window's Wayland protocol messages in the module log.

On WebKitGTK 2.54.3 with GDK Wayland, Fcitx5 preedit passed the commit,
repeated-tone, Backspace and raw-restoration checks in `input` over Wayland,
GTK IBus and GTK Fcitx. Immediate VNI passed only selection replacement in
the same focused matrix across all three field types. For example,
retoning `má` yielded `má2` over Wayland and `mámà` over either GTK D-Bus
module. Native IBus did not receive a confirmed surrounding-text snapshot
in its initial probe and used preedit. It passed regular composition in
all three fields and failed the trial that replaces a field during preedit.
The Fcitx5 preedit commit smoke test also passed on X11 and XWayland.

## Experiment

Each native case launches a new GtkEntry with the caret after `xế` and no selection.
A virtual key triggers a fixed operation in [the probe](probe.cpp). The
editor records its own text changes synchronously and polls for cursor and
focus changes every 15 ms. A second key samples Fcitx's cached surrounding
text about 300 ms later. This is a snapshot at a subsequent key, not a
measurement of update latency. The editor gets another 150 ms to settle.

| Key | Fcitx operation | Expected text |
| --- | --- | --- |
| a | Commit â | xếâ |
| b | Delete one character before the caret | x |
| c | Delete two characters before the caret | Empty |
| d | Delete one, then commit â | xâ |
| e | Forward Backspace press and release | x |
| f | Forward Backspace press and release, then immediately commit â | xâ |
| z | Sample only | Unchanged |

With `--gap-ms 50` the six probes are followed by two extra trials.
They send `b` or `e`, wait an additional 50 ms after the key injection
returns, then send `a`. Repeat the option for more gaps. Separate key
events also change batching. A successful split edit cannot establish
a safe timer duration.

Read `results.jsonl` in the printed output directory alongside `versions.txt`.
Each row identifies the app, field, module, operation, keys and gap.
The probe logs the focused program, frontend, context UUID, flags, cached
text and caret at the first key (`before`), any separate commit (`between`)
and the sampling key (`after`). Compare these with the independent
`editor` history. A GTK changed signal can precede the caret update.
A frontend mismatch, missing trigger, unfocused sample or context change
invalidates the trial. A stale or unavailable cache is evidence and does
not by itself invalidate the measurement.

- `pass` requires correct final editor text, caret at end and no selection.
- `mismatch` means a valid trial ended in another state.
- `error` means the measurement was inconclusive, e.g. a missing frontend.
  Check the per-case log, `kwin.log` and `session.log`.

The command exits nonzero for mismatches or errors. This is an exploratory
experiment, separate from the normal regression suite. A pass describes
one trial. It does not establish safe behavior across timing conditions,
applications or input contexts.

## Initial observations, 2026-12-12

Two complete runs on KWin 6.8.4 and Fcitx 5.1.25 with GTK 3.24.52 and
4.24.2. Each cell counts successful trials out of two. All six contexts
advertised surrounding text. The commit and both deletion probes passed
in all contexts.

| GtkEntry | Observed frontend | Delete + commit | Backspace | Backspace + commit |
| --- | --- | --- | --- | --- |
| GTK3 | Wayland | 2 | 2 | 0 |
| GTK3 | IBus | 2 | 2 | 2 |
| GTK3 | Fcitx D-Bus | 2 | 2 | 1 |
| GTK4 | Wayland | 2 | 2 | 0 |
| GTK4 | IBus | 2 | 0 | 0 |
| GTK4 | Fcitx D-Bus | 2 | 0 | 0 |

Wayland showed `xế → xếâ → xế` on the combined Backspace trial.
GTK4 over IBus and Fcitx D-Bus showed `xế → xếâ`. GTK3 over Fcitx
D-Bus showed both the intended sequence and the reversed order across
runs. These traces establish editor-visible order without locating
the cause inside the input stack.

The GTK3 and GTK4 IBus trials reported identical flags (`0x1000052`)
despite different outcomes. The observed Codex IBus context reported
`0x12` and used a different editor.

## Web observations, 2026-12-12

Electron 39.2.4 and Google Chrome 157.0.8103.78 both reached GTK3 IBus
with `0x12`, matching the observed Codex capabilities. Both reported
invalid surrounding text throughout. In all three fields the two delete
probes left `xế` unchanged, and delete + commit only inserted `â`, leaving
`xếâ`. The same happened with a separate commit after a 50 ms gap.

In Electron contenteditable, Backspace + commit produced input events
`xế → x → xâ`. The two events were in the same millisecond in one trial,
30 ms apart with a 5 ms extra gap and 75 ms apart with a 50 ms extra gap.
An earlier Chrome IBus input trial with the same flags showed
`xế → xếâ → xế` when sent together. Subsequent trials passed. There is
no acknowledgement of the actual deletion in the IBus snapshots.
The repeated trials below also support keeping preedit for these clients.

On Wayland, Electron and Chrome reported `0x80072`. After deleting both
characters in contenteditable, each reported a single newline with caret
0 even though the DOM text was empty. The probe hex-encodes cached text
in its temporary TSV to preserve such line breaks. JSON contains the
decoded text.

The following counts use the private desktop outside the development
sandbox. Each cell shows fields with the expected final state out of
three. The first run had 115 passes, 27 mismatches and two unreadable
newline records. The table uses the corrected 16/16 contenteditable
rerun for Electron and Chrome on Wayland. All other trials are from the
first run. Split columns use the extra 50 ms gap.

| Editor | Frontend | Flags | Commit | Delete 1 | Delete 2 | Replace | Backspace | Backspace + commit | Split replace | Split Backspace + commit |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Electron | IBus | 0x12 | 3 | 0 | 0 | 0 | 3 | 3 | 0 | 3 |
| Chrome | IBus | 0x12 | 3 | 0 | 0 | 0 | 3 | 3 | 0 | 3 |
| Electron | Wayland | 0x80072 | 3 | 3 | 3 | 3 | 3 | 3 | 3 | 3 |
| Chrome | Wayland | 0x80072 | 3 | 3 | 3 | 3 | 3 | 3 | 3 | 3 |
| Firefox | IBus | 0x1000012 | 3 | 3 | 3 | 3 | 3 | 3 | 3 | 3 |
| Firefox | Wayland | 0x72 | 3 | 3 | 3 | 3 | 3 | 0 | 3 | 3 |

Firefox 162 on Wayland reversed Backspace and commit in all three
fields. With separate keys the page ended at `xâ` but the final Fcitx
snapshot still showed `x` in each field. On IBus the native deletion
worked despite the absence of a surrounding text capability. Inside
the sandbox the full matrix had 101 passes and 43 mismatches, including
additional Firefox failures. Keep those observations separate, as in
[the Firefox regression traces](../../docs/ngosen.md).

## Repeated replacements and interruptions

Use the Electron setup above and run both frontends on a private desktop.

```sh
scripts/test-input-lab.sh --stress --app electron --app chromium --app firefox --field contenteditable
scripts/test-input-lab.sh --stress --app electron --module ibus
```

[The stress runner](stress.py) starts with `vi 🙂, abc`. It checks the text
after every insertion, the final caret in UTF-16 units and the selection.
Each burst removes one, two and three characters in turn, three times,
inserting `ếabc` each time. A final queued key appends `â`. The two speeds
use the keyboard driver's normal cadence (about 24 ms per key) and an
additional 75 ms between keys. Probe timestamps are monotonic microseconds.
DOM timestamps are milliseconds from field creation on a different clock.

Each cell below counts correct bursts out of two on the private desktop
outside the development sandbox. The last two columns use forwarded
Backspaces, a timer on the Fcitx event loop and a queue for subsequent keys.
The normal probe's separate trigger keys exercise a different path.

| Client | Frontend | Native delete | Forward Backspace | 5 ms timer | 50 ms timer |
| --- | --- | ---: | ---: | ---: | ---: |
| Electron | IBus | 0 | 0 | 2 | 2 |
| Chrome | IBus | 0 | 0 | 2 | 2 |
| Firefox | IBus | 1 | 0 | 2 | 2 |
| Electron | Wayland | 2 | 2 | 2 | 2 |
| Chrome | Wayland | 2 | 2 | 2 | 2 |
| Firefox | Wayland | 2 | 0 | 2 | 2 |

The same run had 53 passes, 45 mismatches and no harness errors across
98 trials. The nonzero exit is expected when testing incompatible paths.

- A following key bypassing the queue overtook the 50 ms insertion in
  all six contexts. Enqueuing the same key preserved order in all six.
- Moving the caret or selecting the first two characters from the first
  deletion's input event misdirected the insertion in all 24 trials.
  On Electron IBus, selecting `vi` yielded `ếabc 🙂, ab`. Both Electron
  click trials also inserted at the new caret. These clicks use Electron's
  in-window mouse injection and require a trusted DOM click at offset zero.
- Moving focus to another field left it intact in all 12 trials.
  The first field still lost the deleted character. A pass here checks
  containment only. The probe cannot undo a completed deletion.

**Decision** — Retain preedit without surrounding text, including the
observed Codex IBus path. A timer and queue preserve some typing sequences
but cannot bind the second half of an edit to its original position.
Use native rewriting on supported clients and retain existing preedit
exceptions. No timing fallback from the probe belongs in the addon.

## Composition in real editors

Use `--vni` or `--telex` to replace the operation probe with the checkout's
engine. Repeat the toolkit options to exercise multiple versions in the
same disposable desktop.

```sh
scripts/test-input-lab.sh --vni --gtk 3.0 --gtk 4.0 --module wayland
scripts/test-input-lab.sh --telex --qt 5 --qt 6 --module fcitx --field textarea
scripts/test-input-lab.sh --vni --gtk 4.0 --qt 6 --display xwayland
scripts/test-input-lab.sh --vni --gtk 4.0 --qt 6 --display x11
scripts/test-input-lab.sh --telex --gtk 3.0 --gtk 4.0 --sandbox
```

[Native editors](native.py) use GtkEntry and GtkTextView, QLineEdit and
QPlainTextEdit. Each field change creates a new widget in the same window.
The runner reads the committed buffer, selection, caret and preedit from
the widget through private pipes. Native offsets are Unicode code points.
The web page keeps UTF-16 offsets, which the runner converts for comparison.
A field with a preview and the right visible text still fails an immediate
commit check. Reports include toolkit version and platform, host, method,
composer, display, module, sandbox and individual observations.

The system Python needs GTK GI bindings and PySide6 for Qt6. Qt5 uses
PyQt5. Set `LAB_QT5_PYTHON` and `LAB_QT5_PATH` to absolute paths for a
separate Python and bindings directory if needed. To select matching
platform plugins use `LAB_QT5_PLUGINS` or `LAB_QT6_PLUGINS`. These overrides
apply only to the corresponding client. See [isolated X11 and
XWayland](X11.md), [headless Sway](wlroots/README.md) and the
[Bubblewrap fixture](SANDBOX.md) for setup.

Native clients default to Wayland and exercise the Wayland protocol, IBus
and Fcitx D-Bus. X11 and XWayland exercise the two toolkit modules.
`--operation` selects a named trial, `--repeat` repeats the suite per
editor, and `--key-delay-ms` changes the delay between press and release
events from the default 12 ms. A filtered run verifies only its named
operations. Each run records the checkout revision, addon or engine digest,
invocation and selected library overrides in `versions.txt`. The native
editor also reports the actual loaded toolkit or input module. The runner
rejects an unexpected platform or a requested plugin that failed to load.
When using a plugin search path, put the desired input module first.

The standard `replace-selection` case selects `má` and types a literal
tone key. Add `--operation replace-selection-word` to a filtered run to
replace the selection with a composed `ấ` and a space. This checks that
starting preedit does not reset or split the replacement. For example,

```sh
scripts/test-input-lab.sh --vni --preedit --gtk 4.0 --module ibus --field input \
  --operation replace-selection --operation replace-selection-word
```

The optional `--operation replace-selection-continue` replaces a longer
selection and immediately composes a second word. It checks for stale
caret reports across the first commit. `--operation replace-selection-consonant`
starts `sắc` with `s`, which Telex can also interpret as a tone key.

Firefox Wayland can deliver a physical Backspace to the DOM after a
later IM commit. With `xin cá!` at the caret, rapid Backspace and `b`
should produce `xin cáb`. A failing event log inserted the letter first
and then erased it. Replaying the unchanged surrounding text on each
key did not confirm the deletion. Under load Firefox sometimes processed
both events together after 89 ms, beyond the old 45 ms delay. In direct
Wayland mode the Fcitx addon now keeps a plain Space native and releases
the next printable burst as soon as text and caret confirm all pending
native Backspaces. After 180 ms it discards the stale report and releases
the keys. The 45 ms delay still applies when there is no initial range
to track. A reset, loss of surrounding-text support, a change to protected
input or an unrelated document cancels the pending input. A rich-text
editor may convert a trailing space to NBSP.

This ordering matters in both ordinary preedit and immediate mode.
With immediate editing, use `--operation backspace-retone` to type
`xin can1` (Telex `xin cans`), delete the last letter and change the
tone to get `xin cà`. Firefox may report `xin can`, `xin c` and `xin cá`
without ever reporting `xin cán`. The addon checks both unchanged sides
and the caret before accepting the deletion. A report that could still
be part of the earlier rewrite cannot authorize a retone.

```sh
scripts/test-input-lab.sh --vni --app firefox --module wayland \
  --display wayland --key-delay-ms 1 --repeat 10 \
  --operation backspace-native-letter --operation backspace-native-burst \
  --operation backspace-native-compose --operation backspace-boundary-letter
```

Repeat with `--key-delay-ms 12`, `--telex` or `VNI_COMPOSER=standalone`.
The second operation deletes both exclamation marks in `xin cá!!` before
typing `b`. The third begins a new word after deleting a seeded letter.
The fourth deletes the space following a word composed in the same trial.
Test the same field types with each composer.

To check interruption by navigation or a shortcut after a live preedit
switch, use `--app chromium --preedit` or `--app electron` and select
`capital-left-after-field-replacement`, `shift-left-after-field-replacement`
or `capital-select-after-field-replacement`. Each trial checks the typed
letter and the final caret. These are filtered stress tests.

The optional `--operation shifted-punctuation` sends physical Shift
chords for `!` and `?` immediately after tone and shape keys. Use
`--key-delay-ms 1` to check whether a pending edit survives the modifier
press before the next character.

During GTK4 Fcitx module setup the lab can retry activation once per
second within the initial four-second deadline. Retries require an empty,
ordinary field and a missing focus report. The lab never retries typed
input to turn a failed assertion into a pass.

After sending keys, composition trials allow 200 ms for delivery and then
require at least three live reports spanning 80 ms without changes to the
text, caret, selection, preedit or event count. The check is independent
of the expected text. A missing or continuously changing report times out
after three seconds. `settle_ms` records the wait at each checkpoint,
including the final observation. It includes the observation interval and
does not measure keystroke latency.

```sh
scripts/test-input-lab.sh --vni --app electron --app chromium --app firefox --field contenteditable
scripts/test-input-lab.sh --vni --preedit --app electron --app chromium --app firefox --module wayland --field input
```

Configure the build directory first. The launcher builds UniKey and
[composition.py](composition.py) verifies that the private Fcitx process mapped this
checkout's module. It also verifies the focused frontend and records
capability flags, the active IM and composition events. The private profile
clears Fcitx's alternative trigger so left Shift reaches UniKey. A user
shortcut that consumes Shift can still prevent restoration.

The first command enables Immediate Commit and Modify Surrounding Text.
It checks `ca1` through Space, repeated tone undo (`ca11 → ca1`),
consecutive modifiers (`ca12 a61 → cà ấ`), continuous sentences, selection
replacement, field changes and raw restoration before and after Space.
Restoration after punctuation must preserve the earlier word. Immediate
mode also checks that a new field at the same caret offset survives
Shift+Shift.
On clients with surrounding text it also checks retoning existing words,
navigation and switching away while the editor changes. These include
retoning before an existing suffix, and a caret inside a word. At `ca|n`,
VNI `1` gives `cá|n`. At `má|t`, a Telex `f` stays literal. The other clients
must compose through preedit. The second command forces ordinary preedit
by disabling both options. Committed-word checks report `skipped` on
preedit paths. Tests also cover Backspace in and between words, a non-BMP
prefix, two lines and mixed-language text. Contenteditable comparisons normalize nonbreaking
spaces while preserving the original text in JSON.

### Switching input methods during a burst

Two optional Fcitx tests switch to keyboard-us with Ctrl+Space immediately
after typing. They verify both the active input method and the editor text,
caret and selection. Starting with `xin cá!`, Backspace and `b` should
leave `xin cáb`. Starting empty, `ca1n` (Telex `casn`) should leave
`cán`. A literal tone or a lost letter counts as a mismatch.

```sh
TRACE_WAYLAND=1 TRACE_EDITS=1 scripts/test-input-lab.sh --vni \
  --app firefox --display wayland --module wayland \
  --field input --field textarea --field contenteditable \
  --operation switch-after-backspace --operation switch-after-tone \
  --key-delay-ms 1 --repeat 5
```

Compare the same command with `--preedit` or with a 12 ms interval.
When switching away before a required caret report arrives, the host
can keep the pending keys literal. A late deletion in a different input
method could change unrelated text. See the
[Firefox results](../../docs/compatibility-results.md#rapid-input).

### Per-application preedit

To test the Fcitx [per-app preedit list](../../README.en.md#application-compatibility)
without changing desktop settings, use the exact `context.program` from
an earlier report. For example, this GTK3 D-Bus client reports `native.py`
on the test machine.

```sh
LAB_PREEDIT_APPLICATION=native.py scripts/test-input-lab.sh --vni --gtk 3.0 --module fcitx --display x11
```

The launcher keeps both editing options enabled. An exact match must show
preedit in the editor. A different name leaves the original checks in place.
The JSON contains the requested name, the observed program and the mode.

Firefox on the GTK Fcitx module can reset its input context on each
commit. With the immediate option enabled and usable surrounding text,
it composes fresh words in preedit and edits committed words directly.
Native IBus and the [repaired Fcitx IBus bridge](qt-fixes/README.md)
support this path too. The grade `Preedit + retone` requires all
navigation tests, both kinds of field replacement, visible composition
on new words and direct retoning of existing text. Native IBus also
reports its delivery mode in the private engine trace. The ordinary
Firefox Wayland module still uses immediate editing.

On Wayland, stock Electron 39.2.4 and 43.8.13 also use preedit for
new words and allow retone. This applies to the exact Fcitx program
names `Electron` and `electron`. Chrome uses immediate editing in ordinary
fields. See the [field-switch trials](electron-fixes/README.md#switching-fields-while-composing-on-wayland)
for rapid navigation, Backspace and Shift+Left during a composition reset.

A full ordinary-field suite has 22 checks for immediate editing, 23 for
preedit with retone or 14 plus seven navigation skips for plain preedit.
Textareas add a multiline retone check, skipped on plain preedit.
Additional filtered operations have separate results.

### Passwords and sensitive input

Run these separately using disposable text. The ordinary control must
first produce `cá `. Then the client switches to a protected widget. Cases
cover a prefilled word, a selection, fresh typing and a return to an
ordinary field. Password input must stay literal. A sensitive entry can
also use preedit. Neither should allow changing the prefilled word.
GTK3 lacks the PRIVATE hint, so that case is marked skipped. Web tests
support password inputs only.

```sh
scripts/test-input-lab.sh --vni --gtk 4.0 --qt 6 --field password --field sensitive
scripts/test-input-lab.sh --telex --app firefox --module wayland --field password
```

Protected JSON records omit keys, buffer contents and editor event
histories. A client may disconnect the input context, in which case its
flags are unknown. A passing behavior check alone cannot prove the host
received a privacy hint. Diagnostic traces can contain synthetic text.
Use only the disposable lab. See the separate [GTK fixes](gtk-fixes/README.md)
and [Qt and IBus fixes](qt-fixes/README.md) for isolated comparisons with
stock libraries. Keep all library overrides unset for the stock run.

### Host and composer matrix

The defaults are Fcitx5 and UniKey. With Fcitx5, `--module ibus` tests
the Fcitx IBus bridge. To exercise [native IBus](../../ibus/README.md),
install the IBus GI bindings and daemon and configure the optional build.
The launcher uses a private daemon, the build-tree component and the GTK
or Qt IBus module. Native IBus defaults to preedit. Add `--ibus-immediate`
to test the optional immediate engines. The suite verifies the active engine
ID and reads delivery metadata from that daemon's log. Native IBus can
fall back to preedit if the editor supplies no surrounding text.

For a GTK IBus timing comparison, set `LAB_IBUS_SYNC_MODE` to `0`, `1`
or `2` on a native IBus run. This passes `IBUS_ENABLE_SYNC_MODE` to the
isolated client and records it in `versions.txt`. Leave it unset when
measuring the stock configuration.

```sh
cmake -S . -B build-ibus -DENABLE_IBUS=ON -DENABLE_TEST=ON -DENABLE_QT=OFF
VNI_HOST=ibus scripts/test-input-lab.sh --ibus-immediate --vni --gtk 4.0 --qt 6
VNI_HOST=ibus scripts/test-input-lab.sh --ibus-immediate --telex --gtk 3.0
for host in fcitx ibus; do
    for composer in unikey standalone; do
        VNI_HOST="$host" VNI_COMPOSER="$composer" scripts/test-input-lab.sh \
            --vni --app electron --app chromium --app firefox --field contenteditable
    done
done
```

Reports go under `build` for Fcitx5 and `build-ibus` for IBus. Override
with `BUILD_DIR` for a custom build. Each invocation prints its own path.
For Firefox Wayland diagnostics on Fcitx5, capture both sides of a rewrite.

```sh
TRACE_EDITS=1 TRACE_WAYLAND=1 scripts/test-input-lab.sh --vni --app firefox --module wayland
```

Compare `[pending]` in `kwin.log`, `set_surrounding_text` in
`firefox-wayland.log` and the DOM values in `results.jsonl`. These logs
include typed text. Tracing can change the timing of a failure.

### Auditing a run

Pass one or more run directories printed by the launcher to the summary
tool. It works with the composition suites and needs only Python.

```sh
python3 scripts/input-lab/report.py "$run_dir"
python3 scripts/input-lab/report.py --json "$run_dir" > "$run_dir/summary.jsonl"
python3 scripts/input-lab/test_report.py
```

Each row describes one observed field in one run. Keep `versions.txt`
beside it for the exact runtime, command and overrides. Compare stock
and locally patched results separately. A full immediate result needs
22 passing operations for a single line or contenteditable, and 23 for
a textarea. A preedit result needs 14 passes and 7 or 8 explicitly
skipped committed-word checks. Protected fields have four independent
checks. The tool flags incomplete repeats, setup errors and partial
suites as unverified. A single mismatch takes precedence over other
results. The exit code is nonzero for any failing or unverified row.
The report only describes observed fields. Also check the launcher's
exit status for clients that could not start or emit any results.
