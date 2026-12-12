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
Keep the intermittent failure open. Reproduce with
`PASSAGE_REPEATS=100 scripts/test-browser.sh firefox` and correlate the
page events with the surrounding text, cursor and deletion request at
the tone key. A delayed report ending in `cha` while the field contains
`chao` is a useful case for a simulated client.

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
