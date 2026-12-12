"""Exercise Vietnamese composition in desktop applications in private KWin."""

import argparse
import json
import os
import re
import shutil
import signal
import subprocess as sp
import time
from contextlib import ExitStack, contextmanager
from pathlib import Path

from gi.repository import GLib

import fcitx_dbus_trace
from desktop_cases import BACKSPACE, END, cases
from keyboard import Keyboard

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
KEYS.update({",": 51, ".": 52})
READY = "Unikey input test"
APPS = ("kwrite", "kate", "code", "konsole", "writer")
TEXT_INPUT = re.compile(
    r'\b(?P<resource>(?P<protocol>zwp_text_input_v[23])#\d+)\.'
    r'(?P<action>preedit_string|commit_string|set_surrounding_text|delete_surrounding_text)'
    r'\((?P<arguments>.*)\)$'
)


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


def stop(process, *, editor=False):
    if editor and process.poll() is None:
        # Let Electron close its children before terminating any leftover
        # helpers. Killing the GPU process first can trigger a crash loop.
        process.terminate()
        try:
            process.wait(timeout=3)
        except sp.TimeoutExpired:
            pass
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
        "UniKey input method activation",
        3,
    )


def clipboard(kb, select_all=False):
    sp.run(["wl-copy", "--clear"], check=True, timeout=2)
    if select_all:
        kb.press(KEYS["a"], ctrl=True)
    kb.press(KEYS["c"], ctrl=True)
    return sp.run(
        ["wl-paste", "-n"], capture_output=True, text=True, timeout=2
    )


def wait_for_editor(kb, app, process):
    def selected_marker():
        if process.poll() not in (None, 0):
            raise RuntimeError(f"Application exited with status {process.returncode}")
        if app == "writer":
            kb.press(1)  # Dismiss initial tips.
            kb.press(64, ctrl=True)  # Ctrl+F6 moves focus to the document.
        result = clipboard(kb, select_all=True)
        return result.returncode == 0 and result.stdout == READY

    wait_for(selected_marker, "editor focus and initial document", 30)
    if app == "writer":
        # The first-run dialog can open after the document first takes focus.
        time.sleep(0.65)
        wait_for(selected_marker, "Writer document focus after startup", 10)


def writer_command(home, *, direct_fcitx=False):
    document = home / "test.fodt"
    document.write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" '
        'xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" office:version="1.3" '
        'office:mimetype="application/vnd.oasis.opendocument.text">'
        f"<office:body><office:text><text:p>{READY}</text:p></office:text></office:body>"
        "</office:document>",
        encoding="utf-8",
    )
    profile = home / "writer-profile"
    user = profile / "user"
    user.mkdir(parents=True)
    settings = [
        ("/org.openoffice.Office.Common/Misc", "ShowTipOfTheDay"),
        ("/org.openoffice.Office.Common/Misc", "FirstRun"),
        ("/org.openoffice.Office.Common/AutoCorrect", "CapitalAtStartSentence"),
        ("/org.openoffice.Office.UI.Infobar/Enabled", "WhatsNew"),
        ("/org.openoffice.Office.Writer/AutoFunction/Format/Option", "CapitalAtStartSentence"),
        ("/org.openoffice.Setup/Product", "WhatsNew"),
    ]
    (user / "registrymodifications.xcu").write_text(
        '<oor:items xmlns:oor="http://openoffice.org/2001/registry">'
        + "".join(
            f'<item oor:path="{path}"><prop oor:name="{name}" oor:op="fuse">'
            "<value>false</value></prop></item>"
            for path, name in settings
        )
        + "</oor:items>",
        encoding="utf-8",
    )
    backend = ["SAL_USE_VCLPLUGIN=kf6", "QT_IM_MODULE=fcitx"] if direct_fcitx else [
        "GDK_BACKEND=wayland", "SAL_USE_VCLPLUGIN=gtk3",
    ]
    return [
        "env", *backend,
        "libreoffice", f"-env:UserInstallation={profile.as_uri()}",
        "--writer", "--norestore", document,
    ]


def app_command(app, home, result, ready, *, writer_fcitx=False):
    if app == "konsole":
        receiver = Path(__file__).with_name("terminal_receiver.py")
        return ["konsole", "-e", "/usr/bin/python3", receiver, ready, result]
    if app == "writer":
        return writer_command(home, direct_fcitx=writer_fcitx)

    result.write_text(READY, encoding="utf-8")
    if app == "kwrite":
        return ["kwrite", result]
    if app == "kate":
        return ["kate", "--startanon", result]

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
                "editor.emptySelectionClipboard": False,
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
    # The Linux CLI can start a detached Electron process. Launch the
    # installed GUI directly so stop() owns the private editor's group.
    launcher = shutil.which("code")
    executable = "code"
    if launcher:
        root = Path(launcher).resolve().parent.parent
        if (root / "resources/app/out/cli.js").is_file() and (root / "code").is_file():
            executable = str(root / "code")
    return [
        executable, "--verbose", "--new-window",
        "--ozone-platform=wayland", "--enable-wayland-ime", "--wayland-text-input-version=3",
        "--disable-extensions", "--skip-welcome", "--skip-release-notes",
        "--disable-background-networking", "--proxy-server=http://127.0.0.1:1",
        "--user-data-dir", profile, "--extensions-dir", home / "extensions", result,
    ]


def send_keys(kb, keys, fast):
    for keys_or_code in keys:
        if isinstance(keys_or_code, int):
            kb.press(keys_or_code)
        else:
            for char in keys_or_code:
                kb.press(KEYS[char])
                if not fast:
                    time.sleep(0.025)


def prepare_editor(kb, trial):
    sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
    kb.press(KEYS["a"], ctrl=True)
    if trial.seed:
        sp.run(["wl-copy"], input=trial.seed, text=True, check=True, timeout=2)
        kb.press(KEYS["v"], ctrl=True)
        # Chromium reads the Wayland clipboard and applies the paste asynchronously.
        # Let it fetch the seed before the verification copy clears the clipboard.
        time.sleep(0.25)

        def seeded():
            selected = clipboard(kb, select_all=True)
            return selected.returncode == 0 and selected.stdout == trial.seed

        wait_for(seeded, f"editor to contain the seed {trial.seed!r}", 3)
        if not trial.selected:
            kb.press(END)
    else:
        kb.press(BACKSPACE)


def editor_text(kb):
    result = clipboard(kb, select_all=True)
    if result.returncode:
        raise RuntimeError("Application did not copy the test document")
    return result.stdout


def terminal_lines(report):
    return [json.loads(line) for line in report.read_text(encoding="utf-8").splitlines()]


def read_trace(trace, offset):
    with trace.open("rb") as entry:
        entry.seek(offset)
        lines = entry.read().decode("utf-8", errors="replace").splitlines()
    return [line for line in lines if TEXT_INPUT.search(line)]


def surrounding_args(text, position):
    # Wayland positions count UTF-8 bytes instead of Unicode characters.
    offset = len(text[:position].encode("utf-8"))
    return f'"{text}", {offset}, {offset}'


def observed_composition(lines, expected):
    # A client can receive just the changed suffix. Require the editor to
    # confirm the entire result and both offsets on that same text input.
    reports = {}
    for line in reversed(lines):
        event = TEXT_INPUT.search(line)
        if event["action"] == "set_surrounding_text":
            reports.setdefault(event["resource"], event["arguments"])
            continue
        if event["action"] == "delete_surrounding_text":
            break
        value = re.match(r'"([^"]+)"', event["arguments"])
        if not value:
            continue
        text = value[1]
        if event["action"] == "preedit_string":
            if text == expected:
                return event["protocol"], "preedit"
        elif text == expected or (
            expected.endswith(text)
            and reports.get(event["resource"]) == surrounding_args(expected, len(expected))
        ):
            return event["protocol"], "committed"
        break
    return None, None


def observed_carets(lines, expected):
    reports = (TEXT_INPUT.search(line) for line in lines)
    surrounding = (report["arguments"] for report in reports if report["action"] == "set_surrounding_text")
    for text, position in expected:
        args = surrounding_args(text, position)
        if not any(report == args for report in surrounding):
            return False
    return True


def observed_vscode_retone(lines, carets, expected):
    """Verify the hybrid editor's complete word replacement and trailing Space."""
    events = [m for line in lines if (m := TEXT_INPUT.search(line))]
    edits = [(i, m) for i, m in enumerate(events) if m["action"] == "delete_surrounding_text"]
    if len(edits) != 1 or not carets:
        return False
    index, edit = edits[0]
    original, position = carets[-1]
    word = original[:position].rpartition(" ")[-1]
    if not word or position >= len(expected) or edit["protocol"] != "zwp_text_input_v3":
        return False
    if edit["arguments"] != f"{len(word.encode())}, 0":
        return False

    # Electron can append a phantom suffix to the report. Require the
    # entire expected document up to that suffix and both byte offsets.
    # The caller separately checks the saved file for exact equality.
    def report(event, text, pos):
        match = re.fullmatch(r'"(.*)", (\d+), (\d+)', event["arguments"])
        offset = len(text[:pos].encode())
        if (match and match[1].startswith(text) and
                int(match[2]) == int(match[3]) == offset):
            return match[1]
        return None

    before = [m for m in events[:index] if m["resource"] == edit["resource"]
              and m["action"] == "set_surrounding_text"]
    if len(before) < len(carets):
        return False
    texts = {report(event, text, pos)
             for event, (text, pos) in zip(before[-len(carets):], carets)}
    if None in texts or len(texts) != 1:
        return False
    final = None
    committed = ""
    for event in events[index + 1:]:
        if event["resource"] != edit["resource"]:
            continue
        if event["action"] == "commit_string":
            # The synthetic test words contain no escaped characters.
            committed += event["arguments"][1:-1]
            final = None
        elif event["action"] == "set_surrounding_text":
            final = report(event, expected, position + 1)
    return final is not None and committed == expected[position - len(word):position + 1]


def debug_context(kb):
    debug, = kb.bus.call_sync(
        "org.fcitx.Fcitx5", "/controller", "org.fcitx.Fcitx.Controller1",
        "DebugInfo", None, None, 0, 2000, None,
    ).unpack()
    active_contexts = [line.strip() for line in debug.splitlines() if line.endswith("focus:1")]
    if len(active_contexts) != 1:
        raise RuntimeError(f"Expected one focused Fcitx context: {debug}")
    return active_contexts[0]


def run_trial(app, kb, trial, trace, result, configured, commits_immediately,
              *, direct_fcitx=False):
    terminal = app == "konsole"
    start = trace.stat().st_size
    if terminal:
        before = len(terminal_lines(result))
    else:
        prepare_editor(kb, trial)
    switch_to_unikey()
    offset = trace.stat().st_size
    send_keys(kb, trial.keys, trial.fast)

    read_events = fcitx_dbus_trace.read_trace if direct_fcitx else read_trace
    composition = fcitx_dbus_trace.observed_composition if direct_fcitx else observed_composition
    carets = fcitx_dbus_trace.observed_carets if direct_fcitx else observed_carets
    protocol = mode = None
    if trial.before_boundary:
        time.sleep(0.25)
        protocol, mode = composition(read_events(trace, offset), trial.before_boundary)
        kb.press(KEYS[" "])

    if terminal:
        kb.press(28)  # Submit this line to the receiver.
        wait_for(lambda: len(terminal_lines(result)) > before, "terminal to receive a line", 4)
        actual = terminal_lines(result)[before]
    else:
        time.sleep(0.2)
        actual = editor_text(kb)

    events = read_events(trace, start)
    caret_verified = carets(read_events(trace, offset), trial.carets) if trial.carets else None
    fallback = trial.fallback is not None and actual == trial.fallback
    requires_immediate = direct_fcitx and configured
    if actual != trial.expected and not fallback:
        status = "FAIL"
    elif trial.before_boundary and mode is None:
        status = "UNVERIFIED"
    elif requires_immediate and (fallback or mode == "preedit"):
        status = "FAIL"
    elif commits_immediately and not terminal and caret_verified is False:
        status = "UNVERIFIED"
    elif not configured and (mode == "committed" or (trial.fallback is not None and not fallback)):
        status = "FAIL"
    elif fallback or (configured and mode == "preedit"):
        status = "LIMITED" if configured else "PASS"
    else:
        status = "PASS"
    outcome = dict(
        status=status, expected=trial.expected, actual=actual, fallback=trial.fallback,
        before_boundary=mode, keys=trial.keys, seed=trial.seed, selected=trial.selected,
        protocol=protocol, expected_carets=trial.carets, caret_verified=caret_verified,
    )
    outcome["dbus" if direct_fcitx else "wayland"] = events
    return outcome


def test_app(app, logs, home, kb, *, writer_fcitx=False):
    home = home / app
    home.mkdir()
    result = home / "test.txt"
    ready = home / "terminal.ready"
    command = [
        "env", "QT_QPA_PLATFORM=wayland", "WAYLAND_DEBUG=client",
        *app_command(app, home, result, ready, writer_fcitx=writer_fcitx),
    ]
    with ExitStack() as processes:
        trace = logs / f"{app}.log"
        if writer_fcitx:
            monitor = launch(logs, "writer-dbus", fcitx_dbus_trace.monitor_command())
            processes.callback(stop, monitor)
            trace = logs / "writer-dbus.log"
        process = launch(logs, app, command)
        processes.callback(stop, process, editor=app == "code")
        sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
        if app == "konsole":
            wait_for(ready.exists, "terminal input receiver")
            time.sleep(0.5)
        else:
            wait_for_editor(kb, app, process)
        switch_to_unikey()
        pid = kb.owner("org.fcitx.Fcitx5")
        module = os.environ["FCITX_ADDON_DIRS"].split(":")[0] + "/libunikey.so"
        if module not in Path(f"/proc/{pid}/maps").read_text():
            raise RuntimeError("Local addon not loaded")

        composer = os.environ["APP_COMPOSER"]
        configured = os.environ["IMMEDIATE_COMMIT"] == "True"
        outcomes = []
        protocol = mode = None
        with (logs / f"{app}.jsonl").open("w", encoding="utf-8", buffering=1) as report:
            for trial in cases(composer, app == "konsole", writer_fcitx=writer_fcitx):
                try:
                    context = debug_context(kb)
                    if writer_fcitx and "frontend:dbus" not in context:
                        raise RuntimeError(f"Writer did not use direct Fcitx D-Bus: {context}")
                    outcome = run_trial(
                        app, kb, trial, trace, result, configured, mode == "committed",
                        direct_fcitx=writer_fcitx,
                    )
                    outcome["context"] = context
                    if outcome["before_boundary"]:
                        protocol, mode = outcome["protocol"], outcome["before_boundary"]
                except (OSError, RuntimeError, ValueError, GLib.Error, sp.SubprocessError) as error:
                    outcome = dict(status="ERROR", reason=str(error))
                outcome.update(app=app, composer=composer, immediate_commit=configured, operation=trial.name)
                report.write(json.dumps(outcome, ensure_ascii=False) + "\n")
                status = outcome["status"]
                outcomes.append(status)
                print(f"{app} {trial.name} {status}", end="")
                if status in ("LIMITED", "FAIL"):
                    print(f" {outcome['actual']!r} expected {outcome['expected']!r}", end="")
                elif status == "ERROR":
                    print(f" {outcome['reason'].splitlines()[0]}", end="")
                elif status == "UNVERIFIED":
                    print(" [missing composition or caret event]", end="")
                if outcome.get("before_boundary"):
                    print(f" [{outcome['before_boundary']}]", end="")
                print()
        if "FAIL" in outcomes:
            classification = "Failing"
        elif "ERROR" in outcomes or "UNVERIFIED" in outcomes:
            classification = "Unverified"
        elif mode == "preedit" or "LIMITED" in outcomes:
            classification = "Preedit only"
        else:
            classification = "Full"
        print(f"{app} {protocol or 'unconfirmed protocol'}: {classification}")
        return classification in ("Full", "Preedit only")


@contextmanager
def private_session(logs, *, start_input_method=True):
    trace = Path.home() / "trace-fcitx"
    native = os.environ.get("NATIVE_IBUS")
    start_fcitx = start_input_method and not native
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
            *(["--inputmethod", str(trace) if trace.exists() else "/usr/bin/fcitx5"] if start_fcitx else []),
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
            return "org.kde.KWin " in names and (not start_fcitx or "org.fcitx.Fcitx5 " in names)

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
    parser.add_argument("--writer-fcitx", action="store_true",
                        help="test Writer with its KF6 backend and direct Fcitx module")
    parser.add_argument("apps", nargs="*", metavar="APP", help=", ".join(APPS))
    args = parser.parse_intermixed_args()
    if set(args.apps) - set(APPS):
        parser.error(f"expected one or more of {', '.join(APPS)}")
    if args.writer_fcitx and args.apps not in ([], ["writer"]):
        parser.error("--writer-fcitx is only for Writer")
    selected = args.apps or (("writer",) if args.writer_fcitx else APPS)
    home = Path.home()
    os.chdir(home)
    with private_session(args.logs) as kb:
        results = []
        for app in selected:
            try:
                results.append(test_app(app, args.logs, home, kb, writer_fcitx=args.writer_fcitx))
            except (OSError, RuntimeError, GLib.Error, sp.SubprocessError) as error:
                print(f"{app} ERROR {error}")
                results.append(False)
    print(f"{sum(results)}/{len(results)} apps completed without failures or unverified checks")
    return int(not all(results))


if __name__ == "__main__":
    raise SystemExit(main())
