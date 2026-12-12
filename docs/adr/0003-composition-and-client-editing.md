# ADR 0003 — Separate composition, editing and application compatibility

Accepted 2026-12-12 for incremental adoption on the integration branch.

## Decision

Keep the normal Fcitx preedit path usable independently of Immediate Commit.
Put each decision with the component that has the facts needed to make it.

| Component | Owns | Boundary |
| --- | --- | --- |
| Fcitx addon | Key events, focus, configuration, input panel, timers and application I/O | Reads a snapshot and executes an edit while the context is current |
| UniKey and [composition adapter](../../src/composition.cpp) | Vietnamese conversion and applying engine output to a visible word | Live input and Backspace replay use the same output conversion |
| [Editing](../../core/edit-plan.cpp) | Caret classification, selection handling and the change from one visible word to another | Returns a decision without issuing events or consulting UniKey |
| [Client policy](../../core/client-policy.cpp) | Mapping application names to compatibility behavior | Known quirks are explicit. Unknown applications use the generic path |

The [portable editor](../../core/README.md) owns preedit text, visible
Backspace, replay, word boundaries and restoration. It accepts normalized
events plus a borrowed snapshot and returns ordered edit requests. It
depends only on the C++20 standard library. The composition target
implements its composer interface and links the unmodified UniKey wrapper.
The Fcitx5 addon owns key normalization, context lifetime, surrounding
word collection, cursor prediction and applying the returned edits.
The optional [native IBus host](../../ibus/README.md) handles preedit
and commits through IBus. Both hosts accept UniKey or the independent
[VNI composer](../../vni/README.md). Switching composers ends the old
composition and discards its replay tokens. The standalone editor and
VNI library build without either desktop framework. Binaries that also
offer UniKey retain the wrapper's Fcitx5Utils dependency.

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

## Session lifetime

Each input context owns an [EditSession](../../core/edit-session.h).
It keeps the immediate word, physical and rebuilt strokes, Backspace
snapshots and the fallback word. The editor replays strokes through its composer. A snapshot is usable only if replay produces the exact
requested prefix. The host owns panel rendering, the predicted cursor, reliability
counters and timer.

Resetting the composition buffer between keys preserves the session.
Finishing a word clears its replay history. Shift+Shift replaces an
already committed word directly and finishes that replay history. In
ordinary preedit, the input context owns the composition until commit or
reset. A delayed report for the last word must not discard the next one.

Losing focus, switching input methods or resetting the input context
also discards recovery text, cancels the refresh and clears
the cursor prediction. A new field can have exactly the same caret offset.

## Synchronization

The [simulated client](../../test/testediting.cpp) exercises late, reordered
and missing reports. The same edit can succeed at the live caret and
reproduce the [Firefox failure](../ngosen.md) at the reported caret.
A delayed report alone cannot identify which will happen. Keep the
Wayland empty commit behind its own client setting. The [input lab](../../scripts/input-lab/README.md)
showed that queuing keys and canceling on focus change still allows a
delayed insertion to overwrite a new selection in the same field. Keep
preedit when surrounding text is unavailable.

In ordinary Firefox Wayland fields, Fcitx holds an unconfirmed immediate
rewrite before issuing any deletion. A refresh asks for a fresh snapshot.
Confirmation requires the expected caret, no selection and the expected
word immediately before the caret. A timeout or the next press ends the
wait. Without confirmation, a printable modifier can remain literal and
Shift+Shift can leave the composed word intact. A timer cannot establish
the source text. In particular Firefox has reported `ca` while the page
already displayed `cá`. Keep preedit available for these clients.

Run `ctest --test-dir build -R testediting` for isolated decisions and
the full suite for composition and context behavior. Keep native browser
and desktop checks for how applications actually apply those operations.
