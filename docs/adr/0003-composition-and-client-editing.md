# ADR 0003 — Separate composition, editing and application compatibility

Accepted 2026-12-12 for incremental adoption on the integration branch.

## Decision

Keep the normal Fcitx preedit path usable independently of Immediate Commit.
Put each decision with the component that has the facts needed to make it.

| Component | Owns | Boundary |
| --- | --- | --- |
| Fcitx addon | Key events, focus, configuration, input panel, timers and application I/O | Reads a snapshot and executes an edit while the context is current |
| UniKey and [composition adapter](../../src/composition.cpp) | Vietnamese conversion and applying engine output to a visible word | Live input and Backspace replay use the same output conversion |
| [Editing](../../src/edit-plan.cpp) | Caret classification, selection handling and the change from one visible word to another | Returns a decision without issuing events or consulting UniKey |
| [Client policy](../../src/client-policy.cpp) | Mapping application names to compatibility behavior | Known quirks are explicit. Unknown applications use the generic path |

The editing target uses Fcitx utility functions for UTF-8. It has no link to
Fcitx Core or UniKey. The composition target links to the unmodified upstream
library. Neither target depends on the other.

## Example

When VNI changes `chao` to `chào`, composition supplies the new spelling.
Editing can request removal of two characters and insertion of `ào` on a
client that benefits from partial updates. Fcitx sends the deletion and
commit. A Chromium URL completion requires a different operation to dismiss
the selected suggestion first. A selection alone never authorizes that
operation.

Positions and deletion counts are Unicode code points. Byte offsets only
slice UTF-8 strings. Snapshot text is borrowed and must never be retained
across a client call. A predicted cursor is an estimate, not confirmation
that the application applied an edit.

## Remaining migration

The current UnikeyState still owns stroke history, replay, word recovery
and the predicted cursor. It also schedules the Wayland refresh. Move
session transitions into editing as they gain independent tests. Keep
timer and synthetic key execution in the Fcitx adapter. Give refresh
scheduling its own compatibility setting before enabling delayed reports
for another client.

Start with the [Firefox failure](../ngosen.md). The current planner can
still request a two-character deletion when the latest report ends in
`cha`. A client applying it at position three would remove `ha` instead
of `ao`. A simulated client should distinguish the actual text, last
reported text and intended text and exercise both delivery orders. Verify
that focus changes cancel pending work before introducing deferred edits.

Run `ctest --test-dir build -R testediting` for isolated decisions and
the full suite for composition and context behavior. Keep native browser
and desktop checks for how applications actually apply those operations.
