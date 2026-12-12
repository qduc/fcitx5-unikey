# Native IBus host

Build the optional host with the regular project dependencies and the
`ibus-1.0` development package.

```sh
cmake -S . -B build-ibus -DENABLE_IBUS=ON -DENABLE_QT=OFF
cmake --build build-ibus --parallel
ctest --test-dir build-ibus -R '^testibus$' --output-on-failure
```

The test needs `ibus-daemon` and `dbus-run-session`. It starts a private
session bus and daemon, loads the build-tree component, and drives IBus
input contexts through D-Bus. It does not need a graphical session or
modify the active input method.

With `ENABLE_IBUS=ON`, the normal install includes the
`ibus-engine-fcitx5-unikey` executable under `CMAKE_INSTALL_LIBEXECDIR` and
its XML under `CMAKE_INSTALL_DATADIR/ibus/component`. Configure
`CMAKE_INSTALL_PREFIX` for a prefix scanned by the intended IBus daemon.
The component XML records the executable's configured absolute path.
Once IBus reloads its components, add **UniKey (Telex)**, **UniKey (VNI)** or **Standalone VNI**
from the Vietnamese input sources. Their engine IDs are
`fcitx5-unikey-telex`, `fcitx5-unikey-vni` and `viet-vni`.

These three engines use preedit. Navigation and shortcuts finish
composition before passing through. Escape, focus loss and reset clear
pending preedit. Tap Shift twice to restore the typed keys, or use
Shift+Space to commit the raw spelling with a space. The host commits UTF-8.

**UniKey (Telex, Immediate Commit)**, **UniKey (VNI, Immediate Commit)** and
**Standalone VNI (Immediate Commit)** are the opt-in variants. Their IDs are
`fcitx5-unikey-telex-immediate`, `fcitx5-unikey-vni-immediate` and
`viet-vni-immediate`. Use them with clients that implement both surrounding
text and surrounding deletion. They can retone a word before the caret,
including existing text, and restore the typed spelling during an active
composition. The Telex engine needs an existing Vietnamese letter to retone
a word outside active composition and skips this re-edit in URL and email
fields. The engine needs client-reported text for the current focus
before enabling immediate commits. It waits for an updated caret report
after navigation. A plain Left or Right step can return to an earlier edit
position when the client confirms the same text and the expected caret.
A word that starts in preedit finishes in preedit. With an identifiable
GTK Firefox client, the immediate engines start new words in preedit and
use confirmed surrounding text for re-editing. This keeps the original
strokes through Firefox's input context resets. Standalone punctuation and
spaces use the same composition path. A delayed report of an earlier word
cannot turn a new word's first Telex letter or VNI digit into a tone
change across that boundary.

Input that overtakes an immediate edit waits briefly for the client's
response. Several keys in the same word can then be applied as a single
replacement. Each acknowledged edit gives the next edit its own response
interval. Extra input alone does not extend that interval.
The engine accepts the intermediate report between a deletion and an
insertion. Changing the document, selection or caret cancels queued input
so a later shortcut cannot flush it into another field. Missing, invalid or
inconsistent feedback can switch the field to preedit for the current
focus. Private fields avoid surrounding edits.
Fields that report the terminal input purpose use preedit.
Hidden, password and PIN fields receive the original keys.
With IBus 1.5.27 or later, the engine uses the client ID to interpret Qt IBus
offsets as UTF-16. IBus without a client ID uses preedit when an offset
could identify different characters under the two conventions.

IBus sends the deletion and insertion separately. A client that advertises
surrounding text and then ignores a deletion can leave the insertion beside
the original text. The engine stops rewriting when it detects this result.
Use a preedit engine for clients with unreliable deletion. See the
[compatibility matrix](../docs/compatibility.md) for tested application and
field combinations.

The native host uses its own configuration and does not expose Fcitx
settings, macros or custom layouts. Lab runs can set `UNIKEY_IBUS_TRACE=1`
and `UNIKEY_IBUS_LOG` to the absolute path of a private daemon log. The
trace records capability and mode changes without field text or key values.
