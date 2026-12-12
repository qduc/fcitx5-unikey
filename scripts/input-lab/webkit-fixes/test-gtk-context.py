#!/usr/bin/env python3
"""Exercise GTK input context signals in a real WebKit view."""

import argparse
import html
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path
from tempfile import TemporaryDirectory


def check_app_preedit(view, wait_for):
    from x11 import XKeyboard

    from owner_context import attach_preedit, detach_preedit

    def evaluate(script):
        evaluated = []
        view.evaluate_javascript(script, -1, None, None, None,
                                 lambda widget, result, *_args: evaluated.append(
                                     widget.evaluate_javascript_finish(result)))
        wait_for(lambda: evaluated, "application script completed")
        return evaluated[0]

    context = attach_preedit(view)
    events = []
    context.log = events.append
    view.load_html("""<!doctype html><meta charset=utf-8>
        <input id=first value=first>
        <input id=second value=second>
        <script>
        const first = document.getElementById('first');
        globalThis.oldDraftReceived = false;
        globalThis.oldDraftEnded = false;
        first.addEventListener('compositionupdate', event => {
            if (event.data === 'u6')
                globalThis.oldDraftReceived = true;
        });
        first.addEventListener('compositionend', () => {
            globalThis.oldDraftEnded = true;
        });
        first.focus();
        first.setSelectionRange(5, 5);
        </script>""", None)
    wait_for(lambda: not view.is_loading() and "focus-in" in events, "first editable focused")

    keyboard = XKeyboard(os.environ["DISPLAY"])
    try:
        def start_unicode():
            # XTest uses the Xorg offset of eight for evdev keycodes.
            for code, down in ((29, True), (42, True), (22, True), (22, False),
                               (42, False), (29, False)):
                assert keyboard.fake_key(keyboard.display, code + 8, down, 0)
            keyboard.sync(keyboard.display, 0)

        start_unicode()
        keyboard.press(7)  # 6, the first hex digit of the abandoned composition.
        wait_for(lambda: context.gtk.get_preedit_string()[0] == "u6", "old active preedit")
        wait_for(lambda: evaluate("oldDraftReceived").to_boolean(), "old draft in WebKit")
        print("PASS real active composition in the first field")

        detach_preedit(view)
        wait_for(lambda: evaluate("oldDraftEnded").to_boolean(), "WebKit ended the old draft")
        evaluate("""
            const second = document.getElementById('second');
            second.focus();
            second.setSelectionRange(6, 6);
            """)
        context = attach_preedit(view)
        commits = []
        context.gtk.connect("commit", lambda _gtk, text: commits.append(text))
        start_unicode()
        for key in (18, 10, 28):  # E, 9, Return.
            keyboard.press(key)
        wait_for(lambda: commits == ["é"], "new GTK commit")
        # Read both fields for the test assertions only. The adapter never
        # receives these values or uses them to choose the focus transition.
        wait_for(lambda: evaluate("document.getElementById('second').value").to_string() == "secondé",
                 "new WebKit commit")
        print("PASS the new field gets a distinct composition")
        assert evaluate("document.getElementById('first').value").to_string() == "first"
        print("PASS the old field keeps its committed text")
    finally:
        keyboard.close()


def client(check_editable_focus, app_preedit):
    import gi

    gi.require_version("Gdk", "3.0")
    gi.require_version("Gtk", "3.0")
    gi.require_version("WebKit2", "4.1")
    from gi.repository import GLib, Gtk, WebKit2

    from gtk_context import install

    def wait_for(check, description):
        deadline = time.monotonic() + 5
        loop = GLib.MainContext.default()
        while time.monotonic() < deadline:
            while loop.pending():
                loop.iteration(False)
            if check():
                return
            time.sleep(0.01)
        raise AssertionError(description)

    view = WebKit2.WebView.new_with_context(WebKit2.WebContext.new_ephemeral())
    context = None if app_preedit else install(view)
    window = Gtk.Window()
    window.add(view)
    window.show_all()
    view.grab_focus()

    def load(text, start, end, field_type="text"):
        view.load_html(f"""<!doctype html><meta charset=utf-8>
            <input type={field_type} id=field value="{html.escape(text)}">
            <script>
            const field = document.getElementById('field');
            field.focus();
            field.setSelectionRange({start}, {end});
            </script>""", None)

    def snapshot(text, cursor, anchor=None):
        return (text, len(text.encode("utf-8")), cursor, cursor if anchor is None else anchor)

    try:
        if app_preedit:
            check_app_preedit(view, wait_for)
            return

        if check_editable_focus:
            events = []
            context.log = events.append
            view.load_html("""<!doctype html><meta charset=utf-8>
                <input id=first value=first>
                <input id=second value=second>
                <script>
                const first = document.getElementById('first');
                first.focus();
                first.setSelectionRange(0, 0);
                </script>""", None)
            wait_for(lambda: context.surrounding == snapshot("first", 0), "first editable snapshot")
            events.clear()
            view.evaluate_javascript("""
                const field = document.getElementById('first');
                field.blur();
                field.focus();
                field.setSelectionRange(2, 2);
                """, -1, None, None, None, None)
            wait_for(lambda: context.surrounding == snapshot("first", 2), "refocused editable snapshot")
            focus_events = {"focus-in", "focus-out", "reset"}
            assert not focus_events.intersection(events), tuple(events)
            print("PASS same-task refocus keeps the input context")

            events.clear()
            view.evaluate_javascript("""
                const second = document.getElementById('second');
                second.focus();
                second.setSelectionRange(0, 0);
                """, -1, None, None, None, None)
            wait_for(lambda: context.surrounding == snapshot("second", 0), "second editable snapshot")
            lifecycle = [e for e in events if e in focus_events]
            assert lifecycle == ["reset", "focus-out", "focus-in"], tuple(events)
            assert events.index("focus-in") < events.index("notify-surrounding selection=False"), tuple(events)
            print("PASS editable replacement resets focus before sending a new snapshot")
            return

        for name, text, caret, before, offset, count, after, after_caret in (
            ("BMP deletion", "xế", 2, 4, -1, 1, "x", 1),
            ("negative offset across emoji", "x😀y", 4, 6, -3, 1, "😀y", 0),
            ("positive offset across emoji", "a😀b", 1, 1, 1, 1, "a😀", 5),
            ("emoji length", "ab😀z", 5, 7, -2, 2, "ab", 2),
        ):
            load(text, caret, caret)
            wait_for(lambda: context.surrounding == snapshot(text, before), f"{name}: first snapshot")
            assert context.gtk.delete_surrounding(offset, count), name
            wait_for(lambda: context.surrounding == snapshot(after, after_caret), f"{name}: edited snapshot")
            print(f"PASS {name}")

        load("selected", 0, 1)
        wait_for(lambda: context.surrounding == snapshot("selected", 0, 1), "selection snapshot")
        assert not context.gtk.delete_surrounding(0, 1)
        print("PASS selection rejects deletion")

        load("outside", 7, 7)
        wait_for(lambda: context.surrounding == snapshot("outside", 7), "range snapshot")
        assert not context.gtk.delete_surrounding(-8, 1)
        assert not context.gtk.delete_surrounding(-1, 2)
        print("PASS out-of-range deletion rejected")

        load("private", 7, 7, "password")
        wait_for(lambda: context.get_input_purpose() == WebKit2.InputPurpose.PASSWORD,
                 "password purpose")
        assert context.surrounding is None
        assert not context.gtk.delete_surrounding(-1, 1)
        print("PASS password rejects deletion")
    finally:
        window.destroy()


def main(check_editable_focus, app_preedit):
    from gi.repository import Gio

    from apps import stop, wait_for
    from x11 import XKeyboard, require_private_bus, x_server

    require_private_bus(Gio.bus_get_sync(Gio.BusType.SESSION))
    xvfb = shutil.which(os.environ.get("XVFB") or "Xvfb")
    if not xvfb:
        raise RuntimeError("Install Xvfb or set XVFB to its absolute path")
    args = [sys.executable, "-B", __file__, "--client"]
    if check_editable_focus:
        args.append("--editable-focus")
    if app_preedit:
        args.append("--app-preedit")

    with TemporaryDirectory(prefix="webkit-gtk-context-") as directory:
        os.environ.update(HOME=directory, XDG_RUNTIME_DIR=directory, XDG_CONFIG_HOME=directory,
                          XDG_CACHE_HOME=directory, XDG_DATA_HOME=directory)
        with x_server(Path(directory), "xvfb", [xvfb, "-screen", "0", "1024x768x24", "-noreset"]) as display:
            keyboard = XKeyboard(display)
            try:
                child = subprocess.Popen(
                    args,
                    env={**os.environ, "GTK_IM_MODULE": "gtk-im-context-simple",
                         "NO_AT_BRIDGE": "1", "GSETTINGS_BACKEND": "memory"},
                )
                try:
                    wait_for(lambda: child.poll() is not None or keyboard.focus(), "WebKit test window")
                    return child.wait(timeout=45)
                finally:
                    stop(child)
            finally:
                keyboard.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--editable-focus", action="store_true",
                      help="check editable focus transitions with the proposed WebKit patch")
    mode.add_argument("--app-preedit", action="store_true",
                      help="check preedit in an app that controls its editable focus transitions")
    parser.add_argument("--client", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.client:
        client(args.editable_focus, args.app_preedit)
    else:
        sys.exit(main(args.editable_focus, args.app_preedit))
