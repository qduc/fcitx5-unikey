# Standalone VNI composer

`viet::VniComposer` implements the shared `viet::Composer` interface. Create
one per editor. It accepts normalized ASCII keystrokes, emits NFC Vietnamese
letters, and exposes `strokeFor(codepoint)` for replaying existing NFC
Vietnamese text. The composer depends on the shared editor and the C++ standard
library. The host supplies cursor and selection snapshots, chooses preedit or
immediate mode, and maps its restore shortcut to `EventType::Restore`.

| Key | Effect |
| --- | --- |
| 1, 2, 3, 4, 5 | Apply sắc, huyền, hỏi, ngã, or nặng |
| 0 | Remove the tone |
| 6 | Apply a circumflex to a, e, or o |
| 7 | Apply a horn to o or u |
| 8 | Apply a breve to a |
| 9 | Change initial d to đ |

Marks preserve case. A repeated modifier removes its mark and appends the
literal digit. A digit with no applicable target stays literal. Punctuation
ends the current word. Restore uses the original spelling of a rebuilt word
plus any physical keys typed since rebuilding.

Tone placement recognizes the `qu` and `gi` onsets and common Vietnamese
codas. It uses traditional placement for open `oa`, `oe`, and `uy`; for
example, it writes `hòa` and `hoàng`. A horn modifier supports both `thuở`
and the paired horns in `trường` and `dưới`. The composer uses syllable
structure heuristics. It has no dictionary, spell correction, configuration
for alternate tone placement, macros, custom keymaps, or legacy Vietnamese
character sets. Rebuilding decomposed Vietnamese text requires NFC
normalization in the host.

Build and exercise the engine without Fcitx or UniKey:

```sh
cmake -S vni -B build-vni
cmake --build build-vni
ctest --test-dir build-vni --output-on-failure
```

The headless tests exercise the composition and editing outcomes covered by
the input lab, including boundaries, punctuation, retoning, selection and
raw-keystroke restoration. The live input lab also exercises cursor movement,
IME switching, frontend capabilities and keyboard shortcuts in applications.
