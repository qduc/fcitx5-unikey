"""Matched Ozone password-field burst with Fcitx keyboard-us or no Fcitx."""
import argparse
import json
from pathlib import Path
import subprocess as sp
import time

from apps import KEYS, private_session, wait_for
from composition import active_engine, focused_context
from samples import wait_for_settled_editor
from web import browser


def check_session(kb, mode):
    if mode == "keyboard-us":
        pid = kb.owner("org.fcitx.Fcitx5")
        if "/libunikey.so" in Path(f"/proc/{pid}/maps").read_text():
            raise RuntimeError("UniKey loaded in keyboard-only control")
    else:
        names = sp.check_output(["busctl", "--user", "--no-pager", "--acquired", "list"],
                                text=True, timeout=3)
        if "org.fcitx.Fcitx5 " in names:
            raise RuntimeError("Unexpected Fcitx service in no-Fcitx control")


def run(args):
    failed = False
    with private_session(args.logs, start_input_method=args.mode == "keyboard-us") as kb:
        check_session(kb, args.mode)
        kb.key_delay = args.delay_ms / 1000
        for app in args.apps:
            with browser(args.logs, app, "wayland") as (proc, server), (
                args.logs / f"{app}-results.jsonl"
            ).open("w") as out:
                trial_id = 0
                failures = dict(input=0, password=0)
                for repeat in range(1, args.repeat + 1):
                    for field in ("input", "password"):
                        trial_id += 1
                        server.trial = dict(id=trial_id, field=field, text="")

                        def ready():
                            if proc.poll() is not None:
                                raise RuntimeError("editor exited")
                            return (server.report.get("trial") == trial_id and
                                    server.report.get("states") and
                                    server.report["states"][-1]["active"] and
                                    not server.report["states"][-1]["text"])

                        wait_for(ready, "fixture field focused")
                        if trial_id == 1:
                            time.sleep(0.5)
                        context = None
                        if args.mode == "keyboard-us":
                            context = focused_context(kb, "wayland")
                            if active_engine(kb) != "keyboard-us":
                                raise RuntimeError("Unexpected input method")
                        start = time.monotonic_ns()
                        for key in "ca1 ":
                            kb.press(KEYS[key])
                        wait_for_settled_editor(server)
                        states = server.report["states"]
                        composed = any(s["event"] == "compositionstart" for s in states)
                        ok = (states[-1]["text"] == "ca1 " and states[-1]["cursor"] == 4 and
                              not states[-1]["selection"] and not composed)
                        row = dict(repeat=repeat, field=field, context=context, mode=args.mode,
                                   delay_ms=args.delay_ms, runtime=server.report["runtime"],
                                   start_ns=start, composed=composed, ok=ok)
                        print(json.dumps(row), file=out, flush=True)
                        failures[field] += not ok
                        failed |= not ok
                check_session(kb, args.mode)
                print(f"{app}, {args.mode}, {args.delay_ms} ms: "
                      f"{failures['password']}/{args.repeat} password mismatches, "
                      f"{failures['input']}/{args.repeat} ordinary mismatches")
    return failed


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path)
    parser.add_argument("mode", choices=["keyboard-us", "no-fcitx"])
    parser.add_argument("apps", nargs="+", choices=["electron", "chromium"])
    parser.add_argument("--repeat", default=25, type=int)
    parser.add_argument("--delay-ms", default=1, type=int)
    args = parser.parse_args()
    if args.repeat < 1 or args.delay_ms < 0 or len(set(args.apps)) != len(args.apps):
        parser.error("need positive repeats, a nonnegative delay and distinct applications")
    raise SystemExit(run(args))
