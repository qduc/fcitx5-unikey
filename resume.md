# Resume fcitx5-unikey development

Updated 2026-12-12 on `master`. Start with the [editing contracts](core/README.md),
[architecture decision](docs/adr/0003-composition-and-client-editing.md)
and [lab commands](scripts/input-lab/README.md). All work is local. No
installation, live profile changes or upstream `unikey/` edits.

## Active goal — reliable Vietnamese typing on supported Linux configurations

Follow the [compatibility criteria](docs/compatibility.md). Fix input loss,
duplication and unsafe edits within our control. Verify immediate editing
where supported and accept safe preedit elsewhere. Document proven external
limitations and any workaround. Upstream changes and exhaustive application
coverage are outside the completion criteria.

Implementation and lab runs are paused. The open investigations are Firefox
Wayland caret delays, native IBus typing bursts and intermittent Firefox
input failures through native IBus on X11. Keep unexplained failures open.
The working tree contains in-progress fixes and regression tests.

## Current implementation

Both Fcitx5 and [native IBus](ibus/README.md) run the shared editor with
UniKey or [standalone VNI](vni/README.md). Fcitx5 defaults to UniKey.
Standalone VNI requires VNI, Unicode and `StandaloneVNI=True`. Native IBus
offers preedit and opt-in immediate engines. Both host binaries still link Fcitx5Utils
through UniKey. The standalone editor and VNI library build independently.

- `5fdffad` extracted the editor and added the private lab.
- `b8ca960`, `41db979`, `980a612`, `2a6275d` and `49d1ed9` added the
  second composer and host, build options and switching.
- `47f85dd` and `cbd334b` guarded Firefox rewrites and field changes.
- `bf7598b` added host and composer selection and tracing in the lab.
- `e5c3f45` and `d4539d6` reconcile raw undo and consecutive modifiers
  with the last verified spelling on Firefox Wayland.
- `3ade34a` allows one VNI continuation during a one-character delay.
- `5ad7c40` detects ignored deletions and uses preedit for sensitive fields.

## Verification on 2026-12-12

The following figures are an earlier baseline, before native IBus
immediate editing and the expanded GTK, Qt and browser suites.

Default and Qt-disabled builds passed 12/12 each, editor-only 2/2,
standalone VNI with ASan/UBSan 3/3 and IBus-enabled 13/13. The daemon
test passed ten consecutive runs. Browser checks passed 46/46
(`build/browser-test.Zulr6rEW`). KWrite, VS Code and Konsole passed 3/3
(`build/apps-test.lmplIJpC`).

Baseline contenteditable matrix across Electron 39.2.4, Google Chrome and
Firefox. Each row skips nine committed-text checks on preedit paths.
Reports live under `build/input-lab.*` for Fcitx5 and
`build-ibus/input-lab.*` for native IBus.

| Host | Composer | Pass | Mismatch | Report |
| --- | --- | ---: | ---: | --- |
| Fcitx5 | UniKey | 78 | 0 | rp2mOtVR |
| Fcitx5 | Standalone VNI | 78 | 0 | J3W1kerY |
| Native IBus | UniKey | 33 | 0 | yH1qWY8x |
| Native IBus | Standalone VNI | 33 | 0 | t17TwfU7 |

## Compatibility evidence and limits

The earlier Firefox run `OIMEAaBe` missed four restorations and one
sentence. Firefox reported `ca` while the DOM displayed `cá`. A separate
run `F4KrUNK0` missed consecutive modifiers in all three field types.
After the fixes, the traced Firefox Wayland run `e7XzCGGv` passed 45/45
across input, textarea and contenteditable. The 100-repeat Firefox
passage run `build/browser-test.OdQjFnVj` passed 23/23. One earlier
Electron IBus setup timed out (`pGP84lUe`). The full rerun passed.

Keep the older observations below for regression work. A green run
cannot establish protocol ordering for every application. Tests cover
a one-character delayed report and an unchanged spelling at the same
caret. Arbitrary lag still permits literal fallback. Surrounding-text
case 44 simulates a client that ignores deletion. The first duplicate
can remain visible. Case 45 checks sensitive-field preedit. Use the
lab commands above to reproduce failures without changing live profiles.

## Codex Desktop input path

Measure application behavior before choosing a replacement strategy.
Codex had two Fcitx contexts. The focused one was `gtk3-im:ChatGPT`
on IBus with flags `0x12`, missing SurroundingText (`0x40`). The inactive
Wayland context had `0x72`. Immediate Commit and Unicode were enabled.
`UnikeyState::immediateCommitMode()` falls back to preedit in the focused
context. Surrounding text case 30 passed.

The private lab now reproduces the focused IBus frontend and flags
with Electron 39.2.4 via Xwayland. See scripts/input-lab/README.md for
the full command, runtime setup, matrix and timing caveats. No installed
app was changed. Keep the probe private.

Local web reports under build/input-lab.* (see results.jsonl)

- T3BoTB8z outside the sandbox had 115 passes, 27 mismatches and two
  unreadable newline records. BTOca1d0 reran both affected Wayland
  contenteditable sets after the encoding fix and passed 16/16.
- CNeiLKQD inside the sandbox had 101 passes, 43 mismatches, no errors.
  TOdBtqb3 tested the Electron IBus contenteditable gaps of 5 and 50 ms.
- aErFnAd4 captured Chrome IBus input reversing Backspace and commit.
  NfV9ybe6 passed the six native GTK3 IBus controls.

## Lab outcome, 2026-12-12

Retain standard preedit on the observed Codex IBus path. The disposable
Electron editor matches its frontend and capabilities. It does not run
Codex's own editor. Native deletion failed and forwarded Backspace could
race the next insertion. A queue plus timer passed all 24 uninterrupted
bursts but failed all 26 same-field move, selection and click trials.
Focus changes protected the next field while leaving the original deletion
in place. See `build/input-lab.VagtF9mJ` and the lab README. Do not ship
this fallback.

Three regressions reproduced before the fixes and passed afterward.

- Surrounding case 42 clears replay history on input method switch.
  Changing the field to `má` while inactive and pressing `2` now yields `mà`.
- Key handling case 23 replaces the committed word on the second Shift.
  No duplicate preedit is published. The private VNI profile disables
  Fcitx's alternate Shift trigger so both taps reach UniKey.
- Surrounding case 43 preserves ordinary preedit when a late report
  arrives for the previous word. Firefox lost the first letter of `tiếng`
  in the preedit control before the fix.

Verification in this checkout

- Both default and Qt-disabled CTest builds passed 9/9.
- Real VNI contenteditable passed 57 applicable checks with 9 skips
  (`cOQAY4Xe`). Forced preedit on Wayland input passed 24 with 9 skips
  (`5v7LQUM5`). Each preedit context skips three committed-word cases.
- Chrome and Firefox passed 46/46 (`browser-test.fKFAjHN2`) in immediate
  mode before the separate ordinary preedit fix. KWrite, VS Code and
  Konsole passed 3/3 (`apps-test.TU520KJ3`).

## Earlier Firefox deletion investigation

The sandbox run `build/browser-test.jhV1OPsz` captured the intermittent
deletion with both traces and the disposable Wayland vsync preference
disabled. See docs/ngosen.md and scripts/browser/README.md. The simulator
reproduces `tiêng → tg → tếngg` at an intermediate deletion endpoint.
Identify where the client applies the byte range before changing the
immediate edit policy. The evidence rules out using lag alone as a signal.
Keep the issue open before promotion.

## Input lab baseline

The lab uses the shared private session in `scripts/browser/apps.py`.
Run only the launcher, never install the probe.

```sh
scripts/test-input-lab.sh
scripts/test-input-lab.sh --gtk 3.0 --module ibus
```

The launcher exits nonzero for either a measured mismatch or a harness
error. Check `results.jsonl` in the printed directory. Two complete runs
on KWin 6.8.4 and Fcitx 5.1.25 measured GTK3 and GTK4 entries over Wayland,
IBus and Fcitx D-Bus. Local reports may disappear during build cleanup.

| Report | Pass | Mismatch | Error |
| --- | ---: | ---: | ---: |
| `build/input-lab.SOaJiHw1/results.jsonl` | 30 | 6 | 0 |
| `build/input-lab.JhAnvBEY/results.jsonl` | 29 | 7 | 0 |

- All six contexts advertised surrounding text. Native deletion followed
  by commit passed 12/12. The web trials above cover the Codex capability set separately.
- Wayland showed `xế → xếâ → xế` when asked to forward Backspace then
  commit â. GTK3 Fcitx D-Bus showed both orders across the two runs.
- GTK3 and GTK4 IBus both reported `0x1000052`. Forwarded Backspace worked
  on GTK3 and failed on GTK4. Flags alone did not predict the result.
- All 13 mismatches involved forwarded Backspace. Two runs establish
  examples, not failure rates. See the lab README for the per-path matrix.
- `scripts/test-apps.sh` passed 3/3 after sharing the session setup.

## Typing behavior to preserve

Match the Windows UniKey experience on Linux. Browsers should see each
character for autocomplete, and VNI modifiers should work on previously
committed Vietnamese words after navigation. Automate testing so the user
doesn't have to relay results. Keep the changes separable for upstream review.

- Typing `ca1`, Left, Right, `2` should yield `cà`.
- At the end of an existing `má`, pressing `2` should yield `mà`.
- With the entire word selected, pressing `2` should replace it with `2`.
  Ngó Sen's selection retone is an optional idea, not enabled here.
- Preserve standard preedit and the fallback for clients such as VS Code
  and Konsole. Leave the upstream `unikey/` engine untouched.

## Earlier integration work

- `e1b2bd2` merged upstream 5.1.13 (`e1bd21c`), restored upstream regression
  coverage and fixed standard preedit Space skipping UniKey restoration.
- `c8ede0a` added selection checks and recorded the Firefox failure below.
- `6fd3700` completed phase 2A. In `src/`, `composition.cpp` applies UniKey
  output for live typing and replay. `client-policy.cpp` maps app names to
  compatibility settings. `edit-plan.cpp` classifies cursor changes and
  plans edits without Fcitx Core or UniKey. Fcitx executes the operations.
  `unikey-state.cpp` still owns history, recovery, predicted cursor and timers.

- `980d4a4` extracted EditSession, with case 40 covering replay and reset.
- `05afc2e` fixed history surviving focus loss. Case 41 failed before the
  fix with `cà` instead of `mà` in the new field.
- `065d5e5` added simulated late, reordered and missing reports, a separate
  refresh policy and optional browser traces. See ADR 0003 and docs/ngosen.md.

## Firefox trace follow-up

Earlier private Firefox 162 traces inside the development sandbox
passed 11/23 twice (OictqzL7 and vFUpUaFn). The initial `ca1` produced
`cacá` with a persistent reported cursor of 0. Outside the sandbox
tuVevSWW passed 23/23. See docs/ngosen.md for the matched page events.
These runs leave the original intermittent deletion issue open.

## Earlier Firefox trace

Run `TRACE_EDITS=1 scripts/test-browser.sh firefox`. Compare the ordered
`[edit]` lines in kwin.log with input events in firefox.json. Keep isolated.
One earlier two-browser run passed 45/46. See build/browser-test.3WBpIpoo for
the second `tie → te → têe` (final `tếng`). Traced Firefox runs passed
23/23 at 20 repeats (r7BAEaMY) and 100 repeats (6ybErPeS). Both reported
cursor 31 vs predicted 32 at that edit. A one-character lag alone cannot
identify a bad delete. Both builds passed 9/9 and desktop apps passed 3/3.

## Open reliability issue — Firefox on Wayland

One integration run passed 45/46 checks. In the 500-key passage the second
`chao2` became `cào`. The page reported `chao → co → càoo` before Space.
Local evidence is in `build/browser-test.o3wd5lAB/firefox.json` in the
integration worktree. Build artifacts may disappear after cleanup.

Deleting two characters at cursor 3 instead of 4 would explain the sequence.
The cause is unconfirmed. Compare a late report of `cha` at cursor 3 with
a real caret move to position 3 in `chao`. Correlate the requested deletion,
application events and reported cursor. The planner still requests a
two-character deletion for the late report. Its test documents current
behavior and cannot prove where the client applies the deletion.

## Verification

For the earlier integration builds, run from
`/home/qduc/.codex/worktrees/phase1/fcitx5-unikey`. The desktop scripts use isolated Wayland
sessions. The longer Firefox run is a stress test, not a guaranteed reproducer.

```sh
cmake --build build -j6
ctest --test-dir build -R testediting --output-on-failure
ctest --test-dir build --output-on-failure
cmake --build build-unit -j6
ctest --test-dir build-unit --output-on-failure
scripts/test-browser.sh
scripts/test-apps.sh
PASSAGE_REPEATS=100 scripts/test-browser.sh firefox
```

Before phase 2B, both default and Qt-disabled builds passed 9/9 tests. Two browser
runs during the refactor passed 46/46 each. KWrite, VS Code and Konsole
passed 3/3. Keep the Firefox issue open before promoting this branch.
