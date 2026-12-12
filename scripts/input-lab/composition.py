"""Exercise Telex and VNI through the checkout's Fcitx or IBus host."""

import json
import os
import re
import subprocess as sp
from pathlib import Path
from time import monotonic

from gi.repository import GLib

from apps import KEYS, wait_for
from samples import wait_for_settled_editor

CODES = {**KEYS, ",": 51, ".": 52, "Left": 105, "Right": 106,
         "ShiftLeft": 42, "ShiftRight": 54, "BackSpace": 14}
SHIFTED = {"M": KEYS["m"], "!": KEYS["1"], "?": 53}
CONTEXT = re.compile(
    r"^[ \t]*IC \[([^\]]+)\] program:(.*?) frontend:(\S+) "
    r"cap:(?:0x)?([a-fA-F0-9]+) focus:(?:1|true)$",
    re.MULTILINE | re.IGNORECASE,
)
SURROUNDING_TEXT = 0x40
PREEDIT = 0x2
URL = 0x1000
PRIVATE = (1 << 3) | (1 << 36)  # Fcitx Password and Sensitive
PROTECTED = ("password", "sensitive")
NATIVE = os.environ.get("NATIVE_IBUS")


def engine_trace(position):
    with Path(os.environ["UNIKEY_IBUS_LOG"]).open("rb") as log:
        log.seek(position)
        return re.findall(r"^unikey-ibus (\S+)$", log.read().decode(errors="replace"),
                          re.MULTILINE)


def active_engine(kb):
    if NATIVE:
        engine = kb.ibus.get_global_engine()
        return engine.get_name() if engine else None
    command = ["fcitx5-remote", "-n"]
    return sp.check_output(command, text=True, timeout=2).strip()


def focused_context(kb, module):
    if NATIVE:
        if active_engine(kb) != NATIVE:
            raise RuntimeError("Unexpected IBus engine")
        return dict(frontend="native-ibus", engine=NATIVE, surrounding=None)
    debug, = kb.bus.call_sync(
        "org.fcitx.Fcitx5", "/controller", "org.fcitx.Fcitx.Controller1",
        "DebugInfo", None, None, 0, 2000, None,
    ).unpack()
    contexts = CONTEXT.findall(debug)
    frontend = "dbus" if module == "fcitx" else module
    if module == "wayland":
        frontend = getattr(kb, "wayland_frontend", "wayland")
    if len(contexts) != 1 or contexts[0][2] != frontend:
        raise RuntimeError(f"Expected a single focused {frontend} context in DebugInfo: {debug}")
    context, program, frontend, flags = contexts[0]
    return dict(context=context, program=program, frontend=frontend,
                flags=hex(int(flags, 16)), surrounding=bool(int(flags, 16) & SURROUNDING_TEXT))


def wait_for_browser_keyboard(kb, states):
    # The browser window and the DOM can both report focus before keyboard
    # events reach this page. Probe an empty setup field, never a real trial.
    next_probe = monotonic()

    def received():
        nonlocal next_probe
        if any(s["event"] == "keyup" and s.get("key") == "ArrowRight" and s["active"]
               for s in states()):
            return True
        if monotonic() >= next_probe:
            kb.press(CODES["Right"])
            next_probe = monotonic() + 1
        return False

    wait_for(received, "Right key in the focused browser editor", 4)


def wait_for_activation(kb, module, *, app, empty_setup):
    probe_focus = empty_setup and not NATIVE and app in ("gtk3", "gtk4") and module == "fcitx"
    next_probe = monotonic()
    has_focus = False
    # The widget can acquire GUI focus before its input context is connected.
    # D-Bus frontends may also start each widget in keyboard-us.
    def activated():
        nonlocal next_probe, has_focus
        try:
            focused_context(kb, module)
        except RuntimeError:
            has_focus = False
            if probe_focus and monotonic() >= next_probe:
                # The D-Bus frontend can focus the context on the first key.
                # Right leaves the empty field intact. Give a pending connection
                # time to complete before probing again.
                kb.press(CODES["Right"])
                next_probe = monotonic() + 1
            return False
        has_focus = True
        if not NATIVE and active_engine(kb) != "unikey":
            sp.run(["fcitx5-remote", "-s", "unikey"], check=True, timeout=2)
        return active_engine(kb) == (NATIVE or "unikey")

    try:
        wait_for(activated, f"{module} focus and input method activation", 4)
    except RuntimeError as error:
        detail = "wrong active input method" if has_focus else "missing focused context"
        raise RuntimeError(f"{error} ({detail})") from error


def caret_position(state):
    if "preedit" in state or state["cursor"] is None:
        return state["cursor"]
    # DOM offsets use UTF-16. Keep the original observations in the log.
    prefix = state["text"].encode("utf-16-le")[:2 * state["cursor"]]
    return len(prefix.decode("utf-16-le", errors="replace"))


def run(kb, server, proc, app, module, field, out, args, repeat):
    configured = os.environ["VNI_IMMEDIATE_COMMIT"] == "True"
    preedit_app = os.environ.get("LAB_PREEDIT_APPLICATION")
    failed = False
    requested = set(args.operation or [])
    available = set()
    kb.key_delay = args.key_delay_ms / 1000

    def states():
        report = server.report
        return report["states"] if report.get("trial") == server.trial["id"] else []

    def select_engine(name):
        wait_for(lambda: kb.ibus.set_global_engine(name) and active_engine(kb) == name,
                 f"IBus engine {name}", 4)

    def prepare(text, *, switch=True, kind=field):
        if switch and not NATIVE:
            sp.run(["fcitx5-remote", "-s", "keyboard-us"], check=True, timeout=2)
        trial_id = server.trial["id"] + 1 if server.trial else 1
        server.trial = dict(id=trial_id, field=kind, text=text)

        def ready():
            if proc.poll() is not None:
                raise RuntimeError("editor exited")
            if hasattr(kb, "focus"):
                kb.focus()
            history = states()
            return (history and history[-1]["active"] and
                    history[-1]["text"] == text and caret_position(history[-1]) == len(text)
                    and not history[-1]["selection"])

        wait_for(ready, "editor focus and initial value", 10)
        if kind in PROTECTED:
            # A toolkit can disconnect the IM entirely. Never force it on.
            return
        if switch and not NATIVE:
            if (trial_id == 1 and not text and module == "fcitx" and
                    app in ("firefox", "chromium", "electron")):
                wait_for_browser_keyboard(kb, states)
            if text:
                kb.press(CODES["Left"])
                wait_for(lambda: caret_position(states()[-1]) == len(text) - 1,
                         "Left key to move the caret", 3)
                kb.press(CODES["Right"])
                wait_for(lambda: caret_position(states()[-1]) == len(text),
                         "Right key to restore the caret", 3)
        if NATIVE and switch and active_engine(kb) != NATIVE:
            select_engine(NATIVE)
        wait_for_activation(kb, module, app=app, empty_setup=switch and not text)
        if switch and app.startswith("gtk") and module == "fcitx":
            # GTK advertises surrounding text after a key reaches the connected
            # module. Right at the end cannot change the editor's contents.
            def negotiated():
                if focused_context(kb, module)["surrounding"]:
                    return True
                kb.press(CODES["Right"])
                return False
            wait_for(negotiated, "GTK Fcitx surrounding-text negotiation", 2)

    settle_times = []

    def settle():
        settle_times.append(wait_for_settled_editor(server))

    def press(keys):
        for key in keys:
            if key == "SelectAll":
                kb.press(KEYS["a"], ctrl=True)
            elif key == "SwitchIM":
                kb.press(KEYS[" "], ctrl=True)
            elif key == "SelectLeft":
                kb.press(CODES["Left"], shift=True)
            elif key in SHIFTED:
                kb.press(SHIFTED[key], shift=True)
            else:
                kb.press(CODES[key])

    def sample(text, cursor=None, *, checkpoint=False):
        settle()
        state = states()[-1]
        # Chromium renders ordinary spaces in contenteditable as NBSP where
        # HTML whitespace would otherwise collapse. Keep the raw text in the report.
        actual = state["text"]
        caret = caret_position(state)
        if state.get("preedit") and (immediate or not checkpoint):
            return False
        if state.get("preedit") and not immediate:
            actual = actual[:caret] + state["preedit"] + actual[caret:]
            caret += len(state["preedit"])
        if field == "contenteditable":
            actual = actual.replace("\N{NO-BREAK SPACE}", " ")
        if cursor is None:
            cursor = len(text)
        return actual == text and caret == cursor and not state["selection"]

    def write(operation, expected, result):
        nonlocal failed
        failed |= result["status"] in ("mismatch", "error")
        result.update(suite=args.method, composer=os.environ["VNI_COMPOSER"],
                      repeat=repeat, requested_repeats=args.repeat, key_delay_ms=args.key_delay_ms,
                      display=os.environ.get("LAB_DISPLAY") or
                      ("xwayland" if os.environ.get("DISPLAY") else "wayland"),
                      host="ibus" if NATIVE else "fcitx",
                      sandbox=os.environ.get("LAB_SANDBOX"),
                      app=app, module=module, field=field, operation=operation,
                      expected=expected, configured_immediate=configured)
        if preedit_app:
            result["preedit_application"] = preedit_app
        if settle_times:
            result["settle_ms"] = list(settle_times)
            settle_times.clear()
        print(json.dumps(result, ensure_ascii=False), file=out, flush=True)
        print(app, module, field, operation, result["status"], result.get("reason", ""))

    if field == "sensitive" and app == "gtk3":
        write("setup", None, dict(status="skipped", mode="protected",
                                  reason="GTK3 has no PRIVATE input hint"))
        return False

    try:
        if NATIVE:
            log = Path(os.environ["UNIKEY_IBUS_LOG"])
            offset = log.stat().st_size
        prepare("", kind="input" if field in PROTECTED else field)
        if app.startswith(("gtk", "qt")):
            from native import check_runtime
            check_runtime(app, module, server.report["runtime"])
        caps = focused_context(kb, module)
        if app.startswith("qt") and module == "fcitx" and not caps["surrounding"]:
            # The Qt plugin can wait for its first text change before
            # advertising surrounding text. Verify the initial edit as well.
            press("c ")
            settle()
            if states()[-1]["text"] != "c " or states()[-1]["preedit"]:
                raise RuntimeError("Qt did not commit the initial probe")
            caps = focused_context(kb, module)
        if NATIVE:
            press("c ")
            settle()
            trace = engine_trace(offset)
            if "mode=immediate" not in trace and "mode=preedit" not in trace:
                raise RuntimeError("No key delivery to the private IBus engine")
            caps.update(surrounding="surrounding=observed" in trace,
                        probe=trace)
        else:
            pid = kb.owner("org.fcitx.Fcitx5")
            directories = os.environ["FCITX_ADDON_DIRS"].split(":")
            addon = Path(directories[0]) / "libunikey.so"
            loaded = Path(f"/proc/{pid}/maps").read_text()
            if str(addon) not in loaded:
                raise RuntimeError(f"Checkout addon not loaded: {addon}")
            if module == "ibus" and len(directories) > 2:
                bridge = (Path(directories[1]) / "libibusfrontend.so").resolve()
                if str(bridge) not in loaded:
                    raise RuntimeError(f"Requested IBus frontend not loaded: {bridge}")
                caps["bridge"] = str(bridge)
    except (RuntimeError, OSError, ValueError, sp.SubprocessError, GLib.Error) as error:
        write("setup", None, dict(status="error", reason=str(error)))
        return True

    settle_times.clear()  # Discard setup probes.
    forced = preedit_app and not NATIVE and caps["program"] == preedit_app
    reedit = configured and caps["surrounding"] and not forced
    if NATIVE:
        hybrid = reedit and "policy=preedit-retone" in caps["probe"]
    else:
        # Predict the policy from the actual focused context. The DOM must
        # independently show preedit on new words and direct committed edits.
        flags = int(caps["flags"], 16)
        gtk_firefox = ((module == "fcitx" and caps["program"] in
                        ("org.mozilla.firefox", "firefox")) or
                       (module == "ibus" and caps["program"] in
                        ("gtk3-im:org.mozilla.firefox", "gtk3-im:firefox")))
        wayland_electron = module == "wayland" and caps["program"] in ("electron", "Electron")
        hybrid = reedit and (gtk_firefox or wayland_electron) and flags & PREEDIT and not flags & URL
    immediate = reedit and not hybrid
    mode = "preedit-retone" if hybrid else "immediate" if immediate else "preedit"

    if field in PROTECTED:
        acute, key = ("cas", "f") if args.method == "telex" else ("ca1", "2")
        for operation in ("private-existing", "private-selection", "private-typing", "private-exit"):
            available.add(operation)
            if requested and operation not in requested:
                continue
            state = dict(mode="protected", control_context=caps)
            try:
                # Verify the active engine on a normal field before crossing
                # the privacy boundary. Only disposable synthetic data is used.
                prepare("", kind="input")
                press(acute + " ")
                if not sample("cá "):
                    raise RuntimeError("ordinary composition control failed")
                if NATIVE:
                    offset = log.stat().st_size
                prepare("" if operation == "private-typing" else "má", switch=False)
                state["runtime"] = server.report["runtime"]
                try:
                    context = focused_context(kb, module)
                except RuntimeError:
                    context = None
                state["context"] = context
                if not NATIVE and context:
                    state["private_flag"] = bool(int(context["flags"], 16) & PRIVATE)
                ok = True
                if operation == "private-selection":
                    press(["SelectAll"])
                    settle()
                    ok = sorted(states()[-1]["selection"]) == [0, 2]
                if operation == "private-typing":
                    press(acute + " ")
                    ok = sample(acute + " ")
                    composed = any(s["event"] == "compositionstart" for s in states())
                    state["composition"] = composed
                    if field == "sensitive" and composed:
                        ok = sample("cá ")
                    elif composed:
                        ok = False
                elif operation == "private-exit":
                    press(["ShiftRight", "ShiftRight"])
                    ok = sample("má")
                    prepare("mẹ", switch=False, kind="input")
                    press(["ShiftRight", "ShiftRight"])
                    ok = sample("mẹ") and ok
                else:
                    press(key + " ")
                    prefix = "" if operation == "private-selection" else "má"
                    ok = sample(prefix + key + " ") and ok
                if NATIVE:
                    state["engine_trace"] = engine_trace(offset)
                elif operation != "private-exit":
                    try:
                        state["context_after"] = focused_context(kb, module)
                    except RuntimeError:
                        state["context_after"] = None
                # Keep field text, DOM events and key sequences out of the report.
                state["status"] = "pass" if ok else "mismatch"
            except (RuntimeError, OSError, ValueError, sp.SubprocessError, GLib.Error) as error:
                state.update(status="error", reason=str(error))
            write(operation, None, state)
        for missing in sorted(requested - available):
            write(missing, None, dict(status="error", reason="unknown protected-field operation"))
        return failed

    def trial(operation, expected, keys, *, initial="", navigation=False, final_cursor=None,
              checkpoints=(), selected=False, replacement=None, switch_on_replacement=False):
        available.add(operation)
        if requested and operation not in requested:
            return
        state = dict(context=caps, runtime=server.report["runtime"],
                     mode=mode,
                     expected_cursor=len(expected) if final_cursor is None else final_cursor,
                     keys=[key for sequence, *_ in checkpoints for key in sequence] + list(keys))
        if selected:
            state["keys"].insert(0, "SelectAll")
        if navigation and not reedit:
            write(operation, expected, dict(state, status="skipped",
                  reason="retoning committed text requires an enabled surrounding-text path"))
            return

        history = []
        try:
            if NATIVE:
                offset = log.stat().st_size
            prepare(initial)
            trial_caps = focused_context(kb, module)
            if NATIVE:
                trial_caps = caps
            state["context"] = trial_caps
            if configured and trial_caps["surrounding"] != caps["surrounding"]:
                raise RuntimeError("focused surrounding-text capability changed during suite")
            if preedit_app and trial_caps.get("program") != caps.get("program"):
                raise RuntimeError("focused program changed during preedit override trial")
            ok = True
            for keys_before_sample, *expected_sample in checkpoints:
                press(keys_before_sample)
                ok = sample(*expected_sample, checkpoint=True) and ok
            if selected:
                press(["SelectAll"])
                settle()
                ok = sorted(states()[-1]["selection"]) == [0, len(initial)] and ok
            if replacement is not None:
                history = states()
                if NATIVE and switch_on_replacement:
                    select_engine("fcitx5-unikey-vni")
                prepare(replacement, switch=switch_on_replacement)
                state["replacement_context"] = focused_context(kb, module)
            press(keys)
            ok = sample(expected, final_cursor) and ok
            state["active_im"] = active_engine(kb)
            if NATIVE:
                state["engine_trace"] = engine_trace(offset)
                if hybrid and (operation.startswith("retone-") or
                               (operation == "modifier-inside-word" and args.method == "vni")):
                    ok = "mode=immediate" in state["engine_trace"] and ok
            composing = any(event["event"] == "compositionstart" for event in states())
            if hybrid and (operation.startswith("retone-existing") or
                           operation in ("retone-before-suffix", "retone-unicode-prefix",
                                         "retone-multiline", "retone-after-field-replacement")):
                ok = not composing and ok
            if operation == "commit-boundary" or operation.startswith("restore-"):
                committed = any(event["event"] == "compositionend" for event in states())
                # The old field is gone when checking the second Shift gesture.
                preedit = not immediate and operation != "restore-after-field-replacement"
                ok = (composing and committed if preedit else not composing) and ok
            expected_im = "keyboard-us" if "SwitchIM" in keys else (NATIVE or "unikey")
            ok = ok and state["active_im"] == expected_im
            state.update(status="pass" if ok else "mismatch")
        except (RuntimeError, OSError, ValueError, sp.SubprocessError, GLib.Error) as error:
            state.update(status="error", reason=str(error))
        state.update(editor=states())
        if history:
            state["previous_editor"] = history
        write(operation, expected, state)

    if args.method == "telex":
        acute, second, shaped, closed = "cas", "f", "aas", "cans"
        hello, language, vietnam = "chaof", "tieengs", "vieetj"
    else:
        acute, second, shaped, closed = "ca1", "2", "a61", "can1"
        hello, language, vietnam = "chao2", "tie6ng1", "vie6t5"

    trial("retone-existing-word", "mà", second, initial="má", navigation=True)
    trial("retone-existing-after-navigation", "mà", second, initial="má", navigation=True,
          checkpoints=((["Left"], "má", 1), (["Right"], "má", 2)))
    trial("retone-before-suffix", "đầu mà cuối", second, initial="đầu má cuối", navigation=True,
          checkpoints=((["Left"] * 5, "đầu má cuối", 6),), final_cursor=6)
    if args.method == "telex":
        trial("modifier-inside-word", "máft", "f", initial="mát", navigation=True,
              checkpoints=((["Left"], "mát", 2),), final_cursor=3)
    else:
        trial("modifier-inside-word", "cán", "1", initial="can", navigation=True,
              checkpoints=((["Left"], "can", 2),), final_cursor=2)
    trial("retone-unicode-prefix", "giữ 🙂 mà", second, initial="giữ 🙂 má", navigation=True)
    if field == "textarea":
        trial("retone-multiline", "giữ\nmà", second, initial="giữ\nmá", navigation=True)
    if reedit:
        trial("commit-boundary", "cá ", " ", checkpoints=(("c", "c"), ("a", "ca"), (acute[-1], "cá")))
    else:
        trial("commit-boundary", "cá ", acute + " ")
    trial("repeat-tone", acute + " ", acute + acute[-1] + " ")
    trial("consecutive-modifiers", "cà ấ " * 5, f"{acute}{second} {shaped} " * 5)
    trial("shape-and-tone", "tiếng ", language + " ")
    trial("grave-tone", "chào ", hello + " ")
    trial("backspace-in-word", "cá ", [*closed, "BackSpace", " "])
    if "backspace-retone" in requested:
        trial("backspace-retone", "xin cà", [*"xin ", *closed, "BackSpace", second], navigation=True)
    if not NATIVE:
        if "switch-after-backspace" in requested:
            trial("switch-after-backspace", "xin cáb", ["BackSpace", "b", "SwitchIM"], initial="xin cá!")
        if "switch-after-tone" in requested:
            trial("switch-after-tone", "cán", [*acute, "n", "SwitchIM"])
    # A seed ending in a normal space can be visually collapsed in
    # contenteditable. Use visible punctuation for the native deletion.
    for name, seed, keys, text in (
            ("backspace-native-letter", "xin cá!", ["BackSpace", "b"], "xin cáb"),
            ("backspace-native-burst", "xin cá!!", ["BackSpace", "BackSpace", "b"], "xin cáb"),
            ("backspace-native-compose", "xin cá x", ["BackSpace", *acute, " "], "xin cá cá "),
            ("backspace-boundary-letter", "", [*"xin ", *acute, " ", "BackSpace", "b", " "],
             "xin cáb ")):
        if name in requested:
            trial(name, text, keys, initial=seed)
    trial("backspace-across-boundary", "xin c ", [*"xin ", *acute, " ", "BackSpace", "BackSpace", " "])
    trial("mixed-language", "linux xin chào, editor. ", f"linux xin {hello}, editor. ")
    if "shifted-punctuation" in requested:
        trial("shifted-punctuation", "cá! ấ? " * 3, f"{acute}! {shaped}? " * 3)
    trial("continuous-sentence", "xin chào tiếng việt. " * 3, f"xin {hello} {language} {vietnam}. " * 3)
    navigation_steps = ((acute, "cá"), (["Left"], "cá", 1), (["Right"], "cá", 2))
    trial("retone-after-navigation", "cà", second, navigation=True, checkpoints=navigation_steps)
    trial("retone-existing-after-ime-switch", "mà", second, navigation=True, replacement="má",
          switch_on_replacement=True, checkpoints=(*navigation_steps, (second, "cà")))
    literal = second if immediate else second + " "
    trial("replace-selection", literal, literal, initial="má", selected=True)
    if "replace-selection-word" in requested:
        trial("replace-selection-word", "ấ ", shaped + " ", initial="má", selected=True)
    if "replace-selection-continue" in requested:
        trial("replace-selection-continue", "ấ cá ", f"{shaped} {acute} ",
              initial="đầu má cuối", selected=True)
    if "replace-selection-consonant" in requested:
        # Telex s is both the start of this word and a tone key.
        keys = "sawcs " if args.method == "telex" else "sa8c1 "
        trial("replace-selection-consonant", "sắc ", keys, initial="má", selected=True)
    for name, first in (("restore-keystrokes", "ShiftLeft"), ("restore-right-shift", "ShiftRight")):
        trial(name, acute + " ", " ", checkpoints=(([*acute, first, "ShiftRight"], acute),))
    trial("restore-after-punctuation", "xin," + acute + " ", " ",
          checkpoints=(([*"xin,", *acute, "ShiftRight", "ShiftRight"], "xin," + acute),))
    if reedit:
        trial("restore-after-field-replacement", "mẹ", ["ShiftRight", "ShiftRight"],
              replacement="mẹ", checkpoints=((acute, "cá"),))
        trial("retone-after-field-replacement", "mà", second, replacement="má",
              checkpoints=((acute, "cá"),))
    if not immediate:
        trial("preedit-after-field-replacement", "máchào ", hello + " ", replacement="má",
              checkpoints=((acute, "cá"),))
        # A shortcut during the first word must not overtake its prefix.
        # Backspace here cancels the new letter, never the original á.
        for name, keys, expected, cursor in (
                ("capital-left-after-field-replacement", ["M", "Left"], "máM", 2),
                ("shift-left-after-field-replacement", ["m", "SelectLeft", "Left"], "mám", 2),
                ("capital-select-after-field-replacement", ["M", "SelectAll", "Right"], "máM", 3),
                ("left-after-field-replacement", ["m", "Left"], "mám", 2),
                ("backspace-after-field-replacement", ["m", "BackSpace", "Left"], "má", 1),
                ("select-after-field-replacement", ["m", "SelectLeft", "Right"], "mám", 3)):
            if name in requested:
                trial(name, expected, keys, replacement="má", final_cursor=cursor,
                      checkpoints=((acute, "cá"),))
    for missing in sorted(requested - available):
        write(missing, None, dict(status="error", reason="operation unavailable for this editor mode"))
    return failed
