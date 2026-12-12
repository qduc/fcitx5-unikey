"""Loopback-only editor for disposable browser and Electron profiles."""
import json
import os
import select
import shutil
import subprocess as sp
import sys
import threading
import time
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
from secrets import token_hex

from apps import launch, stop

HERE = Path(__file__).resolve().parent


def command(app, module, url):
    if app == "webkit":
        backend = "x11" if os.environ.get("LAB_DISPLAY") in ("x11", "xwayland") else "wayland"
        environment = [f"GDK_BACKEND={backend}"]
        if library_dir := os.environ.get("LAB_WEBKIT_LIBRARY_DIR"):
            library = Path(library_dir) / "libwebkit2gtk-4.1.so.0"
            if not library.is_absolute() or not library.is_file():
                raise RuntimeError("LAB_WEBKIT_LIBRARY_DIR must be absolute and contain libwebkit2gtk-4.1.so.0")
            environment.append(f"LD_LIBRARY_PATH={library.parent}")
        return ["env", *environment, sys.executable, "-Bu", HERE / "webkit.py", url]

    profile = Path.home() / f"{app}-{module}"
    profile.mkdir(exist_ok=True)
    if app == "firefox":
        prefs = {
            "browser.shell.checkDefaultBrowser": False,
            "browser.startup.homepage_override.mstone": "ignore",
            "browser.aboutwelcome.enabled": False,
            "network.proxy.type": 1,
            "network.proxy.http": "127.0.0.1",
            "network.proxy.http_port": 1,
            "network.proxy.share_proxy_settings": True,
            "network.proxy.no_proxies_on": "127.0.0.1",
        }
        if os.environ.get("FIREFOX_DISABLE_WAYLAND_VSYNC") == "1":
            prefs["widget.wayland.vsync.enabled"] = False
        (profile / "user.js").write_text("".join(
            f'user_pref("{k}", {json.dumps(v)});\n' for k, v in prefs.items()))
        return ["firefox", "--no-remote", "--profile", profile, url]

    flags = ["--disable-background-networking",
             "--proxy-server=http://127.0.0.1:1", "--password-store=basic",
             f"--user-data-dir={profile}"]
    if module == "wayland":
        flags += ["--ozone-platform=wayland", "--enable-wayland-ime", "--wayland-text-input-version=3"]
    else:
        flags += ["--ozone-platform=x11", "--gtk-version=3"]
    if app == "electron":
        return [os.environ["ELECTRON"], *flags, HERE / "electron.cjs", url]
    binary = shutil.which("chromium") or "google-chrome"
    return [binary, *flags, "--no-first-run", "--no-default-browser-check",
            "--disable-sync", url]


@contextmanager
def display(logs, app, module):
    if app in ("firefox", "webkit") or module == "wayland" or os.environ.get("DISPLAY"):
        yield
        return
    cookie = token_hex(16)
    auth = Path.home() / ".Xauthority"
    auth.touch(mode=0o600)
    sp.run(["xauth", "add", ":0", ".", cookie], check=True)
    # Avoid loading the NVIDIA EGL driver in a software-only virtual session.
    env = os.environ.copy()
    mesa = Path("/usr/share/glvnd/egl_vendor.d/50_mesa.json")
    if mesa.exists():
        env["__EGL_VENDOR_LIBRARY_FILENAMES"] = str(mesa)
    with (logs / f"{app}-{module}-xwayland.log").open("wb") as log:
        proc = sp.Popen(["Xwayland", "-shm", "-displayfd", "1", "-auth", auth,
                         "-nolisten", "tcp"], stdout=sp.PIPE, stderr=log,
                        start_new_session=True, env=env)
        try:
            if not select.select([proc.stdout], [], [], 5)[0]:
                raise RuntimeError("Xwayland startup timed out")
            number = proc.stdout.readline().decode().strip()
            if not number.isdigit():
                raise RuntimeError("Xwayland failed to start")
            os.environ["DISPLAY"] = ":" + number
            os.environ["GDK_BACKEND"] = "x11"
            sp.run(["xauth", "add", os.environ["DISPLAY"], ".", cookie], check=True)
            yield
        finally:
            os.environ.pop("DISPLAY", None)
            os.environ.pop("GDK_BACKEND", None)
            stop(proc)


@contextmanager
def browser(logs, app, module):
    path = "/" + token_hex(16)
    page = (HERE / "editor.html").read_bytes()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path != path:
                return self.send_error(404)
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.end_headers()
            self.wfile.write(page)

        def do_POST(self):
            if self.path != path:
                return self.send_error(404)
            server.report = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            # Pace updates here because Firefox can throttle page timers to 1 Hz.
            time.sleep(0.02)
            self.send_response(200)
            self.end_headers()
            self.wfile.write(json.dumps(server.trial).encode())

        def log_message(self, *args):
            pass

    with display(logs, app, module), HTTPServer(("127.0.0.1", 0), Handler) as server:
        server.report = {}
        server.trial = None
        url = f"http://127.0.0.1:{server.server_port}{path}"
        args = command(app, module, url)
        if (os.environ.get("TRACE_WAYLAND") == "1" and
                (app in ("firefox", "webkit") or module == "wayland")):
            args = ["env", "WAYLAND_DEBUG=client", *args]
        proc = launch(logs, f"{app}-{module}", args)
        thread = threading.Thread(target=server.serve_forever, args=(0.05,))
        thread.start()
        try:
            yield proc, server
        finally:
            server.shutdown()
            thread.join()
            stop(proc)
