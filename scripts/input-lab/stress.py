"""Exercise the test IM with overlapping edits and in-page interruptions."""
import json
import subprocess as sp
import time

from apps import KEYS, wait_for
from samples import PROBE, snapshot

SEED = "vi 🙂, abc"
INSERT = "ếabc"
# Each triple removes 1, 2 or 3 characters, then inserts the same suffix.
STRATEGIES = {
    "native": "ghi",
    "backspace": "jkl",
    "timer-5": "mno",
    "timer-50": "pqr",
}


def scenarios(app):
    for name, triple in STRATEGIES.items():
        for pause in (0, 75):
            yield name, triple * 3 + "t", pause, None
    # 'a' bypasses the FIFO. 't' queues the same character behind the edit.
    yield "unserialized", "pa", 0, None
    yield "serialized", "pt", 0, None
    if app == "electron":
        yield "timer-50", "p", 0, "click"
    for change in ("move", "select", "focus"):
        yield "timer-5", "m", 0, change
        yield "timer-50", "p", 0, change


def units(text):
    return len(text.encode("utf-16-le")) // 2


def expected_edits(keys):
    text = SEED
    for key in keys:
        if key in "at":
            text += "â"
        else:
            width = next(group.index(key) + 1 for group in STRATEGIES.values() if key in group)
            text = text[:-width] + INSERT
        yield text


def measure(kb, server, proc, module, field, keys, pause, interrupt):
    trial = server.trial["id"] + 1 if server.trial else 1
    server.trial = dict(id=trial, field=field, text=SEED, interrupt=interrupt)

    def history():
        if proc.poll() is not None:
            raise RuntimeError("editor exited")
        report = server.report
        return report["states"] if report.get("trial") == trial else []

    wait_for(lambda: history() and history()[-1]["active"], "editor focus")
    sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
    kb.press(105)
    kb.press(106)

    def ready():
        states = history()
        final = states[-1]
        return (any(s["cursor"] == units(SEED) - 1 for s in states)
                and final["text"] == SEED and final["cursor"] == units(SEED)
                and not final["selection"] and final["active"])

    wait_for(ready, "caret navigation", 3)
    sp.run(["fcitx5-remote", "-s", "inputprobe"], check=True, timeout=2)
    PROBE.write_text("")
    for index, key in enumerate(keys):
        if index:
            time.sleep(pause / 1000)
        kb.press(KEYS[key])
    # Budget for the whole FIFO, even if every key arrived at once.
    time.sleep(0.25 + 0.05 * sum(k in "pqr" for k in keys))
    if not interrupt:
        kb.press(KEYS["z"])
    time.sleep(0.15)
    previous = server.report
    wait_for(lambda: server.report is not previous, "fresh report", 2)
    states = history()
    samples = [snapshot(line) for line in PROBE.read_text().splitlines()]
    final = states[-1]
    row = dict(samples=samples, editor=states, runtime=server.report["runtime"])
    frontend = "dbus" if module == "fcitx" else module
    pressed = "".join(s["key"] for s in samples if s["key"] != "!")
    if (pressed != keys + ("" if interrupt else "z")
            or any(not s["focused"] or s["frontend"] != frontend for s in samples)
            or len({s["context"] for s in samples}) != 1):
        return dict(row, status="error", reason="check probe keys, context and frontend")

    if interrupt:
        # A late insertion must never target the new caret, selection or field.
        actions = [s for s in states if s["event"] == "interrupt"]
        if not actions or actions[0]["text"] != SEED[:-1]:
            return dict(row, status="error", reason="interruption missed deletion")
        if interrupt == "click" and actions[0]["cursor"] != 0:
            return dict(row, status="error", reason="click did not reach start of field")
        expected = SEED[:-1]
        ok = (final["text"] == expected and final["other"] == "safe"
              and not any(s["event"] == "other-input" for s in states))
        if interrupt == "focus":
            ok &= final["otherActive"]
        else:
            ok &= final["active"] and final["cursor"] == (2 if interrupt == "select" else 0)
            ok &= final["selection"] == ([0, 2] if interrupt == "select" else [])
    else:
        edits = list(expected_edits(keys))
        expected = edits[-1]
        # Check every insertion so a subsequent replacement cannot hide a bad edit.
        inserted = [s["text"] for s in states if s["event"] == "input"
                    and (s.get("inputType") or "").startswith("insert")]
        row.update(expected_edits=edits, insertions=inserted)
        ok = (inserted == edits and final["text"] == expected and final["active"]
              and final["cursor"] == units(expected) and not final["selection"])
    return dict(row, expected=expected, status="pass" if ok else "mismatch")


def run(kb, server, proc, app, module, field, out):
    failed = False
    for strategy, keys, pause, interrupt in scenarios(app):
        try:
            row = measure(kb, server, proc, module, field, keys, pause, interrupt)
        except (RuntimeError, OSError, ValueError, sp.SubprocessError) as error:
            row = dict(status="error", reason=str(error))
        row.update(app=app, module=module, field=field, strategy=strategy,
                   keys=keys, pause_ms=pause, interrupt=interrupt)
        print(json.dumps(row, ensure_ascii=False), file=out, flush=True)
        print(app, module, field, strategy, pause, interrupt, row["status"], row.get("reason", ""))
        failed |= row["status"] != "pass"
    return failed
