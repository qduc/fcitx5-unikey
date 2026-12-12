"""Disposable native editor. Observe actual text independently of Fcitx."""
import json
import sys
from pathlib import Path

import gi

gi.require_version("Gtk", sys.argv[1])
from gi.repository import GLib, Gtk

version = ".".join(map(str, (Gtk.get_major_version(), Gtk.get_minor_version(),
                             Gtk.get_micro_version())))
Path("gtk-version").write_text(version)
window = Gtk.Window()
entry = Gtk.Entry()
if Gtk.get_major_version() == 3:
    window.add(entry)
    window.show_all()
else:
    window.set_child(entry)
window.present()
entry.grab_focus()
entry.set_text("xế")
entry.set_position(-1)
history = []


def observe():
    state = dict(text=entry.get_text(), cursor=entry.get_position(),
                 selection=entry.get_selection_bounds(), active=window.is_active())
    if not history or state != history[-1]:
        history.append(state)
        tmp = Path("editor.tmp")
        tmp.write_text(json.dumps(history, ensure_ascii=False))
        tmp.replace("editor.json")
    return True


entry.connect("changed", lambda _: observe())
GLib.timeout_add(15, observe)
GLib.MainLoop().run()
