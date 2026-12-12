"""Check real Wine Notepad files after keyboard input through Fcitx XIM."""

import argparse
import codecs
import ctypes as c
import json
import os
import subprocess as sp
from contextlib import ExitStack
from pathlib import Path
from tempfile import TemporaryDirectory

from apps import KEYS, launch, send_keys, stop, switch_to_unikey, wait_for
from composition import focused_context
from desktop_cases import END, LEFT, Trial, cases
from x11 import environment
from xim import desktop, verify_addon


def trials(composer):
    yield from cases(composer, False)
    acute, tone = ("cas", "f") if composer == "telex" else ("ca1", "2")
    yield Trial("compose-after-emoji", (acute, " "), "giữ 🙂 cá ", seed="giữ 🙂 ")
    # Navigate from the end over an ASCII separator and the final word.
    tail = "; cuối"
    yield Trial("retone-after-emoji", ((LEFT,) * len(tail)) + (tone, " "),
                f"giữ 🙂 mà {tail}", seed=f"giữ 🙂 má{tail}",
                fallback=f"giữ 🙂 má{tone} {tail}")
    yield Trial("multiline-input", (acute, 28, acute, " "), "cá\r\ncá ")


def stop_wineserver():
    # Wine selects the server by WINEPREFIX. This prefix belongs to this run.
    sp.run(["wineserver", "-k"], check=False, timeout=8)
    sp.run(["wineserver", "-w"], check=True, timeout=15)


def notepad_focused(kb, filename):
    if not kb.focus():
        return False
    window = c.c_ulong()
    kb.get_focus(kb.display, c.byref(window), c.byref(c.c_int()))
    result = sp.run(["xprop", "-id", str(window.value), "WM_CLASS", "WM_NAME"],
                    capture_output=True, text=True, timeout=2)
    return result.returncode == 0 and '"notepad.exe"' in result.stdout and filename in result.stdout


def xim_context(kb):
    try:
        return focused_context(kb, "xim")
    except RuntimeError:
        return False


def exercise(kb, logs, drive, trial):
    sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
    path = drive / f"{trial.name}.txt"
    path.write_bytes(codecs.BOM_UTF16_LE + trial.seed.encode("utf-16-le"))
    original = path.stat()
    wine = launch(logs, trial.name, ["wine", "notepad.exe", f"C:\\{path.name}"])
    try:
        wait_for(lambda: notepad_focused(kb, path.name), f'Notepad window for {path.name}', 20)
        # Place the caret after any seeded text and activate Wine's XIM context.
        kb.press(END)
        wait_for(lambda: xim_context(kb), "Wine XIM focus")
        switch_to_unikey()
        verify_addon(kb)
        context = focused_context(kb, "xim")
        if trial.selected:
            kb.press(KEYS["a"], ctrl=True)
        send_keys(kb, trial.keys, trial.fast)
        if trial.before_boundary:
            kb.press(KEYS[" "])
        kb.press(KEYS["s"], ctrl=True)
        try:
            wait_for(lambda: path.exists() and path.stat().st_mtime_ns != original.st_mtime_ns,
                     "Notepad file save", 4)
            saved = True
        except RuntimeError:
            saved = False
        data = path.read_bytes()
        if saved:
            (logs / path.name).write_bytes(data)
        encoding = "utf-16-le" if data.startswith(codecs.BOM_UTF16_LE) else None
        text = None
        if encoding:
            try:
                text = data[len(codecs.BOM_UTF16_LE):].decode(encoding)
            except UnicodeDecodeError:
                pass
        expected = trial.fallback or trial.expected
        passed = saved and text == expected and not context["surrounding"]
        return dict(trial=trial.name, passed=passed, expected=expected, saved=saved,
                    text=text, encoding=encoding, context=context)
    finally:
        stop(wine)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path)
    parser.add_argument("--display", choices=("x11", "xwayland"), default="x11")
    args = parser.parse_args()
    with ExitStack() as stack:
        kb = stack.enter_context(desktop(args.logs, args.display))
        prefix = Path(stack.enter_context(TemporaryDirectory(dir=Path.home(), prefix="wine-")))
        stack.enter_context(environment({
            "WINEPREFIX": str(prefix),
            "WINEDLLOVERRIDES": "mscoree,mshtml=",
            "WINEDEBUG": "-all",
            "LANG": "en_US.UTF-8",
        }))
        stack.callback(stop_wineserver)
        with (args.logs / "wineboot.log").open("wb") as output:
            sp.run(["wineboot", "-i"], stdout=output, stderr=sp.STDOUT, check=True, timeout=60)
        drive = prefix / "drive_c"
        composer = os.environ["APP_COMPOSER"]
        passed = True
        with (args.logs / "notepad.jsonl").open("w", encoding="utf-8", buffering=1) as report:
            for trial in trials(composer):
                result = exercise(kb, args.logs, drive, trial)
                report.write(json.dumps(result, ensure_ascii=False) + "\n")
                passed = passed and result["passed"]
                if result["passed"]:
                    print(f"{trial.name} PASS")
                else:
                    print(f"{trial.name} FAIL saved={result['saved']} "
                          f"text={result['text']!r} expected={result['expected']!r}")
        return int(not passed)


if __name__ == "__main__":
    raise SystemExit(main())
