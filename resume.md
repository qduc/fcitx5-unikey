# Resume fcitx5-unikey development

Updated 2026-12-13 on `master`. Start with the
[tested configurations](docs/compatibility-results.md),
[known limitations](KNOWN_ISSUES.md) and
[compatibility criteria](docs/compatibility.md).
Revision `f0e470f` is the host and composer baseline for the
[run ledger](docs/compatibility-results.csv). The work is local.
No system installation, live profile changes or edits to upstream
`unikey/` were required.

## Goal and scope

Deliver correct Vietnamese text and preserve existing text in supported
Linux configurations. Use immediate editing where the client can apply
it safely. Standard preedit is a supported outcome. Separate defects in
our code from demonstrated external limits. Keep any unexplained loss,
duplication or wrong-field edit open. Record stock failures independently
of private fixes. Recheck affected paths when the application, toolkit,
compositor or input module changes.

## Where the work lives

- The [portable editor](core/README.md) owns composition, raw keystrokes
  and edit plans. The [architecture decision](docs/adr/0003-composition-and-client-editing.md)
  describes host responsibilities and delayed feedback.
- Fcitx5 and [native IBus](ibus/README.md) can both use UniKey VNI,
  UniKey Telex or [standalone VNI](vni/README.md). Standalone VNI requires
  Unicode. Both host binaries still link Fcitx5Utils through UniKey.
  The core and independent VNI library also build on their own.
- [Fcitx delivery](src/unikey-state.cpp) verifies a rewrite against the
  reported source, caret, selection and available neighbors. It batches
  keys across delayed reports and drops pending work on a conflicting
  document. See [delivery tests](test/testdelivery.cpp). A timeout alone
  cannot justify deleting text.
- [Native IBus](ibus/engine.cpp) orders changes against acknowledged
  surrounding text. [Daemon tests](ibus/testibus.cpp) cover delayed
  reports, focus changes, selections, Backspace and raw restoration.
  The Fcitx IBus frontend is a different path.
- [Earlier Firefox traces](docs/ngosen.md#paired-wayland-and-editor-traces)
  show why matching the source matters. On Wayland, exercise the
  long passage, Ctrl+L, and typing just after a native Backspace. See
  the [browser checks](scripts/browser/README.md) and
  [composition lab](scripts/input-lab/README.md#composition-in-real-editors).

## Results of the earlier investigations

- On Firefox with native IBus, `d6a784c`, `7cf2b53` and `9d5100d` keep
  Backspace, word boundaries and selection replacements in key order.
  On X11 the immediate engines passed 222/222 checks using preedit
  for new words and confirmed reports for retone. The preedit engines
  passed 138 checks and skipped 66 committed-word checks.
- `61860d8` and `b1ff1ad` handle bursts across delayed native IBus edits.
  See the [1 ms tests and their private dependencies](docs/compatibility-results.md#rapid-input).
- `e1b7205` guards Firefox Wayland edits during caret delays.
  `8467089` handles a combined report for a rewrite and a native
  Backspace. Keep the [earlier traces](docs/ngosen.md) for comparison.

## Behavior to preserve

- With committed-word editing available, `ca1`, Left, Right, `2` yields
  `cà`. At the end of existing `má`, `2` yields `mà`. With the whole
  word selected, `2` replaces it with `2`.
- A reset, focus change, newly protected field or document replacement
  invalidates stale input. Reproduce a failure with its exact field,
  display, frontend, host and composer. A passing result in another
  configuration does not close it.
- On Firefox Wayland, a native Backspace can overtake an unreported
  rewrite or be overtaken by the next preedit. Verify both the ready
  and the delayed paths in `testdelivery`. Keep ambiguous reports
  provisional until the client confirms the edit. See the
  [rapid input results](docs/compatibility-results.md#rapid-input).
- A user switching input methods in the same field can have pending
  keys after a native Backspace, navigation or a delayed rewrite.
  Resolve these keys while focused. Fcitx can also switch input methods
  before installing new password flags. Do not commit into that transition.
- The [VS Code experiment](scripts/input-lab/electron-fixes/README.md#reproduce-with-a-private-vs-code-editor)
  uses preedit and a confirmed caret to retone a marked word. Keep it
  opt-in. A repeated report after an edit cannot permit a second deletion.
- Preedit is the default. For a problem program use its exact focused
  [PreeditApplications](README.en.md#application-compatibility) name. A
  missing privacy hint remains a separate problem.

## Remaining investigations

If these recur, collect the input method and client traces together
in a disposable session. The original run directories are local to
this checkout and may disappear on a clean build.

- Firefox 162 on KWin at a 1 ms key interval can leave `ca1n` when
  Ctrl+Space arrives before the client confirms `ca`. See
  `build/input-lab.s58gowYJ`. The [per-application preedit workaround](docs/compatibility-results.md#rapid-input)
  passed all 90 switch trials. Preserve the literal keys if the IM
  deactivates before a safe replacement is possible.
- With the private Fcitx IBus bridge, a Firefox textarea once showed
  `máf` on `e559396` in `build/input-lab.PTMUqqIf`. The [follow-up runs](docs/compatibility-results.md#firefox-over-the-private-ibus-bridge)
  did not reproduce it. The report at the time of the key is unknown.
- The [GTK 4 setup timeout](docs/compatibility-results.md#a-setup-timeout-and-its-reruns)
  in `build/input-lab.UqV96pwa` occurred before the tone key.
  Keep this case unverified in the original run.

## Codex Desktop

The observed focused Fcitx context was `gtk3-im:ChatGPT` through the
IBus frontend with flags `0x12`. It lacked SurroundingText (`0x40`).
The inactive Wayland context had `0x72`. The focused context used preedit
even with Immediate Commit and Unicode enabled. Surrounding text case 30
covers this capability choice.

A disposable Electron 39.2.4 editor on XWayland reproduced that frontend
and flag combination. The experiment did not run the Codex editor.
Keep preedit on this path. A queued forwarded-Backspace workaround in
`build/input-lab.VagtF9mJ` passed 24 uninterrupted bursts but failed all
26 trials with a caret move, selection or click in the same field.
The [lab observations](scripts/input-lab/README.md#repeated-replacements-and-interruptions)
explain why that workaround is unsafe.

## Verify locally

The combined Release build with Qt and native IBus passed 167 tests.
The Clang build with AddressSanitizer and UndefinedBehaviorSanitizer
also passed 167. The default Fcitx5 build passed 166 tests and the
Python lab suite passed 23. The separate browser test passed 47 checks
on both the development and Release builds. The [field results](docs/compatibility-results.md#reading-the-run-ledger)
keep failed controls, skipped work and missing evidence separate.

Use a private bus and virtual display for desktop tests. The launchers
print their own report directories. Build output is disposable. Keep
traces private because they can contain synthetic input.

```sh
cmake -S . -B build -DENABLE_TEST=ON
cmake --build build -j6
scripts/test.sh
cmake -S . -B build-ibus -DENABLE_IBUS=ON -DENABLE_QT=OFF -DENABLE_TEST=ON
cmake --build build-ibus -j6
ctest --test-dir build-ibus --output-on-failure
PYTHONPATH=scripts/browser:scripts/input-lab /usr/bin/python3 -B -m unittest discover -s scripts/input-lab -p 'test_*.py'
PASSAGE_REPEATS=100 scripts/test-browser.sh
scripts/test-apps.sh
scripts/test-apps.sh --writer-fcitx
```

The [run instructions](docs/compatibility-results.md#rerunning-the-checks)
cover the toolkit and browser matrix. The lab probe is for disposable
sessions only. Leave it uninstalled.
