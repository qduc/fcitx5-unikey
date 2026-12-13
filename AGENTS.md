## Project overview

fcitx5-unikey provides a Vietnamese input method for Fcitx5 and an optional
native IBus engine. Start with the [architecture guide](docs/architecture.md)
for diagrams, ownership and the path of a keystroke through the editor.

## Keep documentation current

After a meaningful refactor, **update affected documentation in the same change**
before marking the work complete. This includes changes to component boundaries,
state ownership, event flow, public behavior, configuration, builds or tests.

- Check the [architecture guide](docs/architecture.md), [README](README.md),
  this file and relevant component guides. Search for old names and paths.
- Correct diagrams, examples and commands that changed. Keep the architecture
  guide as the shared reference and link to it instead of duplicating details.
- Preserve historical decision records and test results. If a decision has
  changed, add a dated note linking to the current guidance or a newer ADR.
- Verify affected links, commands and claims against the implementation and tests.
  If no documentation needed changes after a meaningful refactor, briefly explain
  why in the handoff.

## Writing for users

Write the [main README](README.md) and getting-started guides in Vietnamese
in a direct, conversational tone. Avoid sales pitches and assumptions about
the reader’s technical ability. Give exact menu labels, an example
they can type, the expected result and a way to undo changes. Distinguish
the distribution package from this fork. Keep engineering details in the
[English overview](README.en.md) and [build guide](docs/building.md).

## Working on the engine

- Keep platform I/O, focus and timers in the Fcitx5 or IBus host. Keep portable
  editing decisions in [core/](core/README.md).
- Leave the upstream `unikey/` library untouched. Use the
  [UniKey adapter](src/composition.cpp) for integration changes and
  [standalone VNI](vni/README.md) for the independent composer.
- For surrounding-text changes, read [ADR 0003](docs/adr/0003-composition-and-client-editing.md)
  and [known limitations](KNOWN_ISSUES.md). Check both preedit and Immediate Commit.
  A requested edit alone does not confirm what the application inserted or deleted.

## Build and test

### Local Fedora workstation

Build and test natively on this workstation. Avoid local Docker commands,
including read-only checks such as `docker ps`. Running Docker from Codex
has repeatedly triggered SELinux desktop alerts, even with escalated execution.
Do not weaken SELinux policy or suppress alerts to work around this.

Use CI for builds and tests that require another distribution. For Fedora, Arch
and Ubuntu, see the [UniKey (qduc) workflow](.github/workflows/qduc.yml) and
[package checks](packaging/README.md#verification). If CI is unavailable,
run the applicable native checks and report which distribution-specific checks
remain unverified.

### Build commands

From the repository root, with the [build dependencies](docs/building.md#dependencies) installed, run

```bash
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

See [build options](docs/building.md#build-options) for Qt, tests, coverage and IBus.
Rebuild after source changes. For a focused surrounding-text check, run

```bash
cmake --build build --target testsurroundingtext
./build/bin/testsurroundingtext --list-cases
./build/bin/testsurroundingtext --case 21
```

From the repository root, `scripts/test.sh` runs the existing build with a brief
summary. Use `scripts/test.sh -v` for failure output and `build/.test-logs/` for
logs. For a two-pass run with per-test logs in `build/.ctest-2pass/`, use
`bash scripts/ctest_2pass.sh --build-dir build -- -j1`.

### Choosing tests

- For shared logic, use [editor and planning tests](core/CMakeLists.txt),
  [composer tests](test/testcomposer.cpp) and [VNI tests](vni/testvni.cpp).
- For Fcitx5, see [registered tests](test/CMakeLists.txt) for key handling,
  surrounding text, Firefox and delayed delivery. For native IBus, use the
  [IBus guide](ibus/README.md).
- For application behavior, follow the [compatibility criteria](docs/compatibility.md)
  and use the [input lab](scripts/input-lab/README.md) or
  [browser checks](scripts/browser/README.md). Keep measured results separate
  from assumptions about other clients.
