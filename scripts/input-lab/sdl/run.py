"""Replay a real SDL text-input event stream in a minimal UTF-8 editor."""

import argparse
import json
import os
import re
import subprocess as sp
import time
from contextlib import ExitStack
from pathlib import Path

from apps import KEYS, launch, private_session, send_keys, stop, switch_to_unikey, wait_for
from composition import focused_context
from desktop_cases import Trial, cases
from x11 import environment
from xim import desktop, verify_addon


def snapshot(trace, seed):
    text, cursor, preedit = seed, len(seed), ""
    events, keys = [], []
    for line in trace.splitlines():
        kind, _, value = line.partition("\t")
        if kind in ("input", "edit"):
            value = bytes.fromhex(value).decode()
            events.append((kind, value))
            if kind == "edit":
                preedit = value
            else:
                text = text[:cursor] + value + text[cursor:]
                cursor += len(value)
                preedit = ""
        elif kind == "key":
            keys.append(value)
            if value == "left":
                cursor = max(0, cursor - 1)
            elif value == "right":
                cursor = min(len(text), cursor + 1)
            elif value == "backspace" and cursor:
                text = text[:cursor - 1] + text[cursor:]
                cursor -= 1
            elif value == "delete":
                text = text[:cursor] + text[cursor + 1:]
    return dict(text=text, cursor=cursor, preedit=preedit, events=events, keys=keys)


def negotiated(kb, frontends):
    for frontend in frontends:
        try:
            return focused_context(kb, frontend)
        except RuntimeError:
            continue
    return None


def exercise(kb, logs, fixture, route, trial):
    native = route == "wayland"
    frontends = ("wayland",) if native else ("xim", "fcitx")
    driver = "wayland" if native else "x11"
    sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
    with environment({
        "SDL_VIDEODRIVER": driver, "SDL_VIDEO_DRIVER": driver,
        "WAYLAND_DEBUG": "1" if native else None,
    }):
        process = launch(logs, trial.name, [fixture])
    path = logs / f"{trial.name}.log"

    def trace():
        return path.read_text(encoding="utf-8", errors="replace")

    def focused():
        if process.poll() is not None:
            raise RuntimeError(f"SDL client exited. See {path}")
        return (native or kb.focus()) and "focus\tin\n" in trace()

    try:
        wait_for(focused, f"focused SDL {driver} window")
        wait_for(lambda: negotiated(kb, frontends), f"SDL input context on {route}")
        switch_to_unikey()
        verify_addon(kb)
        context = negotiated(kb, frontends)
        if context is None:
            raise RuntimeError(f"SDL lost input context focus on {route}")
        send_keys(kb, trial.keys, trial.fast)
        before = None
        if trial.before_boundary:
            time.sleep(0.2)
            before = snapshot(trace(), trial.seed)
            kb.press(KEYS[" "])
        time.sleep(0.25)
        output = trace()
        final = snapshot(output, trial.seed)
        expected = trial.fallback or trial.expected
        protocol = {
            name: len(re.findall(rf"\bzwp_text_input_v3#\d+\.{name}\(", output))
            for name in ("set_surrounding_text", "delete_surrounding_text")
        }
        expected_backspaces = 2 if trial.name == "backspace-across-word-boundary" else 0
        passed = (f"video\t{driver}\n" in output and (native or not context["surrounding"])
                  and final["text"] == expected and final["cursor"] == len(expected)
                  and not final["preedit"] and final["keys"].count("backspace") == expected_backspaces
                  and "delete" not in final["keys"] and not any(protocol.values())
                  and (before is None or (before["text"] == trial.seed
                                          and before["preedit"] in ("", trial.before_boundary))))
        return dict(trial=trial.name, passed=passed, expected=expected, before_boundary=before,
                    final=final, context=context, protocol=protocol,
                    version=re.search(r"^version\t(.+)$", output, re.MULTILINE)[1])
    finally:
        stop(process)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path)
    parser.add_argument("fixture", type=Path)
    parser.add_argument("--display", choices=("wayland", "x11", "xwayland"), default="wayland")
    args = parser.parse_args()
    composer = os.environ["APP_COMPOSER"]
    tone = "f" if composer == "telex" else "2"
    seed = "giữ 🙂 má"
    trials = [
        *cases(composer, terminal=True),
        Trial("retone-after-emoji", (tone, " "), "giữ 🙂 mà ", seed=seed,
              fallback=f"{seed}{tone} "),
    ]
    passed = True
    with ExitStack() as stack:
        if args.display == "wayland":
            kb = stack.enter_context(private_session(args.logs))
        else:
            kb = stack.enter_context(desktop(args.logs, args.display))
        with (args.logs / "sdl.jsonl").open("w", encoding="utf-8", buffering=1) as report:
            for trial in trials:
                result = exercise(kb, args.logs, args.fixture, args.display, trial)
                report.write(json.dumps(result, ensure_ascii=False) + "\n")
                passed = passed and result["passed"]
                if result["passed"]:
                    print(f"{trial.name} PASS")
                else:
                    print(f"{trial.name} FAIL text={result['final']['text']!r} "
                          f"expected={result['expected']!r} keys={result['final']['keys']}")
    return int(not passed)


if __name__ == "__main__":
    raise SystemExit(main())
