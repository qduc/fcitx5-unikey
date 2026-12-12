"""Measure input operations across GTK, Qt and web editors."""
import argparse
import json
import os
import subprocess as sp
import sys
import time
from contextlib import ExitStack, nullcontext
from itertools import product
from pathlib import Path

from apps import KEYS, launch, private_session, stop, wait_for
from native import editor
from samples import PROBE, snapshot
from web import browser

CASES = {
    "a": ("commit", "xếâ"),
    "b": ("delete-one", "x"),
    "c": ("delete-two", ""),
    "d": ("replace", "xâ"),
    "e": ("backspace", "x"),
    "f": ("backspace-commit", "xâ"),
}
ENTRY = Path(__file__).resolve().with_name("entry.py")
EDITOR = Path("editor.json")


def observations():
    if not EDITOR.exists():
        return []
    return json.loads(EDITOR.read_text())


def measure(kb, proc, server, field, module, key, gap):
    PROBE.write_text("")
    if server:
        server.trial = dict(id=server.trial["id"] + 1 if server.trial else 1, field=field)

    def states():
        if not server:
            return observations()
        report = server.report
        return report["states"] if report.get("trial") == server.trial["id"] else []

    def ready():
        if proc.poll() is not None:
            raise RuntimeError("editor exited")
        history = states()
        return history and history[-1]["active"]

    wait_for(ready, "editor focus", 10)
    if server:
        sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
        kb.press(105)  # Left then Right to refresh surrounding text after DOM setup.
        kb.press(106)

        def moved():
            history = states()
            return (any(s["cursor"] == 1 for s in history) and
                    history[-1]["cursor"] == 2 and history[-1]["active"])

        wait_for(moved, "caret navigation", 3)

    def activated():
        sp.run(["fcitx5-remote", "-s", "inputprobe"], check=True, timeout=2)
        current = sp.check_output(["fcitx5-remote", "-n"], text=True, timeout=2)
        return current.strip() == "inputprobe"

    wait_for(activated, "probe activation", 3)
    time.sleep(0.1)
    initial = states()[-1]
    if (initial["text"] != "xế" or initial["cursor"] != 2 or
            initial["selection"] or not initial["active"]):
        raise RuntimeError(f"unexpected initial state {initial}")
    keys = {"d": "ba", "f": "ea"}[key] if gap else key
    for index, trigger in enumerate(keys):
        if index:
            time.sleep(gap / 1000)
        kb.press(KEYS[trigger])
    time.sleep(0.3)
    kb.press(KEYS["z"])
    time.sleep(0.15)
    if server:
        previous = server.report
        wait_for(lambda: server.report is not previous, "editor report", 2)
    samples = [snapshot(line) for line in PROBE.read_text().splitlines()]
    history = states()
    result = dict(editor=history, keys=keys,
                  runtime=server.report["runtime"] if server else Path("gtk-version").read_text())
    frontend = "dbus" if module == "fcitx" else module
    if ([s["key"] for s in samples] != list(keys + "z") or
            any(not s["focused"] or s["frontend"] != frontend for s in samples) or
            len({s["context"] for s in samples}) != 1 or not history[-1]["active"]):
        return dict(result, status="error", samples=samples,
                    reason="check focus, keys or frontend in samples")
    expected = CASES[key][1]
    actual = history[-1]
    ok = (actual["text"] == expected and actual["cursor"] == len(expected)
          and not actual["selection"])
    return dict(result, status="pass" if ok else "mismatch",
                before=samples[0], between=samples[1:-1], after=samples[-1])


def trials(args, kb, out, app, module, fields, client, server):
    failed = False
    gtk = server is None
    for field, gap, key in product(fields, [0, *args.gap_ms], CASES):
        if gap and key not in ("d", "f"):
            continue
        operation, expected = CASES[key]
        try:
            proc = client
            if gtk:
                EDITOR.unlink(missing_ok=True)
                proc = launch(args.logs, f"gtk{app}-{module}-{key}-{gap}",
                              [sys.executable, "-B", ENTRY, app])
            result = measure(kb, proc, server, field, module, key, gap)
        except (RuntimeError, OSError, ValueError, sp.SubprocessError) as error:
            result = dict(status="error", reason=str(error))
        finally:
            if gtk and proc:
                stop(proc)
        result.update(app="gtk" if gtk else app, gtk=app if gtk else None,
                      field=field, module=module, gap_ms=gap,
                      operation=operation, expected=expected)
        print(json.dumps(result, ensure_ascii=False), file=out, flush=True)
        print(app, module, field, operation, gap, result["status"], result.get("reason", ""))
        failed |= result["status"] != "pass"
    return failed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path)
    parser.add_argument("--gtk", choices=["3.0", "4.0"], action="append")
    parser.add_argument("--qt", choices=["5", "6"], action="append")
    parser.add_argument("--display", choices=["wayland", "sway", "xwayland", "x11"])
    parser.add_argument("--sandbox", action="store_true")
    parser.add_argument("--app", choices=["electron", "chromium", "firefox", "webkit"], action="append")
    parser.add_argument("--field", choices=["input", "textarea", "contenteditable",
                                            "password", "sensitive"], action="append")
    parser.add_argument("--module", choices=["wayland", "ibus", "fcitx"], action="append")
    parser.add_argument("--gap-ms", type=int, action="append", default=[])
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--vni", dest="method", action="store_const", const="vni")
    mode.add_argument("--telex", dest="method", action="store_const", const="telex")
    parser.add_argument("--operation", action="append", help="run only this composition trial")
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--key-delay-ms", type=int, default=12,
                        help="interval between key press and release events")
    mode.add_argument("--stress", action="store_true")
    commit = parser.add_mutually_exclusive_group()
    commit.add_argument("--preedit", action="store_true")
    commit.add_argument("--ibus-immediate", action="store_true")
    args = parser.parse_args()
    if args.repeat < 1 or args.key_delay_ms < 0:
        parser.error("repeat must be positive and key delay nonnegative")
    if not args.method and (args.operation or args.repeat != 1 or args.key_delay_ms != 12):
        parser.error("trial options require --vni or --telex")
    if args.ibus_immediate and not os.environ.get("NATIVE_IBUS"):
        parser.error("--ibus-immediate requires VNI_HOST=ibus and --vni or --telex")
    if args.sandbox:
        if (not args.method or not args.gtk or args.app or args.qt or
                args.display not in (None, "wayland") or
                args.module not in (None, ["wayland"]) or os.environ.get("NATIVE_IBUS")):
            parser.error("--sandbox requires GTK composition through native Wayland")
        args.module = ["wayland"]
        os.environ["LAB_SANDBOX"] = "bwrap"
    if os.environ.get("NATIVE_IBUS"):
        if args.module and args.module != ["ibus"]:
            parser.error("Native IBus requires the ibus GTK module")
        args.module = ["ibus"]
    if args.preedit and not args.method:
        parser.error("--preedit requires --vni or --telex")
    if args.stress and (args.gtk or not args.app):
        parser.error("--stress requires a web application")
    if args.method and not (args.gtk or args.qt or args.app):
        parser.error("composition requires --gtk, --qt or --app")
    if (args.qt or args.display) and not args.method:
        parser.error("--qt and --display require --vni or --telex")
    if args.display in ("xwayland", "x11"):
        if "wayland" in (args.module or []):
            parser.error("Wayland text input requires a native Wayland client")
        args.module = args.module or ["fcitx", "ibus"]
    if args.display == "sway":
        if (args.app or not (args.gtk or args.qt) or os.environ.get("NATIVE_IBUS") or
                args.module not in (None, ["wayland"])):
            parser.error("Sway requires native GTK or Qt and the Fcitx Wayland frontend")
        args.module = ["wayland"]
    if args.display == "wayland" and any(app in ("electron", "chromium") for app in (args.app or [])):
        if args.module and args.module != ["wayland"]:
            parser.error("Chromium and Electron use X11 for GTK input modules")
        args.module = ["wayland"]
    if args.gap_ms and (args.method or args.stress):
        parser.error("--gap-ms is for operation probes")
    if args.method and (args.gtk or args.qt) and "contenteditable" in (args.field or []):
        parser.error("contenteditable requires a web application")
    if {"password", "sensitive"}.intersection(args.field or ()):
        if not args.method:
            parser.error("protected fields require --vni or --telex")
        if args.app and "sensitive" in args.field:
            parser.error("the sensitive hint requires a native widget")
    if any(g <= 0 for g in args.gap_ms):
        parser.error("extra gaps must be positive")
    if args.field and not (args.app or args.method):
        parser.error("--field requires --app")
    os.chdir(Path.home())
    failed = False
    targets = ((args.gtk or []) + ["qt" + v for v in (args.qt or [])] +
               (args.app or [])) or ["3.0", "4.0"]
    with ExitStack() as stack, (args.logs / "results.jsonl").open("w") as out:
        if args.display == "x11":
            from x11 import private_x11
            kb = stack.enter_context(private_x11(args.logs))
        elif args.display == "sway":
            from wlroots import private_sway
            kb = stack.enter_context(private_sway(args.logs))
        else:
            with (args.logs / "versions.txt").open("a") as versions:
                sp.run(["kwin_wayland", "--version"], stdout=versions, check=True)
            kb = stack.enter_context(private_session(
                args.logs, start_input_method=args.display != "xwayland"))
            if args.display == "xwayland":
                from x11 import xwayland
                kb = stack.enter_context(xwayland(args.logs, kb))
        if args.display:
            os.environ["LAB_DISPLAY"] = args.display
        # An early GTK IBus client can focus before the private bridge is ready
        # and then pass every key straight through to the DOM.
        if (args.app or args.method) and (not args.module or "ibus" in args.module):
            time.sleep(2)
        for app in targets:
            gtk = app in ("3.0", "4.0")
            native = gtk or app.startswith("qt")
            if native and args.method:
                if gtk:
                    app = "gtk" + app[0]
                fields = args.field or ["input", "textarea"]
            else:
                fields = ["entry"] if gtk else args.field or ["input", "textarea", "contenteditable"]
            for module in args.module or (["wayland", "ibus", "fcitx"] if native else ["ibus", "wayland"]):
                os.environ["GTK_IM_MODULE"] = module
                if native:
                    session = editor(args.logs, app, module) if args.method else nullcontext((None, None))
                else:
                    session = browser(args.logs, app, module)
                with session as (proc, server):
                    if args.method or args.stress:
                        for field in fields:
                            if args.method:
                                from composition import run
                                for repeat in range(1, args.repeat + 1):
                                    failed |= run(kb, server, proc, app, module, field, out, args, repeat)
                            else:
                                from stress import run
                                failed |= run(kb, server, proc, app, module, field, out)
                    else:
                        failed |= trials(args, kb, out, app, module, fields, proc, server)
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
