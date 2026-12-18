# How a keystroke becomes Vietnamese text

The host communicates with the application. The editor decides what text to
change. The composer turns keystrokes into Vietnamese spelling. Each input
context has its own editor and composer, so two fields can have independent
composition histories.

## Components and ownership

The arrows show runtime calls. Both hosts select a composer and supply it
to the editor through the same interface.

```mermaid
flowchart TD
    F["Fcitx5 · UnikeyEngine"] -->|Routes events| S["UnikeyState"]
    I["IBus · optional"] --> B["Native IBus engine"]
    S --> E
    B --> E
    subgraph Core["core/ · viet-editing"]
        E["viet::Editor"] --> H["EditSession · word history"]
        E --> P["Edit planning"]
        E --> C["viet::Composer interface"]
    end
    C -->|UniKey| U["UnikeyComposer · src/composition.cpp"]
    C -->|Standalone VNI| V["VniComposer · vni/"]
    U --> L["UnikeyInputContext · upstream unikey/"]
```

| Where to look | Responsibility |
| --- | --- |
| [UnikeyEngine](../src/unikey-im.cpp) | Fcitx5 configuration, actions and routing to the current input context |
| [UnikeyState](../src/unikey-state.cpp) | Host shortcuts, focus, timers, input panel and application edits. [Navigation](../src/unikey-navigation.cpp) and [surrounding text](../src/unikey-surrounding-text.cpp) implement parts of the same class |
| [IBus engine](../ibus/engine.cpp) | Native IBus events, snapshots and edit delivery for the [registered engines](../ibus/README.md) |
| [Editor](../core/editor.h) | Preedit text, replay, restoration and [session history](../core/edit-session.h) |
| [Edit planning](../core/edit-plan.cpp) and [client policy](../core/client-policy.cpp) | Classify caret and selection state, calculate changes and describe client-specific behavior without platform I/O |
| [UniKey adapter](../src/composition.h) and [standalone VNI](../vni/README.md) | Implement the same stroke and replay contract using different Vietnamese conversion algorithms |

Fcitx5 defaults to UniKey. It selects standalone VNI only when VNI, UTF-8
and `StandaloneVNI` are all selected in the [configuration](../src/unikey-config.h).
Before switching composers, the host finishes visible preedit and clears
history because only the originating composer can interpret its replay tokens.
IBus selects the composer by engine ID.

## One key, two delivery modes

Suppose the user has typed `a` in VNI and presses `1`. The composer produces
`á`. What the host must do next depends on whether the application already
owns the `a`.

```mermaid
sequenceDiagram
    participant App as Application
    participant Host as Fcitx5 or IBus host
    participant Editor as viet::Editor
    participant Composer as Selected composer
    App->>Host: Press 1
    Host->>Editor: handle(event, context)
    Editor->>Composer: Apply tone to a
    Composer-->>Editor: á
    Editor-->>Host: Ordered edits and preedit refresh flag
    alt Preedit
        Host->>App: Show á as composing text
    else Immediate Commit with confirmed source
        Host->>App: Delete a and commit á
    else Source confirmation required
        Host->>App: Request fresh text and caret
        App-->>Host: Updated snapshot
        opt Source and position confirmed
            Host->>Editor: finishRewrite with any buffered keys
            Editor-->>Host: Bounded replacement
            Host->>App: Apply replacement
        end
    end
```

The host supplies a normalized event, a borrowed snapshot and the applicable
policy. The [editor contract](../core/README.md) measures positions in Unicode
code points. Hosts convert platform offsets and apply the returned edits in
order. A request to delete text does not establish that the client deleted it.

With spell checking and automatic restoration enabled, UniKey evaluates the
word when Space arrives (VNI `e2e` displays `èe` until then). In Immediate
Commit, the editor sends the restored spelling and space as one replacement
only if the snapshot confirms the word and caret. Otherwise it inserts just
the space. Preedit finalizes the spelling before committing it.

For clients with delayed feedback, the host may hold a rewrite while it
checks the source word and caret. A timeout alone never authorizes deletion.
Focus changes, selections and unexpected caret moves can invalidate the
pending edit. See [ADR 0003](adr/0003-composition-and-client-editing.md#delayed-feedback)
for recovery rules and [known limitations](../KNOWN_ISSUES.md) for cases
where client feedback is insufficient.

## Build boundaries

Unlike the runtime diagram, these arrows mean “links against”. The editor
calls a composer through an interface defined in the portable core. This
lets the core build independently of either implementation.

```mermaid
flowchart TD
    F["unikey · Fcitx5 addon"] --> U["unikey-composition"]
    F --> V["viet-vni"]
    I["ibus-engine-fcitx5-unikey · optional"] --> U
    I --> V
    U --> L["unikey-lib"]
    U --> E["viet-editing"]
    V --> E
```

The [Fcitx5 addon](../src/CMakeLists.txt) and [IBus executable](../ibus/CMakeLists.txt)
both link the composition libraries. The [top-level build](../CMakeLists.txt)
also provides optional Qt [macro](../macro-editor/) and [keymap](../keymap-editor/)
editors. These tools run separately from key handling.

The default [per-account installation](building.md#try-it-for-one-account)
overrides the distribution's `unikey` addon with a local library and descriptor.
It reuses the installed input method registration and editors. An explicit
`/usr` prefix installs the complete system layout instead.

For a change to editing rules, start with the [standalone core tests](../core/README.md).
For delivery problems, compare the [host tests](../test/CMakeLists.txt) with
[observed client behavior](compatibility-results.md).

## UniKey (qduc) distribution

Each [UniKey (qduc) package](../packaging/README.md) builds the Fcitx5 integration under
the [unikey-qduc identity](../src/unikey-identity.h). The engine shares the same
editing code but has separate Fcitx registration, actions, context properties,
settings and data files. It can load alongside the distribution's `unikey`.

The [setup window](../setup/main.cpp) uses the [Fcitx controller](../setup/controller.cpp)
over the session bus. It sets the fork’s input method and Unicode output, adds
the fork to the current group, then selects it for a real Qt text field. Removing
the fork preserves the other entries. When Fcitx is absent, [setup guidance](../setup/guidance.cpp) checks the
desktop and session first, then the distribution and available programs.
KDE and GNOME on Wayland take precedence over distribution-specific X11 tools.
Only an explicit button click launches a settings tool or opens a guide.
The assistant never writes the Fcitx profile directly.
