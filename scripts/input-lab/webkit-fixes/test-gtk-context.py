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


def client(check_editable_focus):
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
    context = install(view)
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


def main(check_editable_focus):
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
    parser.add_argument("--editable-focus", action="store_true",
                        help="check editable focus transitions with the proposed WebKit patch")
    parser.add_argument("--client", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.client:
        client(args.editable_focus)
    else:
        sys.exit(main(args.editable_focus))
