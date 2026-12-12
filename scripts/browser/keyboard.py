"""Send Linux keycodes to the test compositor via KWin EIS and libei."""

import ctypes as c
import select
import time

from gi.repository import Gio, GLib

P, I, U, T = c.c_void_p, c.c_int, c.c_uint, c.c_uint64
lib = c.CDLL("libei.so.1")


def bind(name, result, *args):
    fn = getattr(lib, "ei_" + name)
    fn.argtypes, fn.restype = args, result
    return fn


sender = bind("new_sender", P, P)
setup = bind("setup_backend_fd", I, P, I)
dispatch = bind("dispatch", None, P)
get_fd = bind("get_fd", I, P)
get_event = bind("get_event", P, P)
kind = bind("event_get_type", I, P)
seat = bind("event_get_seat", P, P)
device = bind("event_get_device", P, P)
subscribe = bind("seat_bind_capabilities", None, P, I, I)
release = bind("event_unref", P, P)
retain = bind("device_ref", P, P)
start = bind("device_start_emulating", None, P, U)
key = bind("device_keyboard_key", None, P, U, c.c_bool)
frame = bind("device_frame", None, P, T)


def key_events(code, ctrl=False, shift=False):
    """Linux keycodes for one physical key or chord, including releases."""
    modifiers = ([29] if ctrl else []) + ([42] if shift else [])
    for keycode in (*modifiers, code):
        yield keycode, 1
    for keycode in (code, *reversed(modifiers)):
        yield keycode, 0


class Keyboard:
    key_delay = 0.012

    def __init__(self, kwin_pid):
        self.bus = Gio.bus_get_sync(Gio.BusType.SESSION)
        if self.owner("org.kde.KWin") != kwin_pid:
            raise RuntimeError("Expected private session")
        reply, fds = self.bus.call_with_unix_fd_list_sync(
            "org.kde.KWin",
            "/org/kde/KWin/EIS/RemoteDesktop",
            "org.kde.KWin.EIS.RemoteDesktop",
            "connectToEIS",
            GLib.Variant("(i)", (1,)),
            None,
            0,
            3000,
            None,
        )
        self.ctx = sender(None)
        if setup(self.ctx, fds.get(reply[0])) < 0:
            raise RuntimeError("Cannot connect to KWin EIS")
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            dispatch(self.ctx)
            while event := get_event(self.ctx):
                try:
                    if kind(event) == 3:  # EI_EVENT_SEAT_ADDED
                        subscribe(seat(event), 4, 0)  # EI_DEVICE_CAP_KEYBOARD
                    if kind(event) == 8:  # EI_EVENT_DEVICE_RESUMED
                        self.dev = retain(device(event))
                        start(self.dev, 1)
                        return
                finally:
                    release(event)
            select.select([get_fd(self.ctx)], [], [], 0.2)
        raise RuntimeError("No virtual keyboard")

    def press(self, code, ctrl=False, shift=False):
        for k, down in key_events(code, ctrl, shift):
            key(self.dev, k, down)
            frame(self.dev, time.monotonic_ns() // 1000)
            dispatch(self.ctx)
            time.sleep(self.key_delay)

    def owner(self, name):
        return self.bus.call_sync(
            "org.freedesktop.DBus",
            "/org/freedesktop/DBus",
            "org.freedesktop.DBus",
            "GetConnectionUnixProcessID",
            GLib.Variant("(s)", (name,)),
            None,
            0,
            2000,
            None,
        )[0]
