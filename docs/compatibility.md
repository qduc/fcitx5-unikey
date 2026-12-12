# Vietnamese input compatibility on Linux

**Goal** — Deliver correct Vietnamese text and preserve the user's existing
text in supported configurations. Aim for Windows UniKey-style immediate
editing when the client can safely apply it. Standard preedit is a valid
outcome. Keep the host and composer independently replaceable.

See the [tested configurations](compatibility-results.md) for measured
results and the [known limitations](../KNOWN_ISSUES.md) for workarounds.

## When an issue is resolved

- **Fix what we control.** This includes composition, ordering, focus,
  selection, privacy and how we handle delayed or missing feedback. If
  a slow caret report makes us drop keys, the lost input is our bug.
- **Use a safe fallback where possible.** If an application cannot replace
  committed text reliably, verify preedit and describe how to select it.
  If no safe mode works, mark that configuration unsupported.
- **Accept demonstrated external limits.** Record the affected versions,
  reproduction, expected and observed behavior, and evidence that the limit
  lies outside the project. A protocol trace or a controlled comparison
  can establish this. Document the impact and any workaround. An upstream
  fix is optional and does not block completion of our work.
- **Keep unexplained failures open.** A timeout or intermittent mismatch
  alone does not establish an external cause.

For example, the [SDL investigation](../scripts/input-lab/wayland-fixes/README.md)
shows how the desktop stack can present a missing surrounding-text report
as a valid empty buffer. Record the stock result separately from the result
with private patches. An accepted limitation changes what work remains,
never the observed test result.

## How to measure support

Track each combination of application, field type, display protocol,
input frontend, host and composer separately. Record versions, test
commands and reports. Classify each tested path by its weakest result.

| Status | Evidence |
| --- | --- |
| Full | Correct composition, immediate visibility, navigation and editing of committed words all pass in ordinary fields. |
| Preedit + retone | New words use preedit. Editing previously committed words passes the navigation and replacement checks. |
| Preedit only | Composition and commit pass safely. Immediate visibility or committed-word editing remains unavailable. |
| Protected checks passed | The password or sensitive field passes its separate privacy checks. |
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
- Where committed-word editing is supported, retone `cá` to `cà` after
  Left and Right. Retone existing `má` to `mà`.
- On all supported paths, check selection replacement and preserve unrelated
  text across focus changes, same-position field replacements and IM switches.
- Repeat under fast typing and delayed, reordered or missing feedback.
  A first duplicate before fallback is a failure. Keep a regression case
  for each defect, including intermittent failures.

Use the [isolated lab](../scripts/input-lab/README.md) to reproduce failures
and check affected paths after a fix. A compatibility issue can close when
the supported behavior passes its checks and any remaining external
limitation meets the evidence requirements above.
