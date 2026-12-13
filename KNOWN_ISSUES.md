# Known compatibility limits

Use standard preedit when the application cannot safely edit committed
text. In Fcitx5 leave `ImmediateCommit` and `ModifySurroundingText` off,
or use [PreeditApplications](README.en.md#application-compatibility) to opt
out in a specific program. Native IBus has [separate preedit engines](ibus/README.md).
An application can change behavior between input modules, window systems
and even fields. The [acceptance criteria](docs/compatibility.md) distinguish
these configurations. Check the [results by application and input
path](docs/compatibility-results.md) for the versions and modes tested.

## Missing or stale field information

- [Qt 5 and 6](scripts/input-lab/qt-fixes/README.md) can share a context
  across widgets without reporting the new caret. On the stock direct
  Fcitx path, changing the tone in a replacement text area can leave a
  literal key. Qt through the Fcitx IBus bridge also has incompatible
  surrounding-text messages and offset conventions. Use preedit on the
  affected combinations.
- On [Sway 1.12](scripts/input-lab/wlroots/qt-native/README.md), stock
  Qt 6.12.1 can enable Wayland text input for a new widget and leave the
  activation uncommitted. Switching widgets can fail even with preedit.
  The ordinary immediate tests passed, but neither mode passed the full
  field-switching checks. Use a tested GTK entry for ordinary text.
  Qt 5.15.18 also lacks a common text input protocol with this compositor.
- [GTK 3 and 4 with fcitx5-gtk 5.1.8](scripts/input-lab/gtk-fixes/README.md#re-editing-an-unchanged-word-after-a-gtk-reset)
  can suppress the identical report needed after a reset. An existing
  `má` can become `má2` instead of `mà`. With preedit, type the replacement
  word again.
- [WebKitGTK 2.54.3](scripts/input-lab/webkit-fixes/README.md) omits a
  deletion callback. It can also miss a switch between identically
  configured editables in a single JavaScript task. Even a preedit can
  cross fields in that case. Finish or cancel composition before switching.
  App owners can [coordinate the transition](scripts/input-lab/webkit-fixes/README.md#app-managed-preedit).
- [SDL 3.4.22 on KWin 6.8.4](scripts/input-lab/wayland-fixes/README.md)
  omits surrounding text. The desktop passes on a valid-looking empty
  document. With Immediate Commit, tone keys can remain literal. Use the
  [targeted preedit setting](scripts/input-lab/sdl/README.md#delivery-modes).
- An application that ignores deletion can append a duplicate before its
  next report reveals the problem. Correct the first word manually and
  select preedit for that program. The addon cannot undo an unconfirmed
  edit safely.

## Protected fields

GTK 3 has no private-field hint for the lab to test. GTK 4.24.2 on
Wayland, fcitx5-gtk 5.1.8 and the tested stock Qt IBus plugins can omit
privacy hints. Without a hint, a sensitive field can look like ordinary
text to the input method. A successful password check or preedit fallback
cannot prove that the module kept field contents private. For a field
that must bypass input processing, use a path verified to withhold its
contents. See the [protected-field checks](scripts/input-lab/README.md#passwords-and-sensitive-input).

[Chrome 157 and Electron 43 on KWin](scripts/input-lab/electron-fixes/README.md#lost-keys-during-rapid-password-entry-on-kwin)
can lose a key at very short intervals when the client restarts text input.
The loss also occurs with the addon unloaded. For automation, wait for
focus to settle and pace the input. The addon cannot reconstruct a
missing password character. If Electron drops a previously reported
password hint, the addon keeps input literal until a new hint arrives.
Branded Electron apps can have different program names and behavior.

## Delayed and conflicting reports

A delayed report can describe a shorter spelling, a previous tone, a
moved caret or another field. The [editor](core/editor.cpp) keeps the
strokes for the active word. The [Fcitx integration](src/unikey-surrounding-text.cpp)
rejects truncated and same-length conflicting spellings during a rebuild.
A longer word ending in the known spelling can provide additional context.
Other differences require the client policy and caret evidence.
See [surrounding-text cases 27, 42, 44 and 45](test/testsurroundingtext.cpp)
and [delayed delivery tests](test/testdelivery.cpp).

On asynchronous paths a pending edit waits for its source. A conflicting
document cancels it. With insufficient evidence a modifier may remain
literal or restoration may leave the text unchanged. In Firefox on Wayland,
the address-bar checks cover Ctrl+L. Other ways to focus an unlabelled
URL field may not activate autocomplete. See the
[editing decisions](docs/adr/0003-composition-and-client-editing.md).

With Firefox 162 on KWin Wayland, switching input methods immediately
after a tone key can leave `ca1n` instead of `cán`. Use preedit or wait
for the conversion before Ctrl+Space. The [rapid input results](docs/compatibility-results.md#rapid-input)
also describe an intermittent Telex retone miss with a private IBus
bridge. Its cause is still open.
