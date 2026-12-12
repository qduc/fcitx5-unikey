"""Real GTK and Qt editors in disposable processes, controlled through pipes."""
import json
import os
import select
import shlex
import subprocess as sp
import sys
import threading
import time
from contextlib import contextmanager, suppress
from pathlib import Path


class Controller:
    """The same trial/report contract as the loopback web page."""

    def __init__(self, process):
        self.process = process
        self.report = {}
        self._trial = None

    @property
    def trial(self):
        return self._trial

    @trial.setter
    def trial(self, request):
        self._trial = request
        print(json.dumps(request), file=self.process.stdin, flush=True)

    def receive(self):
        for line in self.process.stdout:
            self.report = json.loads(line)


@contextmanager
def editor(logs, app, module):
    from apps import stop

    env = os.environ.copy()
    python = sys.executable
    if app == "qt5":
        python = env.get("LAB_QT5_PYTHON") or python
        if env.get("LAB_QT5_PATH"):
            env["PYTHONPATH"] = env["LAB_QT5_PATH"]
    if app.startswith("qt"):
        plugins = env.get(f"LAB_{app.upper()}_PLUGINS")
        if plugins:
            env["QT_PLUGIN_PATH"] = plugins
        env.setdefault("QT_QPA_PLATFORM", "wayland")
        if module == "wayland":
            env.pop("QT_IM_MODULE", None)
        else:
            env["QT_IM_MODULE"] = module
            if (module == "ibus" and not env.get("NATIVE_IBUS") and
                    env.get("LAB_QT_IBUS_PORTAL") == "1"):
                env["IBUS_USE_PORTAL"] = "1"
    else:
        env.setdefault("GDK_BACKEND", "wayland")
        if app == "gtk3" and module == "fcitx" and env.get("LAB_GTK3_MODULE_CACHE"):
            env["GTK_IM_MODULE_FILE"] = env["LAB_GTK3_MODULE_CACHE"]
        if app == "gtk4" and module == "fcitx" and env.get("LAB_GTK4_MODULE_PATH"):
            env["GTK_PATH"] = env["LAB_GTK4_MODULE_PATH"]
        if app == "gtk4" and env.get("LAB_GTK4_LIBRARY_DIR"):
            lib = Path(env["LAB_GTK4_LIBRARY_DIR"])
            if not lib.is_absolute() or not (lib / "libgtk-4.so.1").is_file():
                raise RuntimeError("LAB_GTK4_LIBRARY_DIR must contain libgtk-4.so.1")
            env["LD_LIBRARY_PATH"] = str(lib)
        if app == "gtk4" and env["GDK_BACKEND"] == "x11":
            env.update(GSK_RENDERER="cairo", GDK_DISABLE="gl")
    if env.get("TRACE_WAYLAND") == "1":
        env["WAYLAND_DEBUG"] = "client"

    argv = [python, "-Bu", Path(__file__).resolve(), app]
    if env.get("LAB_SANDBOX"):
        from sandbox import command
        argv, env = command(argv, env)
    with (logs / f"{app}-{module}.log").open("wb") as log:
        proc = sp.Popen(argv,
                        stdin=sp.PIPE, stdout=sp.PIPE, stderr=log, text=True,
                        start_new_session=True, env=env)
        controller = Controller(proc)
        reader = threading.Thread(target=controller.receive)
        reader.start()
        try:
            yield proc, controller
        finally:
            stop(proc)
            reader.join()
            with suppress(BrokenPipeError):
                proc.stdin.close()
            proc.stdout.close()


def loaded_library(name):
    # Distinguish an explicitly selected fix from a distro fallback.
    for line in Path("/proc/self/maps").read_text().splitlines():
        if "/" + name in line:
            return line.split(None, 5)[-1]
    return None


def check_runtime(app, module, runtime):
    """Fail the experiment if a requested toolkit or display fell back."""
    x11 = os.environ.get("LAB_DISPLAY") in ("x11", "xwayland")
    if app.startswith("qt"):
        platform = "xcb" if x11 else "wayland"
        plugins = os.environ.get(f"LAB_{app.upper()}_PLUGINS")
        if module == "wayland" and app == "qt6" and plugins:
            for directory in plugins.split(os.pathsep):
                plugin = Path(directory) / "platforms" / "libqwayland.so"
                if plugin.is_file():
                    loaded = runtime.get("platform_plugin")
                    if not loaded or not plugin.samefile(loaded):
                        raise RuntimeError(f"Expected Qt6 Wayland platform plugin {plugin}, got {loaded}")
                    break
        elif module != "wayland":
            plugin = runtime.get("plugin")
            if not plugin or (plugins and not Path(plugin).samefile(
                    Path(plugins.split(os.pathsep)[0]) / "platforminputcontexts" / Path(plugin).name)):
                raise RuntimeError(f"Unexpected {app} {module} plugin: {plugin}")
    else:
        # PyGObject may omit the Gdk prefix after loading the backend GIR.
        platform = "X11Display" if x11 else "WaylandDisplay"
        cache = os.environ.get("LAB_GTK3_MODULE_CACHE")
        if app == "gtk3" and module == "fcitx" and cache:
            # A private cache must name exactly one module. GTK can silently
            # fall back to the system module if the cache cannot be used.
            modules = [entry[0] for line in Path(cache).read_text().splitlines()
                       if len(entry := shlex.split(line, comments=True)) == 1]
            plugin = runtime.get("plugin")
            if len(modules) != 1 or not plugin or not Path(plugin).samefile(modules[0]):
                raise RuntimeError(f"Expected a single GTK3 module from {cache}, got {plugin}")
        if app == "gtk4":
            lib = os.environ.get("LAB_GTK4_LIBRARY_DIR")
            if lib and not Path(runtime["library"]).samefile(Path(lib) / "libgtk-4.so.1"):
                raise RuntimeError(f"Requested GTK library not loaded from {lib}")
            plugins = os.environ.get("LAB_GTK4_MODULE_PATH")
            if module == "fcitx" and plugins:
                plugin = runtime.get("plugin")
                if not plugin or not any(Path(plugin).samefile(candidate)
                                         for candidate in Path(plugins).glob("*/immodules/libim-fcitx5.so")):
                    raise RuntimeError(f"Requested GTK module not loaded from {plugins}")
    if runtime["platform"].removeprefix("Gdk") != platform:
        raise RuntimeError(f"Expected {platform}, got {runtime['platform']}")


class Reporter:
    """Read the toolkit's actual committed buffer separately from its IM preview."""

    def __init__(self):
        self.trial = None
        self.history = []
        self.widget = None
        self.preview = ""

    def preedit(self, widget, text):
        if self.widget is not widget or text == self.preview:
            return
        event = ("compositionend" if not text else
                 "compositionupdate" if self.preview else "compositionstart")
        self.preview = text
        self.record(event)

    def record(self, event="sample"):
        text, caret, selection, active = self.read()
        state = dict(text=text, cursor=caret, selection=selection, active=active,
                     preedit=self.preview)
        if event == "sample" and self.history and all(
                self.history[-1][k] == v for k, v in state.items()):
            return
        self.history.append(dict(state, event=event,
                                 ms=round(1000 * (time.monotonic() - self.start))))

    def tick(self):
        if select.select([sys.stdin], [], [], 0)[0]:
            line = sys.stdin.readline()
            if not line:
                raise SystemExit
            request = json.loads(line)
            self.trial = request["id"]
            self.start = time.monotonic()
            self.history = []
            self.preview = ""
            self.widget = None
            self.replace(request["field"], request["text"])
        if self.widget is not None:
            self.record()
            print(json.dumps(dict(trial=self.trial, states=self.history,
                                  runtime=self.runtime)), flush=True)
        return True


def gtk(version):
    import gi
    gi.require_version("Gtk", version)
    from gi.repository import GLib, Gtk

    class NativeGtk(Reporter):
        def __init__(self):
            super().__init__()
            self.window = Gtk.Window()
            self.window.set_default_size(720, 240)

        def replace(self, field, text):
            self.multiline = field == "textarea"
            widget = Gtk.TextView() if self.multiline else Gtk.Entry()
            if field == "password":
                widget.set_input_purpose(Gtk.InputPurpose.PASSWORD)
                widget.set_visibility(False)
            elif field == "sensitive":
                widget.set_input_hints(Gtk.InputHints.PRIVATE)
            if self.multiline:
                buf = widget.get_buffer()
                buf.set_text(text)
                buf.place_cursor(buf.get_end_iter())
            else:
                widget.set_text(text)
                widget.set_position(-1)
            if version == "3.0":
                child = self.window.get_child()
                if child:
                    self.window.remove(child)
                self.window.add(widget)
                self.window.show_all()
            else:
                self.window.set_child(widget)
            delegate = (widget.get_delegate() if version == "4.0" and not self.multiline
                        else widget)
            delegate.connect("preedit-changed", lambda _, value: self.preedit(widget, value))
            self.widget = widget
            if not self.window.get_visible() or not self.window.is_active():
                self.window.present()
            if not self.multiline:
                widget.grab_focus_without_selecting()
                widget.select_region(-1, -1)
                widget.set_position(-1)
            else:
                widget.grab_focus()
            self.runtime = dict(widget=type(widget).__name__,
                                library=loaded_library("libgtk-" + version[0] + ".so"),
                                plugin=loaded_library("libim-fcitx5.so") or loaded_library("im-fcitx5.so"),
                                version=f"{Gtk.get_major_version()}.{Gtk.get_minor_version()}.{Gtk.get_micro_version()}",
                                platform=type(widget.get_display()).__name__)

        def read(self):
            widget = self.widget
            if self.multiline:
                buf = widget.get_buffer()
                text = buf.get_text(*buf.get_bounds(), True)
                cursor = buf.get_iter_at_mark(buf.get_insert()).get_offset()
                selection = [it.get_offset() for it in buf.get_selection_bounds()]
            else:
                text = widget.get_text()
                cursor = widget.get_position()
                selection = list(widget.get_selection_bounds())
            focus = self.window.get_focus()
            active = self.window.is_active() and (focus is widget or
                                                  (focus and focus.is_ancestor(widget)))
            return text, cursor, selection, bool(active)

    window = NativeGtk()
    GLib.timeout_add(20, window.tick)
    GLib.MainLoop().run()


def qt(version):
    if version == "5":
        from PyQt5 import QtCore, QtGui, QtWidgets
    else:
        from PySide6 import QtCore, QtGui, QtWidgets

    application = QtWidgets.QApplication([])

    def codepoints(text, offset):
        return len(text.encode("utf-16-le")[:2 * offset].decode("utf-16-le"))

    class NativeQt(Reporter):
        def __init__(self):
            super().__init__()
            self.window = QtWidgets.QMainWindow()
            self.window.resize(720, 240)

        def replace(self, field, text):
            self.multiline = field == "textarea"
            base = QtWidgets.QPlainTextEdit if self.multiline else QtWidgets.QLineEdit
            reporter = self

            class Field(base):
                def inputMethodEvent(self, event):
                    super().inputMethodEvent(event)
                    reporter.preedit(self, event.preeditString())

            widget = Field()
            if field == "password":
                widget.setEchoMode(QtWidgets.QLineEdit.EchoMode.Password)
            elif field == "sensitive":
                widget.setInputMethodHints(QtCore.Qt.InputMethodHint.ImhSensitiveData)
            if self.multiline:
                widget.setPlainText(text)
                widget.moveCursor(QtGui.QTextCursor.MoveOperation.End)
            else:
                widget.setText(text)
                widget.setCursorPosition(len(text.encode("utf-16-le")) // 2)
            self.window.setCentralWidget(widget)
            self.widget = widget
            widget.show()
            self.window.show()
            widget.setFocus()
            if not self.multiline:
                widget.deselect()
            module = os.getenv("QT_IM_MODULE")
            plugin = "fcitx5" if module == "fcitx" else module
            self.runtime = dict(widget=base.__name__, version=QtCore.qVersion(),
                                plugin=loaded_library(f"lib{plugin}platforminputcontextplugin.so"),
                                platform=application.platformName())
            if version == "6" and self.runtime["platform"] == "wayland":
                self.runtime.update(platform_plugin=loaded_library("libqwayland.so"),
                                    wayland_client=loaded_library("libQt6WaylandClient.so"))

        def read(self):
            widget = self.widget
            if self.multiline:
                text = widget.toPlainText()
                position = widget.textCursor()
                caret = codepoints(text, position.position())
                anchor = codepoints(text, position.anchor())
            else:
                text = widget.text()
                caret = codepoints(text, widget.cursorPosition())
                anchor = caret
                if widget.hasSelectedText():
                    start = codepoints(text, widget.selectionStart())
                    anchor = start if start != caret else start + len(widget.selectedText())
            selection = sorted((anchor, caret)) if anchor != caret else []
            active = self.window.isActiveWindow() and widget.hasFocus()
            return text, caret, selection, active

    window = NativeQt()
    timer = QtCore.QTimer()
    timer.timeout.connect(window.tick)
    timer.start(20)
    application.exec()


if __name__ == "__main__":
    if sys.argv[1].startswith("qt"):
        qt(sys.argv[1][-1])
    else:
        gtk(sys.argv[1][-1] + ".0")
