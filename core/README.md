# Portable Vietnamese editing core

`viet-editing` is a C++20 static library. Build and test it from the repository
root with a C++ compiler and CMake. The standalone configuration skips the
desktop framework, UniKey, Qt, translations and input method registration.

```sh
cmake -S core -B build/core-only
cmake --build build/core-only --parallel
ctest --test-dir build/core-only --output-on-failure
```

## Host contract

Create one [Editor](editor.h) per input context. Give it a dedicated
`Composer` that outlives it. The editor owns composition text and replay
history. It performs no platform I/O.

1. Normalize a key press to a printable ASCII code, Backspace, raw
   restoration or a flush before navigation. Send Reset when abandoning
   a context. Hosts decide whether to commit existing preedit before reset.
2. Supply a snapshot and policy for each event. Positions count Unicode
   code points. Convert UTF-8 bytes or UTF-16 units at the host boundary.
   The snapshot borrows text during the call. The editor never retains it.
3. Call `handle`. Apply the returned edits in order in the same context.
   If awaiting confirmation, hold the deletion and resolve it before
   sending later input. After exact confirmation, `finishRewrite` can replay
   buffered printable ASCII and Backspace (`\b`) against a private copy of
   the source word. It returns one replacement limited to that word.
   On Firefox Wayland, Fcitx5 holds up to 512 keys. It requests fresh text
   immediately and retries at 45 ms intervals. A single key gets three
   retries, a burst up to six. The deadline runs from the first held key.
   If Firefox keeps reporting the source of a same-length edit,
   `canAppendLiteral` permits the typed modifier
   or the missing suffix of a raw restoration from `takeRawWord` to
   appear briefly. This advances the caret. The host waits for the new
   spelling, the appended text and their exact offset before replacing
   anything. A timeout never authorizes a rewrite. If the caret stays
   inside the source word, only keystrokes entered after that move
   can be delivered at the new position. Reset, focus loss or a
   conflicting document discards pending state.
   Commit removes the given number of code points
   before the caret and inserts the supplied UTF-8. DismissCompletion
   first dismisses a verified completion. Decline leaves the document alone.
4. When requested, publish `preedit()`, including an empty string to clear
   the panel. Pass unconsumed keys to the application. Supply fresh observations
   on subsequent events. An edit request gives no guarantee of delivery.

Hosts that support deletion can use `ClientFeedback` to detect clients
that only append. Call `sent` before delivering a confirmed replacement
while the source snapshot is still valid. Call `observe` on the next key
press before choosing the mode. If it detects a duplicate, drop committed
history and use preedit until the context resets.

[The in-memory host](../test/editor-host.h) demonstrates a caret at the
end of a document. [The Fcitx5 host](../src/unikey-state.cpp) also handles
keypad normalization, shortcuts, caret prediction, focus, client feedback,
timers and the actual input panel. It uses [the shared planner](edit-plan.cpp)
to classify cursor changes. A new host must implement its own protocol,
coordinate conversions, lifecycle and feedback handling.

## Composer contract

Implement `reset` and `apply`. Each application updates the supplied visible
word in place. Replaying a sequence after reset must reproduce the same
text. A composer may opt into literal strokes, word boundaries, restoration
and flushing. Rebuilt tokens belong to their originating composer. Finish
pending preedit before calling `setComposer`. It resets the incoming
composer and discards the previous replay and recovery state. Rebuild
seeds a preedit from existing text. Adopt the rebuilt word only when it
is already committed in the host.

[The symbol composer](../test/testeditor.cpp) exercises these boundaries
with an astral Unicode character. [The UniKey adapter](../src/composition.cpp)
uses the existing upstream context. The full build's
[testcomposer](../test/testcomposer.cpp) runs VNI and Telex without a desktop
or input method daemon. The upstream wrapper still links Fcitx5Utils.

The Fcitx5 addon defaults to UniKey. Select VNI and Unicode with
`StandaloneVNI=True` to use [the independent composer](../vni/README.md).
The addon finishes visible preedit before changing engines on the next
key event. Framework settings and Vietnamese word recovery still have
integration code in `src/`. The optional [native IBus host](../ibus/README.md)
exposes separate preedit and opt-in immediate engine IDs. Both binaries link UniKey
and Fcitx5Utils. The standalone editor and VNI library need neither.

See [ADR 0003](../docs/adr/0003-composition-and-client-editing.md)
and [the compatibility lab](../scripts/input-lab/README.md).
