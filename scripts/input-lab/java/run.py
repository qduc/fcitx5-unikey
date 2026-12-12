"""Exercise the build-tree Fcitx engine through Java AWT's XIM frontend."""

import argparse
import base64
import json
import os
import select
import subprocess as sp
import time
from contextlib import ExitStack
from pathlib import Path

from apps import KEYS, private_session, send_keys, stop, switch_to_unikey, wait_for
from composition import focused_context
from desktop_cases import HOME, RIGHT, Trial, cases
from x11 import private_x11, xwayland

FIXTURE = Path(__file__).with_name("SwingFixture.java")


def decoded(value):
    return base64.b64decode(value).decode()


def utf16_units(text):
    return len(text.encode("utf-16-le")) // 2


def widget_trials(composer, widget):
    yield from cases(composer, False)
    tone = "f" if composer == "telex" else "2"
    yield Trial("retone-after-emoji", (HOME, *(RIGHT,) * 8, tone, " "),
                expected="giữ 🙂 mà ; cuối", seed="giữ 🙂 má; cuối",
                fallback=f"giữ 🙂 má{tone} ; cuối")
    if widget == "area":
        acute = "cas" if composer == "telex" else "ca1"
        yield Trial("multiline-input", (acute, 28, acute, " "), "cá\ncá ")


class Swing:
    def __init__(self, process):
        self.process = process
        if self.read() != "ready":
            raise RuntimeError("Unexpected Java fixture greeting")

    def read(self):
        if not select.select([self.process.stdout], [], [], 15)[0]:
            raise RuntimeError("Timed out waiting for the Java fixture")
        response = self.process.stdout.readline()
        if not response:
            raise RuntimeError("Java fixture exited; see java.log")
        return response.rstrip("\n")

    def state(self, command="state"):
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()
        response = self.read().split("\t")
        if len(response) != 7 or response[0] != "state":
            raise RuntimeError("Invalid Java fixture response")
        _, focused, text, committed, cursor, anchor, trace = response
        edits = []
        for event in trace.split(",") if trace else []:
            units, value = event.split(":")
            edits.append({"committed_units": int(units), "text": decoded(value)})
        return dict(focused=focused == "true", text=decoded(text), committed=decoded(committed),
                    cursor_utf16=int(cursor), anchor_utf16=int(anchor), events=edits)

    def prepare(self, widget, text, selected):
        value = base64.b64encode(text.encode()).decode()
        cursor = utf16_units(text)
        anchor = 0 if selected else cursor
        self.state(f"prepare\t{widget}\t{value}\t{cursor}\t{anchor}")


def exercise(kb, fixture, widget, trial):
    sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
    fixture.prepare(widget, trial.seed, trial.selected)
    wait_for(lambda: kb.focus() and fixture.state()["focused"], "Swing text component focus")
    switch_to_unikey()
    context = focused_context(kb, "xim")
    send_keys(kb, trial.keys, trial.fast)

    initial = mode = None
    if trial.before_boundary:
        time.sleep(0.25)
        initial = fixture.state()
        if initial["text"] == trial.before_boundary and not initial["committed"]:
            if any(e["text"] == trial.before_boundary and not e["committed_units"]
                   for e in initial["events"]):
                mode = "embedded-preedit"
        elif not initial["text"] and not initial["committed"] and not initial["events"]:
            mode = "deferred-to-boundary"
        kb.press(KEYS[" "])

    time.sleep(0.25)
    final = fixture.state()
    expected = trial.fallback or trial.expected
    end = expected.index(";") if trial.seed and ";" in trial.seed else len(expected)
    caret = utf16_units(expected[:end])
    boundary_verified = not trial.before_boundary or (
        mode is not None and any(
            event["committed_units"] >= utf16_units(trial.before_boundary)
            and event["text"].startswith(trial.before_boundary)
            for event in final["events"]
        )
    )
    passed = (
        final["text"] == final["committed"] == expected and
        final["cursor_utf16"] == final["anchor_utf16"] == caret and
        boundary_verified and final["focused"] and
        context["program"] == "java" and not context["surrounding"]
    )
    return dict(widget=widget, trial=trial.name, passed=passed,
                expected=expected, expected_caret_utf16=caret, context=context,
                mode=mode, boundary_verified=boundary_verified,
                before_boundary=initial, final=final)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path)
    parser.add_argument("--display", choices=("x11", "xwayland"), default="x11")
    args = parser.parse_args()

    with ExitStack() as stack:
        if args.display == "x11":
            kb = stack.enter_context(private_x11(args.logs))
        else:
            wayland_kb = stack.enter_context(private_session(args.logs, start_input_method=False))
            kb = stack.enter_context(xwayland(args.logs, wayland_kb))
        with (args.logs / "java.log").open("w") as errors:
            process = sp.Popen(
                ["java", f"-Duser.home={Path.home()}", "-Dfile.encoding=UTF-8", FIXTURE],
                stdin=sp.PIPE, stdout=sp.PIPE, stderr=errors, text=True,
                encoding="utf-8", start_new_session=True,
            )
        stack.callback(stop, process)
        fixture = Swing(process)
        wait_for(lambda: kb.focus() and fixture.state()["focused"], "Swing window focus")
        fcitx_pid = kb.owner("org.fcitx.Fcitx5")
        module = Path(os.environ["FCITX_ADDON_DIRS"].split(":")[0]) / "libunikey.so"
        switch_to_unikey()
        if str(module) not in Path(f"/proc/{fcitx_pid}/maps").read_text():
            raise RuntimeError("Private Fcitx did not load the build-tree UniKey addon")
        composer = os.environ["APP_COMPOSER"]
        passed = True
        with (args.logs / "swing.jsonl").open("w", encoding="utf-8", buffering=1) as report:
            for widget in ("field", "area"):
                for trial in widget_trials(composer, widget):
                    result = exercise(kb, fixture, widget, trial)
                    report.write(json.dumps(result, ensure_ascii=False) + "\n")
                    status = "PASS" if result["passed"] else "FAIL"
                    passed = passed and result["passed"]
                    outcome = ""
                    if not result["passed"]:
                        final = result["final"]
                        outcome = (f" text={final['text']!r} caret={final['cursor_utf16']} "
                                   f"expected={result['expected']!r} caret={result['expected_caret_utf16']}")
                    if result["mode"]:
                        outcome += f" [{result['mode']}]"
                    print(f"{widget} {trial.name} {status}{outcome}")
        return int(not passed)


if __name__ == "__main__":
    raise SystemExit(main())
