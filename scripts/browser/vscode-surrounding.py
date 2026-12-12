"""Test VS Code Wayland surrounding text using a private editor and input method."""

import argparse
from dataclasses import replace
from errno import ENOTEMPTY
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
from tempfile import TemporaryDirectory, mkdtemp
import time

import apps
from desktop_cases import BACKSPACE, END, cases


def configure(home, build, mode, composer):
    config = home / ".config/fcitx5"
    data = home / ".local/share/fcitx5"
    (config / "conf").mkdir(parents=True)
    (data / "addon").mkdir(parents=True)
    (data / "inputmethod").mkdir()
    shutil.copyfile(build / "src/unikey-addon.conf", data / "addon/unikey.conf")
    shutil.copyfile(build / "src/unikey.conf", data / "inputmethod/unikey.conf")
    (config / "config").write_text("[Hotkey]\nAltTriggerKeys=\n")
    (config / "profile").write_text(
        "[Groups/0]\nName=Default\nDefault Layout=us\nDefaultIM=unikey\n"
        "\n[Groups/0/Items/0]\nName=keyboard-us\n"
        "\n[Groups/0/Items/1]\nName=unikey\n"
        "\n[GroupOrder]\n0=Default\n"
    )
    input_method = "Telex" if composer == "telex" else "VNI"
    immediate = mode in ("stock", "immediate")
    options = (
        f"InputMethod={input_method}\nStandaloneVNI={composer == 'standalone-vni'}\n"
        f"ImmediateCommit={immediate}\nModifySurroundingText={mode != 'preedit'}\n"
        "SpellCheck=True\nAutoNonVnRestore=True\nMacro=False\nProcessWAtBegin=False\n"
    )
    if mode == "hybrid":
        options += "VSCodeSurroundingEditing=True\n"
    (config / "conf/unikey.conf").write_text(options)


def save_document(kb, document):
    modified = document.stat().st_mtime_ns
    kb.press(apps.KEYS["s"], ctrl=True)
    apps.wait_for(lambda: document.stat().st_mtime_ns != modified,
                  "VS Code to save the synthetic file", 5)
    return document.read_bytes().decode("utf-8")


def run_trial(kb, logs, home, trial, mode, edit_context, rapid):
    profile = home / trial.name
    profile.mkdir()
    document = profile / "test.txt"
    command = apps.app_command("code", profile, document, None)
    settings = profile / "vscode/User/settings.json"
    preferences = json.loads(settings.read_text())
    preferences["chat.disableAIFeatures"] = True
    if edit_context != "default":
        preferences["editor.editContext"] = edit_context == "on"
    settings.write_text(json.dumps(preferences) + "\n")
    initial = trial.seed or apps.READY
    document.write_text(initial, encoding="utf-8")
    sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
    code = apps.launch(logs, trial.name, ["env", "WAYLAND_DEBUG=client", *command])
    try:
        def ready():
            if code.poll() not in (0, None):
                raise RuntimeError(f"VS Code exited with status {code.returncode}")
            selected = apps.clipboard(kb, select_all=True)
            return selected.returncode == 0 and selected.stdout == initial

        apps.wait_for(ready, "VS Code to focus the synthetic file", 30)
        if not trial.seed:
            kb.press(BACKSPACE)
            if save_document(kb, document):
                raise RuntimeError("VS Code did not clear the initial marker")
        elif not trial.selected:
            kb.press(END)

        apps.switch_to_unikey()
        pid = kb.owner("org.fcitx.Fcitx5")
        addon = Path(os.environ["FCITX_ADDON_DIRS"].split(":")[0], "libunikey.so")
        if str(addon.resolve()) not in Path(f"/proc/{pid}/maps").read_text():
            raise RuntimeError("Fcitx did not load the requested UniKey addon")
        context = apps.debug_context(kb)
        if "frontend:wayland" not in context:
            raise RuntimeError(f"Expected a focused Wayland input context. Found {context}")

        trace = logs / f"{trial.name}.log"
        offset = trace.stat().st_size
        if rapid:
            # Compose or press Home at the usual speed. Send the arrows,
            # tone key and Space before the editor can report each move.
            apps.send_keys(kb, trial.keys[:1], trial.fast)
            delay = kb.key_delay
            try:
                kb.key_delay = 0.001
                apps.send_keys(kb, trial.keys[1:], True)
            finally:
                kb.key_delay = delay
        else:
            apps.send_keys(kb, trial.keys, trial.fast)
        boundary = None
        if trial.before_boundary:
            time.sleep(0.25)
            _, boundary = apps.observed_composition(
                apps.read_trace(trace, offset), trial.before_boundary
            )
            kb.press(apps.KEYS[" "])
        time.sleep(0.25)
        actual = save_document(kb, document)
        wire = apps.read_trace(trace, offset)
        carets = apps.observed_carets(wire, trial.carets) if trial.carets else None
        deletes = [line for line in wire if ".delete_surrounding_text(" in line]
        expected = (
            trial.fallback if mode in ("stock", "preedit") and trial.fallback else trial.expected
        )
        expected_boundary = "committed" if mode == "immediate" else "preedit"
        verified = None
        if trial.carets and mode == "hybrid":
            verified = apps.observed_vscode_retone(wire, trial.carets, expected)
        elif trial.carets and mode == "immediate":
            verified = bool(deletes)
        status = "unverified" if verified is False else "pass"
        if actual != expected or (trial.before_boundary and boundary != expected_boundary):
            status = "mismatch"
        return dict(
            case=trial.name, status=status, rewrite_verified=verified,
            actual=actual, expected=expected, boundary=boundary, carets=carets,
            context=context, expected_carets=trial.carets, deletes=deletes, wayland=wire,
        )
    finally:
        apps.stop(code, editor=True)


def trials(composer, rapid_navigation):
    for i in range(rapid_navigation or 1):
        for trial in cases(composer, False, writer_fcitx=True):
            if not rapid_navigation:
                yield trial
            elif trial.carets:
                yield replace(trial, name=f"{trial.name}-{i + 1}")


def run_session(logs, mode, composer, edit_context, rapid_navigation):
    home = Path.home()
    os.chdir(home)
    failures = 0
    with apps.private_session(logs) as kb, (logs / "code.jsonl").open(
            "w", encoding="utf-8", buffering=1) as report:
        for trial in trials(composer, rapid_navigation):
            try:
                result = run_trial(kb, logs, home, trial, mode, edit_context, rapid_navigation)
            except (RuntimeError, sp.SubprocessError) as error:
                result = dict(case=trial.name, status="error", error=str(error))
            failures += result["status"] != "pass"
            result.update(mode=mode, composer=composer, edit_context=edit_context)
            detail = result.get("error", repr(result.get("actual")))
            if result.get("deletes") and result.get("carets") is False:
                detail += " (surrounding snapshot differs)"
            print(trial.name, result["status"], detail, flush=True)
            print(json.dumps(result, ensure_ascii=False), file=report)
    return bool(failures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("stock", "preedit", "hybrid", "immediate"))
    parser.add_argument("--build-dir", type=Path, default=Path("build"))
    parser.add_argument("--composer", choices=("unikey-vni", "standalone-vni", "telex"),
                        default="unikey-vni")
    parser.add_argument("--edit-context", choices=("default", "on", "off"), default="default")
    parser.add_argument("--rapid-navigation", type=int, default=0, metavar="N",
                        help="Run only the three caret tests N times with 1 ms arrow events")
    parser.add_argument("--session-logs", type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.rapid_navigation < 0:
        parser.error("--rapid-navigation must be nonnegative")
    if args.session_logs is not None:
        runtime = Path(os.environ.get("XDG_RUNTIME_DIR", "/"))
        if runtime != Path.home() / "runtime" or not os.environ.get("DBUS_SESSION_BUS_ADDRESS"):
            parser.error("The worker requires the private desktop created by this script")
        return run_session(args.session_logs, args.mode, args.composer, args.edit_context,
                           args.rapid_navigation)
    build = args.build_dir.resolve()
    addon = build / "bin/libunikey.so"
    if not addon.is_file():
        parser.error(f"No UniKey addon at {addon}")
    logs = Path(mkdtemp(prefix="vscode-wayland.", dir=build))
    print(f"VS Code reports under {logs}", flush=True)
    (logs / "configuration.json").write_text(json.dumps({
        "addon": str(addon), "sha256": sha256(addon.read_bytes()).hexdigest(),
        "rapid_navigation": args.rapid_navigation,
        "mode": args.mode, "composer": args.composer, "edit_context": args.edit_context,
    }, indent=2) + "\n")
    library_dir = sp.check_output(
        ["pkg-config", "--variable=libdir", "Fcitx5Core"], text=True
    ).strip()
    profile = TemporaryDirectory(prefix="unikey-vscode-")
    try:
        home = Path(profile.name)
        runtime = home / "runtime"
        runtime.mkdir(mode=0o700)
        configure(home, build, args.mode, args.composer)
        env = {
            "PATH": "/usr/bin:/bin", "LANG": "C.UTF-8", "HOME": str(home),
            "XDG_RUNTIME_DIR": str(runtime), "LIBGL_ALWAYS_SOFTWARE": "1",
            "FCITX_ADDON_DIRS": f"{build}/bin:{library_dir}/fcitx5",
        }
        command = [
            "dbus-run-session", "--", sys.executable, "-Bu", str(Path(__file__).resolve()),
            args.mode, "--composer", args.composer, "--edit-context", args.edit_context,
            "--rapid-navigation", str(args.rapid_navigation), "--session-logs", str(logs),
        ]
        with (logs / "session.log").open("wb") as output:
            return sp.run(command, env=env, stderr=output).returncode
    finally:
        # VS Code helpers can finish writing after the private D-Bus session exits.
        deadline = time.monotonic() + 3
        while True:
            try:
                profile.cleanup()
                break
            except OSError as error:
                if error.errno != ENOTEMPTY or time.monotonic() >= deadline:
                    raise
                time.sleep(0.1)


if __name__ == "__main__":
    sys.exit(main())
