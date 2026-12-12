# Ngó Sen and VNI editing

On 2026-12-12 we compared [Ngó Sen 1.15.3](https://github.com/ngosen/ngosen/tree/50cdb600863d55433b8dc386f878753dc5f4abba)
in Gõ Sen mode with this fork at `bf2f27a` in Immediate Commit mode.
Ngó Sen uses Rust Bamboo Core. We kept UniKey for its familiar VNI behavior.

## What we observed

We used VNI and clean Chrome and Firefox profiles on virtual KDE Wayland.
Both engines passed address-bar autocomplete, continuous typing, the 500-key
passage, Backspace and mixed text. Both produced the expected sentence in
KWrite, VS Code and Konsole. The same four differences occurred in both
browsers, accounting for 34/42 checks on Ngó Sen and 42/42 here.

| Action | Ngó Sen | This fork |
| --- | --- | --- |
| Type `ca1`, Left, Right, `2` | cá2 | cà |
| Press End then `2` in a field containing `má` | má2 | mà |
| Navigate after `ca` in `left ca end`, press `1` | left ca1 end | left cá end |
| Move the caret before the final `n` in `test can` via JavaScript, press `1` | test ánn | test cán |
| Separate check, select all of `má` and press `2` | mà | 2 |

These tests measure our preferred interactions. Ngó Sen distinguishes clicks,
selections and navigation. The JavaScript case did not exercise a physical
click. The [retone logic](https://github.com/ngosen/ngosen/blob/50cdb600/src/core/ngosen-state-retone.cpp)
suggests a useful optional feature. Keep ordinary selection replacement
distinct from retone and browser autocomplete.

## Lessons for the fork

- Track what we asked the application to change and what it has confirmed.
  Check the intended suffix and UTF-8 boundaries before deletion. When the
  report lags, consider bounded waiting and key replay. Cancel on focus change.
- Both projects independently used empty commits to refresh Firefox. Ngó Sen
  [limits requests](https://github.com/ngosen/ngosen/blob/50cdb600/src/core/ngosen-state-replace.cpp#L1634-L1674)
  when reports are outstanding and avoids clients where an empty commit has
  side effects. Investigate this before expanding our timer workaround.
- Model delayed, reordered and missing reports with a [fake application](https://github.com/ngosen/ngosen/tree/50cdb600/test/core).
  Keep real browser checks for toolkit behavior.
- Separate generic editing from [client workarounds](https://github.com/ngosen/ngosen/blob/50cdb600/docs/typing-without-preedit.md).
  [Upstream feedback on PR 70](https://github.com/fcitx/fcitx5-unikey/pull/70#issuecomment-7226617650)
  favors standard Fcitx APIs and excludes platform logic from the engine.

No Ngó Sen source was imported. See its [reuse and credit guidance](https://github.com/ngosen/ngosen/blob/50cdb600/README.en.md#reusing-ngó-sens-code-or-ideas)
before adopting implementation details.

## Follow-up on upstream 5.1.13

The first integration run on 2026-12-12 passed 45/46 browser checks.
In Firefox's 500-key passage the second `chao2` became `cào`. The page
reported `chao`, then `co`, then `càoo` before the next space. This is
consistent with deleting two characters one position behind the caret.
The page events alone cannot establish which component had stale state.

A repeat on `e1b2bd2` with explicit selection range checks passed 46/46.
The [delivery tests](../test/testdelivery.cpp) now exercise this case.
`delayed-caret` reports `cha` at 3, then `chao` at 3 while the field
contains `chao` at 4. The addon leaves the word alone until confirmation
and completes `chào tiếng ` with the keys typed during the delay. Repeat
the live passage with `PASSAGE_REPEATS=100 scripts/test-browser.sh firefox`.

## Session extraction and Firefox traces

After the session extraction and focus fix, the two-browser run passed
45/46 checks. In Firefox the second `tiếng` became `tếng`. The page
reported `tie` at 32, `te` at 30, then `têe` at 31. The trailing `e`
remained after the caret. The [simulated client](../test/testediting.cpp)
reproduces this and the earlier `chao` sequence by ending the deletion
at the previous caret and inserting at the start of the deleted range.

Use `TRACE_EDITS=1 scripts/test-browser.sh firefox` for an isolated trace.
Match the ordered `[edit]` records in `kwin.log` with the page input events
in `firefox.json` in the printed log directory. Traces include typed text.
Both 20 and 100 repeats passed 23/23 checks with tracing. In both runs
the second `tie` in the long passage had reported cursor 31 and predicted
cursor 32. The request removed one character and inserted `ê` successfully.

The failed run recorded page events only. A one-character discrepancy
also occurs in successful runs, so it cannot by itself justify suppressing
a rewrite. Capture a failing trace and compare the deletion endpoint
used by the client before changing forward typing or introducing a wait.

### Environment comparison on Firefox 162

Two private Wayland runs inside the development sandbox passed 11/23 each.
Both failed as early as the first `ca1`. The page recorded `c` at 1 and
`ca` at 2. Fcitx still reported a valid cursor of 0 for the tone key,
with a predicted cursor of 2. UniKey requested removal of two characters
and insertion of `cá`. The next page input was `cacá` at 4, with no
intervening deletion event.

The same traced command outside the sandbox passed 23/23. At the first
tone key the reported and predicted cursors were both 2. The request
removed one character and inserted `á`, and the page showed `ca → c → cá`.
In the long passage the second `tie` still had cursor 31 vs predicted 32
and the page showed `tie → ti → tiê` as intended. The runs differed in
device access and other environment details. They do not isolate a cause.
Keep the persistent stale cursor separate from the intermittent misplaced
deletion described above.

### Paired Wayland and editor traces

With client protocol tracing, the persistent zero case repeatedly sent
empty surrounding text after the first letters. A requested surface frame
callback remained outstanding during typing. The comparison run outside
the sandbox received callbacks and reported the typed text. Disabling
Wayland vsync in the disposable Firefox profile avoided the persistent
zero in one sandbox run. That run passed 22/23 and captured a different
failure in the long passage.

The second `tie → ti → tiê` succeeded with cursor 31 and prediction 32.
On the next tone change Fcitx reported 32 against prediction 34. The addon
asked to remove three characters and insert `ếng`. Firefox received
`delete_surrounding_text(4, 0)` in UTF-8 bytes, reported text ending in
`tiê` at byte 39, then received an empty commit and `ếng`. The page showed
`tiêng → tg → tếngg`. Subsequent typing continued before the stranded `g`.

The [simulated client](../test/testediting.cpp) reproduces this result
by ending the three-character deletion after `n`. Ending it after `g`
succeeds. The trace does not identify which component chose the endpoint.
The guard below removes the addon's reliance on a lagging endpoint.
The separate ordinary preedit regression involves no deletion request
and is covered by surrounding text case 43.

### Checking the source before a Firefox Wayland rewrite

In the isolated contenteditable lab a grave tone failure occurred with
`chao` at predicted offset 4 and a report at 2. Release-time refreshes
alone reduced lag but still allowed that misplaced deletion. On ordinary
Firefox Wayland fields, the host now holds a printable-key rewrite when
the reported word and offset do not confirm the source. It requests fresh
feedback without first deleting anything. Printable keys and Backspaces
can wait together. A matching observation allows a single combined edit.
If the same field remains active but the source cannot be confirmed, a
tone key can remain literal and Shift+Shift can leave the text unchanged.
Focus loss, reset or a selection cancels pending work. URL completion
uses its own path. See the [delivery rules](adr/0003-composition-and-client-editing.md#delayed-feedback).

The guard can trade a missed tone for avoiding a misplaced deletion.
It cannot ensure the application still has the observed state when applying
the edit. A late report after clearing a long field can also leave an old
offset. The cursor classifier can re-anchor to a shorter document when it
ends in the complete active word. Test this with a long passage immediately
followed by a shorter one in the same input.

When the client handles Backspace itself, the addon checks for the
deletion before sending subsequent printable keys. A missing report
expires the old word. An identical word at an identical caret in a
different field cannot be distinguished by the word and caret alone.
