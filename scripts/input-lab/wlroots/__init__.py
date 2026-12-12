"""Run native text-input-v3 clients under disposable headless Sway."""

import os
import select
import shlex
import subprocess as sp
import time
from contextlib import ExitStack, contextmanager
from pathlib import Path

from gi.repository import Gio, GLib

from apps import launch, stop, wait_for
from keyboard import Keyboard

SOURCE = Path(__file__).resolve().parent


class VirtualKeyboard:
    wayland_frontend = "wayland_v2"
    key_delay = 0.012
    owner = Keyboard.owner

    def __init__(self, process):
        self.process = process
        self.bus = Gio.bus_get_sync(Gio.BusType.SESSION)
        self.wait_for_ack()

    def wait_for_ack(self):
        output = self.process.stdout
        if not select.select([output], [], [], 3)[0] or output.readline() != "ready\n":
            raise RuntimeError("Virtual keyboard stopped responding. See keyboard.log.")

    def press(self, code, ctrl=False):
        events = [(code, 1), (code, 0)]
        if ctrl:
            events = [(29, 1), *events, (29, 0)]  # KEY_LEFTCTRL
        for key, down in events:
            print(key, down, file=self.process.stdin, flush=True)
            self.wait_for_ack()
            time.sleep(self.key_delay)


def build_keyboard(logs):
    protocol = SOURCE / "virtual-keyboard-unstable-v1.xml"
    header = logs / "virtual-keyboard-client.h"
    implementation = logs / "virtual-keyboard-protocol.c"
    executable = logs / "keyboard"
    sp.run(["wayland-scanner", "client-header", protocol, header], check=True)
    sp.run(["wayland-scanner", "private-code", protocol, implementation], check=True)
    flags = sp.check_output(
        ["pkg-config", "--cflags", "--libs", "wayland-client", "xkbcommon"], text=True,
    )
    sp.run(["cc", "-std=c11", "-Wall", "-Wextra", "-I", logs, SOURCE / "keyboard.c",
            implementation, *shlex.split(flags), "-o", executable], check=True)
    return executable


@contextmanager
def private_sway(logs):
    runtime = Path(os.environ["XDG_RUNTIME_DIR"]).resolve()
    if runtime != Path.home().resolve() or runtime.stat().st_mode & 0o077:
        raise RuntimeError("Sway requires the input lab's private HOME and runtime directory")
    if "WAYLAND_DISPLAY" in os.environ or "DISPLAY" in os.environ:
        raise RuntimeError("Sway requires a session with no inherited display")

    binary = os.environ.get("SWAY") or "sway"
    config = logs / "sway.conf"
    config.write_text("xwayland disable\noutput * resolution 1024x768\n", encoding="utf-8")
    keys = build_keyboard(logs)
    with (logs / "versions.txt").open("a") as output:
        sp.run([binary, "--version"], stdout=output, check=True)

    with ExitStack() as stack:
        sway = launch(logs, "sway", [
            "env", "WLR_BACKENDS=headless", "WLR_RENDERER=pixman", "WLR_HEADLESS_OUTPUTS=1",
            binary, "--debug", "--config", config,
        ])
        stack.callback(stop, sway)

        def display_ready():
            if sway.poll() is not None:
                raise RuntimeError("Headless Sway exited. See sway.log.")
            sockets = [path for path in runtime.glob("wayland-*") if path.is_socket()]
            if len(sockets) > 1:
                raise RuntimeError("Multiple Wayland sockets in the private runtime directory")
            if not sockets:
                return False
            os.environ["WAYLAND_DISPLAY"] = sockets[0].name
            return True

        wait_for(display_ready, "the private Sway Wayland socket")
        with (logs / "keyboard.log").open("wb") as error:
            process = stack.enter_context(sp.Popen(
                [keys], stdin=sp.PIPE, stdout=sp.PIPE, stderr=error,
                text=True, start_new_session=True,
            ))
        stack.callback(stop, process)
        keyboard = VirtualKeyboard(process)

        trace = Path.home() / "trace-fcitx"
        command = [str(trace) if trace.exists() else "fcitx5"]
        if os.environ.get("TRACE_WAYLAND") == "1":
            command = ["env", "WAYLAND_DEBUG=client", *command]
        fcitx = launch(logs, "fcitx", command)
        stack.callback(stop, fcitx)

        def fcitx_ready():
            if fcitx.poll() is not None:
                raise RuntimeError("Private Fcitx exited. See fcitx.log.")
            # Query the owner without activating a second daemon on the bus.
            try:
                return keyboard.owner("org.fcitx.Fcitx5") == fcitx.pid
            except GLib.Error:
                return False

        wait_for(fcitx_ready, "private Fcitx on Sway")
        yield keyboard
