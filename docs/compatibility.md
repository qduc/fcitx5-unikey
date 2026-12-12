# Universal Vietnamese input on Linux

**Goal** — Type Vietnamese reliably in every Linux application that accepts
text, with the Windows UniKey editing experience as the target. Keep the
host and composer independently replaceable. Preserve standard preedit for
users who choose it.

## How to measure support

Track each combination of application, field type, display protocol,
input frontend, host and composer separately. Record versions, test
commands and reports. Classify each tested path by its weakest result.

| Status | Evidence |
| --- | --- |
| Full | Correct composition, immediate visibility, navigation and editing of committed words all pass in ordinary fields. |
| Preedit only | Composition and commit pass safely. Immediate visibility or committed-word editing remains unavailable. |
| Failing | Any wrong output, lost or duplicated character, unexpected deletion, or edit in the wrong field. |
| Unverified | Missing coverage, an inconclusive run or a test harness failure. |

For password and sensitive fields, respect the client's restrictions and
avoid surrounding-text rewrites. Test these separately with synthetic
data. Never count a skipped check as a pass.

## Acceptance checks

- Verify the visible text, caret, selection and composition state after
  each operation. Include both VNI composers and UniKey Telex where
  supported. Exercise both Fcitx5 and native IBus.
- Check `ca1 → cá`, `ca12 → cà`, `a61 → ấ`, raw restoration, Backspace,
  punctuation, continuous typing and browser autocomplete.
- After Left and Right, retone `cá` to `cà`. Retone existing `má` to `mà`.
  Replace a selected word with the literal key. Preserve unrelated text
  across focus changes, same-position field replacements and IM switches.
- Repeat under fast typing and delayed, reordered or missing feedback.
  A first duplicate before fallback is a failure. Keep a regression case
  for each defect, including intermittent failures.

## Coverage order

1. Extend the [isolated lab](../scripts/input-lab/README.md) from operation
   probes to real composition in GTK3 and GTK4 entries and multiline views.
2. Add Qt5 and Qt6 equivalents. Exercise native Wayland, XWayland and
   native X11 separately wherever supported.
3. Expand real application coverage across browsers, Electron, terminals,
   office suites, code editors, custom editors and sandboxed applications.
4. Close gaps by shared capability or protocol behavior where possible.
   Keep application exceptions narrow and document the evidence for each.
   Rerun earlier paths after every fix.

The [current results](../resume.md#verification-on-2026-12-12) cover a
subset of these paths. Report the tested scope and remaining gaps even
when every applicable check passes. A finite matrix cannot establish
compatibility with every Linux application.
