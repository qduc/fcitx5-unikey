# Tested Vietnamese input configurations

**Start with preedit.** Leave `ImmediateCommit` and `ModifySurroundingText`
off in Fcitx5, or choose a [native IBus preedit engine](../ibus/README.md).
Space commits the composed word. With these settings, to change an old
word, select it and type it again.

For immediate editing, check the application **and** the input path.
In VNI, type `ca1`, press Left and Right, then press `2` to change
`cá` to `cà`. In Telex use `cas` and then `f`. A successful new word
alone tells you little about that edit. Use [PreeditApplications](../README.en.md#application-compatibility)
to opt a program out by its exact focused Fcitx name.

For the separate Fedora 45 live desktop test of the published RPM, see the
[KVM guest observations and reproduction steps](../scripts/desktop-lab/README.md).

## Scope

Measured on Fedora 45 with Fcitx5 5.1.25, IBus 1.5.35, KWin 6.8.4,
XWayland 24.1.15 and private Xvfb sessions. The [run ledger](compatibility-results.csv)
covers revision `f0e470f`. The three input choices are UniKey VNI,
standalone VNI and UniKey Telex with Unicode output. Tests use synthetic
text, temporary profiles and build-tree hosts. No changes to the installed
desktop are needed.

- **Full** means immediate visibility, composition and committed-word
  editing passed in that ordinary field. **Preedit + retone** composes
  new words in preedit and can edit existing words. **Preedit only**
  supports composing and committing new words.
- **Stock** uses unmodified client libraries and input modules.
  **Private** includes at least one lab patch to another project.
  Installing this addon does not install those fixes.
- The [criteria](compatibility.md) apply per field. A passing password
  check describes observable behavior. It cannot establish that an input
  module withheld the field's contents. Check [protected input](#protected-input)
  separately.

The ledger records **28,740 operations in 210 runs**. It covers 70
configurations, each with all three input choices. All 248 wrong results
occurred in stock runs with immediate editing enabled. Preedit skips
committed-word tests, and the two stacks cover different configurations.
The counts include deliberate tests of known failure cases.

| Client stack / requested mode | Runs | Passed | Skipped | Mismatches | Errors |
| --- | ---: | ---: | ---: | ---: | ---: |
| Stock / Preedit | 87 | 7,911 | 3,618 | 0 | 42 |
| Stock / Immediate | 72 | 7,183 | 1,005 | 248 | 63 |
| Private / Preedit | 3 | 312 | 138 | 0 | 0 |
| Private / Immediate | 48 | 7,922 | 297 | 0 | 1 |
| Total | 210 | 23,328 | 5,058 | 248 | 106 |

See the [field grades and failure breakdown](#reading-the-run-ledger).
The rapid typing, separate application tests and reruns below are
outside these totals.

## Stock clients

The Fcitx5 lab enables both editing options for the opt-in tests. Native
IBus uses its immediate engines. A client may still use preedit when it
lacks a reliable editing path. The table describes ordinary fields.

| Application | Display and input path | Opt-in behavior or limit |
| --- | --- | --- |
| GTK 3.24.52 and 4.24.2, Qt 5.15.18 and 6.12.1 | KWin, native Wayland text input | Full in single-line and multiline entries. GTK 4 has a sensitive-field exception. |
| GTK 3 and 4 and Qt 6 | [Sway 1.12 with wlroots 0.20.2](../scripts/input-lab/wlroots/README.md), native Wayland | Full in ordinary immediate tests. Qt 6 can fail to activate a different field, including in preedit. GTK 4 omits a sensitive hint. Qt 5 did not bind the compositor's text input protocol. |
| GTK 3 and 4 | Direct Fcitx GTK module 5.1.8 | A reset can hide an unchanged report. An existing `má` can become `má2`. Prefer preedit. |
| Qt 5 and 6 | Direct Fcitx Qt module 5.1.17 | A replaced text area can inherit the previous caret. Prefer preedit. |
| Qt 5 and 6 | IBus module connected to Fcitx5 | Surrounding-text messages and offsets disagree. Even ordinary typing can fail. Prefer preedit. |
| Qt 5 and 6 | Native IBus on Wayland | Full in the ordinary widgets. Sensitive-field handling fails with the stock plugins. |
| Firefox 162.0 and Google Chrome 157.0.8103.78 | KWin, native Wayland | Full in input, textarea and contenteditable. The separate address-bar test uses Ctrl+L. |
| Firefox | GTK Fcitx module or native IBus on Wayland, X11 or XWayland | Preedit + retone. |
| Firefox | GTK IBus module connected to stock Fcitx5 | Preedit only. See the [private bridge observation](#firefox-over-the-private-ibus-bridge) before relying on retone. |
| Electron 39.2.4 and 43.8.13 | KWin, native Wayland | Preedit + retone in the disposable web editor. |
| Chrome and Electron 39 | GTK modules on X11 or XWayland | Preedit only. The focused contexts lack surrounding text. |
| GTK 3 and 4 inside [Bubblewrap](../scripts/input-lab/SANDBOX.md) 0.13.1 | KWin, native Wayland | Full for ordinary entry and textarea. This fixture does not exercise a specific Flatpak or Snap. |

The browser fixtures measure the selected web controls. A packaged app
can supply different hints and controls. In particular, the Electron
XWayland editor reproduces the observed Codex Desktop IBus capabilities.
It does not test the Codex editor itself.

## Rapid input

These are additional tests, separate from the ordinary field grades.
The delay is the lab's keyboard event setting. Client processing and
feedback can take longer.

**GTK and Qt.** All 1,728 checks at 1 ms passed in the four private
Wayland configurations (`im-kwin`, `im-direct`, `im-bridge` and
`im-native`). Each tested both ordinary fields in GTK 3, GTK 4, Qt 5
and Qt 6. The six operations were continuous typing, successive
modifiers, shape and tone, Backspace across a word boundary, mixed
languages and selection replacement. Each ran three times per input
choice. These results depend on the [private builds](#private-test-dependencies).

**Firefox 162, Fcitx5 and KWin Wayland.** When Firefox receives a
Backspace followed by a letter, it can start composing the letter
before it processes the deletion. For example, `xin cá!` can become
`xin cá!b` instead of `xin cáb`. The addon now waits for the old
selection or the text on both sides of the caret to confirm the
deletion. All 576 [Backspace checks](../scripts/input-lab/README.md#composition-in-real-editors)
passed across three editors, three input choices and four operations at
1 ms and 12 ms.

Changing a tone after Backspace also exercises a second race. In one
protocol trace Firefox reported `xin can` and then `xin cá`, skipping
the intermediate spelling `xin cán`. Waiting for another deletion left
the literal digit in `xin cá2`. The addon now recognizes the combined
result. An intermediate report that could represent the removal half
of a rewrite cannot on its own release another edit. These additional
trials cover all three input choices and all three ordinary fields.
The table shows successful trials out of all attempts.

| Firefox operation | Mode | 1 ms | 12 ms |
| --- | --- | ---: | ---: |
| Retone after Backspace, `xin cán` → `xin cà` | Immediate | 90/90 | 90/90 |
| Backspace, letter, Ctrl+Space | Immediate | 45/45 | 45/45 |
| Backspace, letter, Ctrl+Space | Preedit | 45/45 | 45/45 |
| Tone, letter, Ctrl+Space | Immediate | 5/45 | 45/45 |
| Tone, letter, Ctrl+Space | Preedit | 45/45 | 45/45 |

**Switching input methods.** Use preedit if you need to switch while
typing a word. In immediate mode, wait until the tone appears before
pressing Ctrl+Space. In one failed VNI trial at 1 ms, Firefox reported
only `c` by the time Fcitx deactivated UniKey. The engine could not
verify that it was safe to replace `a`. It committed the pending `1n`,
and the next report was `ca1n`. The expected text was `cán`. This is a
failed conversion even though all the original keys survived. Of the
40 misses, 27 left `ca1n` in VNI and 13 left `casn` in Telex. Reproduce
it with the [switch trials](../scripts/input-lab/README.md#switching-input-methods-during-a-burst).

To keep immediate editing elsewhere, add the exact Firefox program
name from Fcitx DebugInfo to [PreeditApplications](../README.en.md#application-compatibility).
On this system it was `org.mozilla.firefox`. With both global editing
options on, this exception passed all 90 switches at 1 ms. To reproduce
it, set `LAB_PREEDIT_APPLICATION=org.mozilla.firefox` for the switch trials.
With that same setting, paired Firefox and Chrome runs at 12 ms confirmed
the scope of the exception. Firefox passed 126 preedit checks and skipped
66 committed-word checks. Chrome retained immediate editing and passed
all 201 checks. Both browsers used the same Fcitx process for each input
choice.

### Firefox over the private IBus bridge

The [experimental Fcitx bridge](../scripts/input-lab/qt-fixes/README.md#exercise-firefox-through-the-fcitx-ibus-bridge)
requests surrounding text after focus. During testing on revision
`e559396` one Telex textarea trial on Wayland started preedit with
`f` after `má` and showed `máf` instead of `mà`. The DOM recorded
the caret after the word. The original run did not record which
surrounding text was available to the engine at that moment. Keep the
cause open. The same operation passed 120 isolated repetitions and
160 repetitions after replacing an input field with a textarea.
It also passed 24 repetitions after running the complete input suite.
In 70 further switches, a private D-Bus trace recorded the expected
`má` and caret at 2 before the tone key and the request to delete
one character before the caret. On `f0e470f`, ten fresh Firefox
profiles passed 740/740 checks using the full Telex command, including
the switch to a textarea. These successes cannot establish the cause
of the original miss. Use preedit and retype the selected word.

## Applications with separate fixtures

| Application | Tested behavior |
| --- | --- |
| [KWrite and Kate 26.12.0](../scripts/browser/README.md#measured-in-fedora-kde) | Immediate editing in Wayland documents, with one preedit fallback in KWrite. The suffix checks verify text and caret before Space. |
| [LibreOffice Writer 26.8.3.1](../scripts/browser/README.md#writer-with-the-direct-fcitx-module) | Preedit on GTK 3 Wayland. Full with KF6, direct Fcitx and the experimental `LibreOfficeDirectEditing` option. Coverage is limited to Writer documents. |
| [VS Code 1.150.0](../scripts/input-lab/electron-fixes/README.md) | Preedit by default. Experimental `VSCodeSurroundingEditing` supports preedit + retone with native Wayland text-input-v3. |
| Konsole 26.12.0 | Preedit on the tested terminal input line. Applications running inside the terminal can handle keys differently. |
| [SDL](../scripts/input-lab/sdl/README.md) 3.4.22, sdl2-compat 2.32.74 and SDL2 Classic 2.32.4 | Use preedit on native Wayland. The X11 and XWayland paths also compose new words without editing old ones. Classic was tested with UniKey VNI only. |
| [Swing on OpenJDK 25.0.5.1](../scripts/input-lab/java/README.md) and [Wine 11.23 Notepad](../scripts/input-lab/wine/README.md) | Preedit through XIM on X11 and XWayland. The checks read Swing widget state and saved Notepad documents. |
| [WebKitGTK 2.54.3](../scripts/input-lab/webkit-fixes/README.md) | Unsupported for immediate editing and seamless changes between same-purpose fields. Finish or cancel preedit before switching. The GTK wrapper omits deletion and WebKit can combine two focus events into one. |

The separate browser suite passed 47/47 checks including the long
passage and Firefox address-bar autocomplete. The five desktop editors
returned 134 passes and 25 limited results. One KWrite standalone VNI
trial showed `cá` in preedit and committed `cá ` on Space. The final
text and caret were correct. Six fresh KWrite runs passed all 66 checks
with immediate editing. The other limited results reflect preedit in
Konsole, Writer and VS Code. Writer's separate KF6 opt-in suite passed
36/36 checks. Across X11 and XWayland, Swing passed 150/150 and Wine
Notepad passed 84/84.

**VS Code.** The stock preedit control passed 12/12. The opt-in path
passed 36/36 ordinary and 180/180 rapid navigation checks. In 63 of
the 189 retone trials, the editor reported extra text after the
document before the edit. For example, the buffer report said `cáac`
with both offsets at byte 3. The [trace check](../scripts/input-lab/electron-fixes/README.md#reproduce-with-a-private-vs-code-editor)
confirmed the caret and selection, the deletion of `cá`, the commit
of `cà ` and the final offsets at byte 4. The saved document had to
match exactly, including any text after the edited word.

**SDL.**
On stock Wayland, SDL 3 can produce `ca1 ` instead of `cá ` with
immediate editing. [Protocol traces and private controls](../scripts/input-lab/wayland-fixes/README.md)
show how a missing report becomes a valid-looking empty buffer. The
immediate control passed 3/10. The targeted preedit setting passed
30/30. The nine standard SDL runs passed 210/210 with preedit on
Wayland and immediate mode requested on X11 and XWayland. For any client that
silently ignores deletion, a duplicate can already be visible before
feedback reveals the problem. Correct that word and select preedit.

## Protected input

Password trials require literal input. Sensitive fields can use preedit
but must leave existing text alone. Each suite checks a prefilled word,
selection replacement, typing, and return to a normal field. The normal
field must first compose correctly. A failed control makes the protected
trial inconclusive.

- GTK 3 has no private hint for the fixture. Its sensitive field stays
  unverified. GTK 4 on Wayland can omit the sensitive bit. The stock GTK
  Fcitx module and Qt IBus plugins can also omit hints. Selecting preedit
  cannot supply a missing hint. See [known limitations](../KNOWN_ISSUES.md#protected-fields).
- [Rapid password entry](../scripts/input-lab/electron-fixes/README.md#lost-keys-during-rapid-password-entry-on-kwin)
  in Electron 43 and Chrome 157 can drop a key at 1 ms intervals.
  With UniKey unloaded, Fcitx keyboard-us lost keys in 9/30 and 5/30
  trials, respectively. The same KWin session setup without Fcitx lost
  none in 30 trials per client. Wait for stable focus and pace automated
  typing. The engine cannot recover a key it never received.

## Reading the run ledger

Each row of the [CSV](compatibility-results.csv) represents one launcher
invocation. The `run_id` identifies a local, disposable report directory.
`immediate_requested` records the setting, even when the application
uses preedit. A field count combines an application and a field type
within that run. Operation counts include each repetition. A skipped
operation contributes no pass. An error can leave a field unverified
even when some operations passed. A mismatch marks the field failing.
The columns ending in `_fields` count fields in each grade. The matching
columns without that suffix list them as `application.field`.

The 210 runs produced 1,992 field grades.

| Client stack / requested mode | Full | Preedit + retone | Preedit only | Protected checks passed | Unverified | Failing |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Stock / Preedit | 0 | 0 | 480 | 294 | 42 | 0 |
| Stock / Immediate | 126 | 72 | 135 | 144 | 33 | 30 |
| Private / Preedit | 0 | 0 | 18 | 15 | 3 | 0 |
| Private / Immediate | 257 | 27 | 36 | 246 | 34 | 0 |
| Total | 383 | 99 | 669 | 699 | 112 | 30 |

Across the stock control runs, 218 mismatches were ordinary Qt edits
through the Fcitx IBus bridge. Six involved a replaced Qt textarea
with direct Fcitx. The remaining 24 involved sensitive fields, 12 in
GTK 4 on KWin or Sway and 12 in Qt with native IBus. The same failing
control can block several other tests. On the unmodified bridge, 48
protected Qt checks stopped because the ordinary field failed to
compose first. On Sway, 57 Qt 6 checks timed out waiting for an
[active input context](../scripts/input-lab/wlroots/qt-native/README.md#when-the-next-widget-does-not-activate).

All 30 failing fields passed their corresponding tests with the
[private dependencies](#private-test-dependencies) on the same engine
build. Eighteen ordinary fields reached Full and 12 passed their
protected checks. The 112 unverified fields include 84 GTK 3 sensitive
fields without a testable hint, 27 fields affected by the stock control
errors above and [one setup timeout](#a-setup-timeout-and-its-reruns).

The `im-bridge` runs also set `LAB_QT_IBUS_PORTAL=1`. Repeating the three
`stock-bridge` commands with only that setting changed left all 627
outcomes unchanged, including the 218 Qt mismatches and the 48 blocked
checks. All 266
passed with the [patched Qt plugins and Fcitx bridge](../scripts/input-lab/qt-fixes/README.md#exercise-qt-through-the-fcitx-ibus-portal).
The three extra controls are outside the totals above.

The last column gives the Bash command, including the host and composer.
Use the lab dependencies below. Point `ELECTRON` to 43.8.13 for the
`e43` configurations and 39.2.4 for the other Electron runs. The
`chromium` fixture used Google Chrome. The browser tests cover input,
textarea, contenteditable and password. The toolkit tests cover input,
textarea, password and sensitive fields, except for the two ordinary
fields in the sandbox.

For Fcitx5, `fcitx_private_set`, `fcitx_private_clear` and
`fcitx_private_unknown` report whether the focused input context
advertised a password or sensitive flag just before synthetic typing.
The `fcitx_private_after_*` columns repeat that observation after typing.
Unknown includes a missing focused context or a blocked test. These
columns do not apply to native IBus.
Outcome and signal are independent. A preedit engine can leave existing
text intact even when the field never identifies itself as sensitive.
For example, Electron 43 on KWin set the password bit at entry and
cleared it by the end of typing. In the direct GTK 4 module, the
initial flag was unavailable. The sensitive bit was clear after typing
with the stock module and set with the private patch.

### A setup timeout and its reruns

In `input-lab.UqV96pwa`, GTK 4 on Wayland with standalone VNI and
the private Fcitx IBus bridge did not move the caret on Left during
the setup for `retone-existing-word`. The launcher had requested
keyboard-us and had not yet sent the tone key. The input field remains
unverified in this run. The cause of the setup timeout is unknown.
Repeating the entire command in `input-lab.8VcasaB8` yielded 208 passes
and one skipped GTK 3 sensitive check. Another 100 targeted repetitions
of the GTK 4 operation passed in `input-lab.jrJa3YNj`. The reruns are
outside the ledger.

### Private test dependencies

Set the corresponding paths from the linked instructions before using
a private row. The same command without the overrides tests a different
stack. Use temporary profiles for these experiments.

| Configuration | Extra build-tree libraries or modules |
| --- | --- |
| `im-kwin` | [GTK 4 with the Wayland private hint](../scripts/input-lab/gtk-fixes/README.md#gtk-4-private-fields-on-wayland) |
| `im-direct` | [GTK 3 and GTK 4 Fcitx modules](../scripts/input-lab/gtk-fixes/README.md) and [Qt 5 and Qt 6 Fcitx modules](../scripts/input-lab/qt-fixes/README.md) |
| `im-native` | [Qt 5 and Qt 6 IBus plugins](../scripts/input-lab/qt-fixes/README.md#exercise-the-patched-clients) |
| `im-bridge` | The same Qt IBus plugins and the [Fcitx IBus portal](../scripts/input-lab/qt-fixes/README.md#exercise-qt-through-the-fcitx-ibus-portal) |
| `ff-bridge`, `chrome-bridge` | [Fcitx IBus bridge](../scripts/input-lab/qt-fixes/README.md#exercise-firefox-through-the-fcitx-ibus-bridge) |
| `sway`, `safe-sway` | GTK 4 with the Wayland private hint and the [Qt 6 Wayland plugin](../scripts/input-lab/wlroots/qt-native/README.md) |

## Rerunning the checks

Follow the [lab setup](../scripts/input-lab/README.md#composition-in-real-editors)
and [private display instructions](../scripts/input-lab/X11.md). The
composition launcher uses the build-tree addon with `--vni` or `--telex`.
The commands below exercise stock paths.

```bash
lab=scripts/test-input-lab.sh
widgets=(--gtk 3.0 --gtk 4.0 --qt 5 --qt 6 --field input --field textarea --field password --field sensitive)
web=(--field input --field textarea --field contenteditable --field password)
"$lab" --vni --display wayland --module wayland "${widgets[@]}"
"$lab" --vni --display x11 --module fcitx --preedit "${widgets[@]}"
"$lab" --telex --display xwayland --module ibus --preedit "${widgets[@]}"
VNI_HOST=ibus "$lab" --vni --display wayland --module ibus --ibus-immediate "${widgets[@]}"
VNI_COMPOSER=standalone "$lab" --vni --app firefox --display wayland --module wayland "${web[@]}"
python3 scripts/input-lab/report.py --json "$run_dir"
```

Set `run_dir` to the directory printed by the corresponding launcher.
Use Bash for the arrays. Repeat with `--telex` or
`VNI_COMPOSER=standalone` and `--vni`. For stock preedit, use `--preedit`
on Fcitx5 or omit `--ibus-immediate` on native IBus. Check both the launcher
exit and the [field audit](../scripts/input-lab/README.md#auditing-a-run).
Keep raw traces private because they can contain text.
