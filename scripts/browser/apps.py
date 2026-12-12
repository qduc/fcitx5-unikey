"""Type a VNI phrase into desktop applications in a private KWin session."""

import argparse
import json
import os
import signal
import subprocess as sp
import time
from contextlib import contextmanager
from pathlib import Path

from keyboard import Keyboard

EXPECTED = "xin chào tiếng việt"
TYPED = "xin chao2 tie6ng1 vie6t5"
KEYS = dict(
    zip(
        "1234567890qwertyuiopasdfghjklzxcvbnm ",
        (
            *range(2, 12),
            *range(16, 26),
            *range(30, 39),
            *range(44, 51),
            57,
        ),
    )
)
READY = "Unikey input test"
APPS = ("kwrite", "code", "konsole")


def wait_for(check, description, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if check():
            return
        time.sleep(0.1)
    raise RuntimeError(f"Timed out waiting for {description}")


def launch(logs, name, command):
    with (logs / f"{name}.log").open("wb") as output:
        return sp.Popen(
            command, stdout=output, stderr=sp.STDOUT, start_new_session=True
        )


def stop(process):
    try:
        os.killpg(process.pid, signal.SIGTERM)
    except ProcessLookupError:
        pass
    try:
        process.wait(timeout=4)
    except sp.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        process.wait()


def switch_to_unikey():
    sp.run(["fcitx5-remote", "-s", "unikey"], check=True, timeout=2)
    wait_for(
        lambda: (
            sp.check_output(["fcitx5-remote", "-n"], timeout=2, text=True).strip()
            == "unikey"
        ),
        "VNI input method activation",
        3,
    )


def wait_for_editor(kb):
    def selected_marker():
        sp.run(["wl-copy", "--clear"], check=True, timeout=2)
        kb.press(KEYS["a"], ctrl=True)
        kb.press(KEYS["c"], ctrl=True)
        selected = sp.run(
            ["wl-paste", "-n"], capture_output=True, text=True, timeout=2, check=False
        )
        return selected.stdout.strip() == READY

    wait_for(selected_marker, "editor focus and initial document", 20)


def app_command(app, home, result, ready):
    if app == "konsole":
        # Canonical terminal input lets Enter finish the line. No shell runs it.
        receiver = (
            "from pathlib import Path; import sys, time; "
            "Path(sys.argv[1]).touch(); "
            "Path(sys.argv[2]).write_text(input(), encoding='utf-8'); "
            "time.sleep(15)"
        )
        return ["konsole", "-e", "/usr/bin/python3", "-c", receiver, ready, result]

    result.write_text(READY, encoding="utf-8")
    if app == "kwrite":
        return ["kwrite", result]

    profile = home / "vscode"
    settings = profile / "User" / "settings.json"
    settings.parent.mkdir(parents=True)
    settings.write_text(
        json.dumps(
            {
                "workbench.startupEditor": "none",
                "telemetry.telemetryLevel": "off",
                "update.mode": "none",
                "extensions.autoCheckUpdates": False,
                "editor.formatOnSave": False,
                "editor.wordBasedSuggestions": "off",
                "editor.quickSuggestions": {
                    "other": "off",
                    "comments": "off",
                    "strings": "off",
                },
            }
        ),
        encoding="utf-8",
    )
    return [
        "code",
        "--new-window",
        "--ozone-platform=wayland",
        "--enable-wayland-ime",
        "--wayland-text-input-version=3",
        "--disable-extensions",
        "--skip-welcome",
        "--skip-release-notes",
        "--disable-background-networking",
        "--proxy-server=http://127.0.0.1:1",
        "--user-data-dir",
        profile,
        "--extensions-dir",
        home / "extensions",
        result,
    ]


def test_app(app, logs, home, kb):
    result = home / f"{app}.txt"
    ready = home / f"{app}.ready"
    process = launch(logs, app, app_command(app, home, result, ready))
    try:
        if app == "konsole":
            wait_for(ready.exists, "terminal input receiver")
            time.sleep(1)
        else:
            wait_for_editor(kb)
            # VS Code can copy the entire line even with no selection.
            # Verify the saved starting buffer before sending any VNI keys.
            kb.press(KEYS["a"], ctrl=True)
            kb.press(14)
            kb.press(KEYS["s"], ctrl=True)
            wait_for(lambda: result.exists() and not result.read_text().strip(),
                     "editor to save the cleared marker")
        switch_to_unikey()
        pid = kb.owner("org.fcitx.Fcitx5")
        module = os.environ["FCITX_ADDON_DIRS"].split(":")[0] + "/libunikey.so"
        if module not in Path(f"/proc/{pid}/maps").read_text():
            raise RuntimeError("Local addon not loaded")
        for character in TYPED:
            kb.press(KEYS[character])
            time.sleep(0.14)
        kb.press(28)  # Enter commits the final word and completes the line.
        if app != "konsole":
            kb.press(KEYS["s"], ctrl=True)
        wait_for(
            lambda: (
                result.exists() and bool(result.read_text(encoding="utf-8").strip())
            ),
            "application to record the typed text",
        )
        actual = result.read_text(encoding="utf-8").rstrip("\n")
        passed = actual == EXPECTED
        print(f"{app} {'PASS' if passed else 'FAIL'} {actual!r} expected {EXPECTED!r}")
        return passed
    finally:
        stop(process)


@contextmanager
def private_session(logs):
    trace = Path.home() / "trace-fcitx"
    native = os.environ.get("NATIVE_IBUS")
    kwin = launch(
        logs,
        "kwin",
        [
            "kwin_wayland",
            "--virtual",
            "--no-lockscreen",
            "--no-global-shortcuts",
            "--no-kactivities",
            "--socket",
            "unikey-test",
            *([] if native else ["--inputmethod", str(trace) if trace.exists() else "/usr/bin/fcitx5"]),
        ],
    )
    try:
        os.environ["WAYLAND_DISPLAY"] = "unikey-test"

        def services_ready():
            names = sp.check_output(
                ["busctl", "--user", "--no-pager", "--acquired", "list"],
                text=True,
                timeout=2,
            )
            return "org.kde.KWin " in names and (native or "org.fcitx.Fcitx5 " in names)

        wait_for(services_ready, "private desktop services")
        if native:
            import gi
            gi.require_version("IBus", "1.0")
            from gi.repository import IBus
            IBus.init()
            kb = Keyboard(kwin.pid)
            kb.ibus = IBus.Bus.new()
            if not kb.ibus.is_connected() or not kb.ibus.set_global_engine(native):
                raise RuntimeError(f"Failed to activate {native} on private IBus")
            yield kb
            return
        yield Keyboard(kwin.pid)
    finally:
        stop(kwin)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path)
    parser.add_argument("apps", nargs="*", metavar="APP", help=", ".join(APPS))
    args = parser.parse_args()
    if set(args.apps) - set(APPS):
        parser.error(f"expected one or more of {', '.join(APPS)}")
    home = Path.home()
    os.chdir(home)
    with private_session(args.logs) as kb:
        results = []
        for app in args.apps or APPS:
            try:
                results.append(test_app(app, args.logs, home, kb))
            except (OSError, RuntimeError, sp.SubprocessError) as error:
                print(f"{app} ERROR {error}")
                results.append(False)
    print(f"{sum(results)}/{len(results)} apps passed")
    return int(not all(results))


if __name__ == "__main__":
    raise SystemExit(main())
