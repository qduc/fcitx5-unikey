"""Run X11 clients against isolated Xvfb and KWin/Xwayland displays."""

import ctypes as c
import os
import select
import shutil
import subprocess as sp
import time
from contextlib import contextmanager
from pathlib import Path
from secrets import token_hex
from tempfile import TemporaryDirectory

from gi.repository import Gio, GLib

from apps import launch, stop, wait_for
from keyboard import Keyboard


class WindowAttributes(c.Structure):
    # XWindowAttributes from X11/Xlib.h.
    _fields_ = [
        ("x", c.c_int), ("y", c.c_int),
        ("width", c.c_int), ("height", c.c_int),
        ("border_width", c.c_int), ("depth", c.c_int),
        ("visual", c.c_void_p), ("root", c.c_ulong),
        ("window_class", c.c_int), ("bit_gravity", c.c_int),
        ("win_gravity", c.c_int), ("backing_store", c.c_int),
        ("backing_planes", c.c_ulong), ("backing_pixel", c.c_ulong),
        ("save_under", c.c_int), ("colormap", c.c_ulong),
        ("map_installed", c.c_int), ("map_state", c.c_int),
        ("all_event_masks", c.c_long), ("your_event_mask", c.c_long),
        ("do_not_propagate_mask", c.c_long), ("override_redirect", c.c_int),
        ("screen", c.c_void_p),
    ]


def bind(lib, name, result, *args):
    function = getattr(lib, name)
    function.restype, function.argtypes = result, args
    return function


class XKeyboard(Keyboard):
    def __init__(self, display):
        self.bus = Gio.bus_get_sync(Gio.BusType.SESSION)
        xlib = c.CDLL("libX11.so.6")
        xtst = c.CDLL("libXtst.so.6")
        pointer, window, integer = c.c_void_p, c.c_ulong, c.c_int
        open_display = bind(xlib, "XOpenDisplay", pointer, c.c_char_p)
        self.close_display = bind(xlib, "XCloseDisplay", integer, pointer)
        self.sync = bind(xlib, "XSync", integer, pointer, integer)
        self.root_window = bind(xlib, "XDefaultRootWindow", window, pointer)
        self.get_focus = bind(xlib, "XGetInputFocus", integer,
                              pointer, c.POINTER(window), c.POINTER(integer))
        self.set_focus = bind(xlib, "XSetInputFocus", integer,
                              pointer, window, integer, c.c_ulong)
        self.query_tree = bind(xlib, "XQueryTree", integer, pointer, window,
                               c.POINTER(window), c.POINTER(window),
                               c.POINTER(c.POINTER(window)), c.POINTER(c.c_uint))
        self.attributes = bind(xlib, "XGetWindowAttributes", integer,
                               pointer, window, c.POINTER(WindowAttributes))
        self.wm_hints = bind(xlib, "XGetWMHints", pointer, pointer, window)
        self.grab_server = bind(xlib, "XGrabServer", integer, pointer)
        self.ungrab_server = bind(xlib, "XUngrabServer", integer, pointer)
        self.free = bind(xlib, "XFree", integer, pointer)
        self.fake_key = bind(xtst, "XTestFakeKeyEvent", integer,
                             pointer, c.c_uint, integer, c.c_ulong)
        self.display = open_display(os.fsencode(display))
        if not self.display:
            raise RuntimeError(f"Cannot connect to private X server {display}")

    def close(self):
        self.close_display(self.display)

    def focus(self):
        """Give a mapped application window focus on the unmanaged display."""
        root = self.root_window(self.display)
        focused, revert = c.c_ulong(), c.c_int()
        # Keep the window list stable while inspecting it and setting focus.
        self.grab_server(self.display)
        try:
            self.get_focus(self.display, c.byref(focused), c.byref(revert))
            if focused.value not in (0, 1, root):  # None, PointerRoot, root window
                return True
            parent = c.c_ulong()
            children = c.POINTER(c.c_ulong)()
            count = c.c_uint()
            if not self.query_tree(self.display, root, c.byref(c.c_ulong()),
                                   c.byref(parent), c.byref(children), c.byref(count)):
                return False
            try:
                for window in reversed(children[:count.value]):
                    attributes = WindowAttributes()
                    if (not self.attributes(self.display, window, c.byref(attributes)) or
                            attributes.map_state != 2 or attributes.override_redirect):
                        continue
                    hints = self.wm_hints(self.display, window)
                    if hints:
                        self.free(hints)
                        self.set_focus(self.display, window, 1, 0)  # PointerRoot, CurrentTime
                        return True
                return False
            finally:
                if children:
                    self.free(children)
        finally:
            self.ungrab_server(self.display)
            self.sync(self.display, 0)

    def press(self, code, ctrl=False):
        if not self.focus():
            raise RuntimeError("No focused window on the private X display")
        events = [(29, True)] if ctrl else []
        events.extend([(code, True), (code, False)])
        if ctrl:
            events.append((29, False))
        for key, down in events:
            # Xorg's evdev mapping offsets Linux input codes by eight.
            if not self.fake_key(self.display, key + 8, down, 0):
                raise RuntimeError(f"XTest rejected Linux keycode {key}")
            self.sync(self.display, 0)
            time.sleep(self.key_delay)


def require_private_bus(bus):
    def parent(pid):
        return int(Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[1])

    manager = parent(bus.call_sync(
        "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "GetConnectionUnixProcessID", GLib.Variant("(s)", ("org.freedesktop.DBus",)),
        None, 0, 2000, None,
    )[0])
    ancestor = os.getppid()
    while ancestor > 1:
        if ancestor == manager:
            return
        ancestor = parent(ancestor)
    raise RuntimeError("Run the X11 input lab with a private dbus-run-session bus")


@contextmanager
def environment(variables):
    previous = {key: os.environ.get(key) for key in variables}
    try:
        for key, value in variables.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value
        yield
    finally:
        for key, value in previous.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value


@contextmanager
def x_server(logs, name, command):
    with TemporaryDirectory(prefix="xauth-", dir=os.environ["XDG_RUNTIME_DIR"]) as directory:
        auth = Path(directory) / "authority"
        auth.touch(mode=0o600)
        cookie = token_hex(16)

        def authorize(display):
            sp.run(["xauth", "-q", "-f", auth], input=f"add {display} . {cookie}\n",
                   text=True, check=True, timeout=3)

        # The server reads the cookie before choosing its display number. Add
        # the real display's entry for clients as soon as the server reports it.
        authorize(":0")
        env = os.environ.copy()
        env.pop("DISPLAY", None)
        env.pop("XAUTHORITY", None)
        # The virtual display uses Mesa's software renderer even on NVIDIA hosts.
        mesa = Path("/usr/share/glvnd/egl_vendor.d/50_mesa.json")
        if mesa.exists():
            env["__EGL_VENDOR_LIBRARY_FILENAMES"] = str(mesa)
        with (logs / f"{name}.log").open("wb") as log:
            process = sp.Popen([*command, "-displayfd", "1", "-auth", auth, "-nolisten", "tcp"],
                               stdout=sp.PIPE, stderr=log, start_new_session=True, env=env)
        try:
            # The server can write the number and its terminating newline
            # separately. Closing the pipe after the digits can kill Xwayland
            # with "Cannot write display number" before the first connection.
            deadline = time.monotonic() + 8
            number = b""
            while len(number) < 16 and not number.endswith(b"\n"):
                remaining = max(0, deadline - time.monotonic())
                if not select.select([process.stdout], [], [], remaining)[0]:
                    raise RuntimeError(f"{name} startup timed out. See {log.name}")
                chunk = os.read(process.stdout.fileno(), 16)
                if not chunk:
                    break
                number += chunk
            number = number.strip()
            if not number.isdigit():
                raise RuntimeError(f"{name} did not report a display. See {log.name}")
            display = ":" + number.decode("ascii")
            authorize(display)
            im = "ibus" if os.environ.get("NATIVE_IBUS") else "fcitx"
            with environment(dict(DISPLAY=display, XAUTHORITY=str(auth),
                                  WAYLAND_DISPLAY=None, WAYLAND_SOCKET=None,
                                  XDG_SESSION_TYPE="x11", GDK_BACKEND="x11",
                                  QT_QPA_PLATFORM="xcb", MOZ_ENABLE_WAYLAND="0",
                                  XMODIFIERS=f"@im={im}")):
                yield display
        finally:
            stop(process)
            process.stdout.close()


@contextmanager
def input_method(logs, kb):
    native = os.environ.get("NATIVE_IBUS")
    if native:
        if not getattr(kb, "ibus", None):
            runtime = os.environ["XDG_RUNTIME_DIR"]
            if os.environ.get("IBUS_ADDRESS") != f"unix:path={runtime}/bus":
                raise RuntimeError("Native IBus needs the input lab's private IBus daemon")
            import gi
            gi.require_version("IBus", "1.0")
            from gi.repository import IBus
            IBus.init()
            kb.ibus = IBus.Bus.new()
            wait_for(lambda: kb.ibus.is_connected() and kb.ibus.set_global_engine(native),
                     f"activation of {native} on private IBus")
        yield kb
        return

    trace = Path.home() / "trace-fcitx"
    daemon = launch(logs, "fcitx", [str(trace) if trace.exists() else "fcitx5"])
    try:
        def ready():
            if daemon.poll() is not None:
                raise RuntimeError(f"Fcitx exited. See {logs / 'fcitx.log'}")
            try:
                owner = kb.owner("org.fcitx.Fcitx5")
            except GLib.Error:
                return False
            if owner != daemon.pid:
                raise RuntimeError("Fcitx owner does not match the private process")
            return True

        wait_for(ready, "private X11 Fcitx")
        yield kb
    finally:
        stop(daemon)


@contextmanager
def private_x11(logs):
    require_private_bus(Gio.bus_get_sync(Gio.BusType.SESSION))
    xvfb = shutil.which(os.environ.get("XVFB") or "Xvfb")
    if not xvfb:
        raise RuntimeError("Native X11 needs Xvfb. Install it or set XVFB to its absolute path")
    with x_server(logs, "xvfb", [xvfb, "-screen", "0", "1024x768x24", "-noreset"]) as display:
        kb = XKeyboard(display)
        try:
            with input_method(logs, kb):
                yield kb
        finally:
            kb.close()


@contextmanager
def xwayland(logs, kb):
    require_private_bus(kb.bus)
    with x_server(logs, "xwayland", ["Xwayland", "-shm", "-noreset"]) as display:
        xkb = XKeyboard(display)
        xkb.ibus = getattr(kb, "ibus", None)
        try:
            with input_method(logs, xkb):
                yield xkb
        finally:
            xkb.close()
