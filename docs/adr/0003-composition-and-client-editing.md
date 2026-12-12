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

### Selections and field changes

Some GTK widgets report a collapsed caret for a keyboard selection.
Ctrl+A and Shift+navigation therefore set a selection hint. A normal
replacement starts in preedit so the first commit can replace the
selection as a unit. A lone VNI tone key replaces it literally. The
Telex letters `s`, `r` and `x` can also start a new word. Hold off on
direct editing until the client reports the replacement at the new
caret. For GTK4 through the Fcitx IBus bridge, show this composition
in the Fcitx panel because starting widget preedit can clear the selection
and reset the IM.

Firefox on native Wayland can label its address bar as ordinary text.
Ctrl+L identifies a possible address entry for one word, through an
optional Ctrl+A and one immediate focus transition within 100 ms.
With no reported selection, allow direct delivery so the browser can
complete the prefix. Ignore the changing completion suffix for that
word. Still verify the source spelling and caret before a rewrite.
See the [address bar trials](../../scripts/browser/README.md).

On [Ozone Wayland](../../scripts/input-lab/electron-fixes/README.md#switching-fields-while-composing-on-wayland)
a reset during live preedit can temporarily suppress an insertion
while accepting the deletion. Wait for the end of the client's 100 ms
interval before processing new text. Hold complete keys so an edit
cannot be split across that interval. A navigation key flushes a
literal prefix first, with Backspace applied locally. Never carry
input through another reset or into a protected field.

### Delayed feedback

For ordinary Firefox Wayland fields, hold the entire rewrite until
the reported word ends at the expected caret with no selection. Request
fresh text on release and at 45 ms intervals. Buffer up to 512 printable
keys or Backspaces. The first key sets a deadline of 180 ms, extended
to 315 ms for a burst. Extra keys cannot restart the timer.
Replay them against a private copy of the
confirmed source. A Backspace that removes a buffered space restores the
preceding word's strokes. Stop at the start of the source, even if the
user kept pressing Backspace. Send the combined change as one edit.

Firefox can report `ca` even after the DOM displays `cá`. Track the
verified source of the last replacement across intervening short reports.
Require an exact match at the predicted caret to use it. For raw undo,
the same suffix edit must yield `ca1` from
either spelling and preserve the entire reported spelling in the result.
A consecutive VNI digit or Telex tone key can replace the divergent suffix with
a new spelling of equal character count, such as `a → â → ấ`. Require
the result to retain the prefix shared by both possible spellings.
When a synchronized edit identifies the text on either side of the
active word, keep both sides as a check against replacement widgets.
Treat ordinary and nonbreaking spaces as equivalent in that surrounding
context. The source spelling must still match exactly. A batched edit
can start a second word before Firefox has reported the first change.
Keep the new word boundary if the batched edit ends at a delimiter.
For example, stale `cáf` and corrected `cà ` occupy the same three
positions. The next `a` belongs to the corrected prefix in both cases.
Check the surrounding context of the previous spelling too. A conflicting
document cancels the rewrite even if a matching report arrives later.

The text of the whole word can arrive before its caret. When the caret
is inside that word, wait for confirmation and record which keys came
after the apparent move. If the caret stays there, discard the original
rewrite. Only those later keys can be delivered at that position, including
the user's own Backspace. A timer can never authorize a deletion.
Selection, focus loss and context reset cancel the pending edit.
Navigation retires old snapshots until the frontend supplies new text.

In ordinary fields on Wayland, Fcitx D-Bus and the Fcitx IBus bridge,
the next keystroke can arrive before the application reports a commit.
Append only the new suffix when extending a word. For example, extending
`xi` to `xin` requires only inserting `n`. Verify the source before an
edit that needs deletion. Application-specific rules still apply. Only
Firefox uses empty commits to refresh the report. For GTK Firefox and
native Wayland Electron, compose new words in preedit and retone confirmed
committed text. Retain this preedit if GTK briefly withdraws surrounding
text.

A direct D-Bus client can first report `c` at offset 1 after the
engine has already sent `ca` and received a tone key. Treat that proper
prefix as a tentative position. It must grow to the complete source at
its end before the addon can delete text. A shorter report, a moved
caret or an incompatible document cancels the pending edit. Without a
starting caret or a prefix, a single late echo cannot authorize deletion.
Preserve printable keys literally if the wait expires in the same field.

Firefox on Wayland can also apply a new commit before a native Backspace
has reached the page. In Immediate Commit mode, leave a plain Space on
the native path when there is no composition. If the original caret or
selection gives us a deletion to track, hold subsequent typing until
the reported text and caret confirm every outstanding Backspace. The
prefix and suffix must still match. Accept separate or coalesced
deletions, and allow the caret and text to arrive in either order.
After 180 ms from the last native Backspace, discard stale editing
state before releasing the keys. Without a usable starting range, use
the shorter 45 ms ordering delay. A different document cancels the
queued input. Waiting never grants permission to delete text.

The [delivery tests](../../test/testdelivery.cpp) drive real Fcitx key
events against a document whose caret and reported text can advance
independently. This covers stale widget data, reordered reports, keyboard
and pointer navigation, keypad input and delayed editing before a suffix.

### Native IBus

The [IBus host](../../ibus/README.md) serializes immediate replacements
against confirmed surrounding text. It can combine queued keystrokes from
one word into a single edit. Acknowledging an edit gives the next edit
its own response interval. Extra keystrokes and stale feedback do not.

The session owns the text and offsets used for this check. Avoid caching
the incoming floating `IBusText` in the base engine. Draining a queued
edit inside the callback can release that cache before IBus finishes
dispatching the signal. The host tests treat GLib criticals as failures.

Backspace cancels a queued plain Space before interrupting a pending tone
change. If the application is handling Backspace itself, the next plain
Space stays on the native key path, even across a GTK reset. A focus or
content-type change clears this routing hint.

GTK Firefox can reset its input context on direct commits. Compose new
words in preedit and use surrounding text for explicit edits to committed
words. Deliver standalone boundaries through preedit too. A report of an
earlier word after punctuation or Space must not turn `x` in `xin` into a
Telex tone change. The same rule applies to queued input and live keys.

### Ignored deletion

For a confirmed replacement, [ClientFeedback](../../core/client-policy.cpp)
records what would appear if the client inserted the new suffix without
deleting anything. On the next press, require both that exact sequence
and the corresponding caret before falling back to preedit. The check
expires after that press. Skip URL completions and selections. Keep the
fallback until context reset, focus loss or input method switch. The first
duplicate can remain visible. Retrying could delete unrelated text.

Run `ctest --test-dir build -R testediting` for isolated decisions and
the full suite for composition and context behavior. Keep native browser
and desktop checks for how applications actually apply those operations.
