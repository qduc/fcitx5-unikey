import argparse
import json
import os
import signal
import subprocess as sp
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

from keyboard import Keyboard

parser = argparse.ArgumentParser()
parser.add_argument("logs", type=Path)
parser.add_argument("browsers", nargs="*")
args = parser.parse_args()
if set(args.browsers) - {"chrome", "firefox"}:
    parser.error("expected chrome or firefox")
logs = args.logs
home = Path.home()
os.chdir(home)


def wait_for(check, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if check():
            return True
        time.sleep(0.05)
    return False


def launch(name, cmd, env=None):
    with (logs / (name + ".log")).open("wb") as out:
        return sp.Popen(
            cmd, stdout=out, stderr=sp.STDOUT, start_new_session=True, env=env
        )


def stop(proc):
    if proc.poll() is None:
        os.killpg(proc.pid, signal.SIGTERM)
        try:
            proc.wait(timeout=4)
        except sp.TimeoutExpired:
            os.killpg(proc.pid, signal.SIGKILL)
            proc.wait()


events = []


class Page(BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.end_headers()
        self.wfile.write(b"""<input autofocus><input value="m&aacute;"><input value="left ca end"><input value="m&aacute;"><script>
        // Serialize reports so an intermediate deletion cannot arrive last.
        let queue = Promise.resolve();
        for (const box of document.querySelectorAll('input')) {
          for (const type of ['focus','input','compositionstart','compositionend','keyup']) {
            box.addEventListener(type, e => {
              if (type === 'input' && box.value === 'test select') {
                setTimeout(() => box.select(), 15);
              }
              if (type === 'input' && box.value === 'test can') {
                setTimeout(() => box.setSelectionRange(7, 7), 30);
              }
              const body = JSON.stringify([type, box.value, box.selectionStart,
                                           e.isComposing, box.autofocus, box.selectionEnd]);
              queue = queue.then(() => fetch('/report', {method:'POST', body}));
            });
          }
        }
        </script>""")

    def do_POST(self):
        events.append(json.loads(self.rfile.read(int(self.headers["Content-Length"]))))
        self.send_response(204)
        self.end_headers()


def test(browser, url, kb):
    events.clear()
    if browser == "chrome":
        cmd = [
            "google-chrome",
            "--ozone-platform=wayland",
            "--enable-wayland-ime",
            "--wayland-text-input-version=3",
            "--no-first-run",
            "--no-default-browser-check",
            "--disable-background-networking",
            "--proxy-server=http://127.0.0.1:1",
            "--disable-sync",
            "--password-store=basic",
            "--user-data-dir=" + str(home / "chrome"),
            url,
        ]
    else:
        profile = home / "firefox"
        profile.mkdir()
        (profile / "user.js").write_text(
            'user_pref("browser.shell.checkDefaultBrowser", false);\nuser_pref("browser.startup.homepage_override.mstone","ignore");\n'
        )
        with (profile / "user.js").open("a") as prefs:
            # Keep Firefox's text input updates running without frame callbacks.
            if os.environ.get("FIREFOX_DISABLE_WAYLAND_VSYNC") == "1":
                print('user_pref("widget.wayland.vsync.enabled", false);', file=prefs)
            for k, v in {
                "network.proxy.type": 1,
                "network.proxy.http": "127.0.0.1",
                "network.proxy.http_port": 1,
                "network.proxy.no_proxies_on": "localhost,127.0.0.1,candy.localhost",
                "browser.urlbar.suggest.searches": False,
                "browser.search.suggest.enabled": False,
                "browser.newtabpage.enabled": False,
                "browser.aboutwelcome.enabled": False,
                "browser.urlbar.autoFill.stddevMultiplier": 0.0,
            }.items():
                print(f'user_pref("{k}", {json.dumps(v)});', file=prefs)
        cmd = ["firefox", "--no-remote", "--profile", str(profile), url]
    env = None
    if os.environ.get("TRACE_WAYLAND") == "1":
        env = {**os.environ, "WAYLAND_DEBUG": "client"}
    proc = launch(browser, cmd, env=env)
    try:
        if not wait_for(lambda: events, 15):
            raise RuntimeError(browser + " failed to focus")

        def switch(name):
            sp.run(["fcitx5-remote", "-s", name], check=True)
            if not wait_for(
                lambda: (
                    sp.check_output(["fcitx5-remote", "-n"]).decode().strip() == name
                ),
                3,
            ):
                raise RuntimeError("Cannot switch to " + name)

        def check(name, actual, expected):
            passed = actual == expected
            print(
                browser,
                name,
                "PASS" if passed else "FAIL",
                repr(actual),
                "expected",
                repr(expected),
            )
            results.append(passed)

        def press(code, ctrl=False):
            kb.press(code, ctrl)
            time.sleep(0.18)

        def copy():
            sp.run(["wl-copy", "--clear"], check=True)
            press(46, True)  # Ctrl+C
            return sp.run(
                ["wl-paste", "-n"], capture_output=True, timeout=2, check=False
            ).stdout.decode()

        def address(count=2):
            press(38, True)  # Ctrl+L
            press(
                30, True
            )  # Ctrl+A: repeated Ctrl+L can leave the caret at the end in Firefox.
            press(46)
            if count == 2:
                press(30)
            time.sleep(0.4)

        def visit_fixture(query=""):
            switch("keyboard-us")
            press(38, True)  # Ctrl+L
            target = url.replace("127.0.0.1", "candy.localhost") + query
            sp.run(["wl-copy", target], check=True)
            press(47, True)  # Ctrl+V
            n = len(events)
            press(28)
            if not wait_for(lambda: any(e[0] == "focus" for e in events[n:]), 6):
                raise RuntimeError("Could not focus the local history fixture")
            time.sleep(0.55)

        time.sleep(0.65)
        switch("keyboard-us")
        press(45)
        if not wait_for(lambda: any(e[1] == "x" for e in events), 2):
            raise RuntimeError("Keyboard control failed")
        press(14)
        switch("unikey")
        pid = kb.owner("org.fcitx.Fcitx5")
        module = os.environ["FCITX_ADDON_DIRS"].split(":")[0] + "/libunikey.so"
        if module not in Path(f"/proc/{pid}/maps").read_text():
            raise RuntimeError("Local addon not loaded")
        print(browser, "loaded", module)
        time.sleep(0.3)
        for code, expected in [(46, "c"), (30, "ca"), (2, "cá")]:
            press(code)
            check("committed input", (events[-1][1], events[-1][3]), (expected, False))
        press(105)  # Left
        press(106)  # Right
        press(3)
        check("re-edit", events[-1][1], "cà")
        # This word was in the document before the IME saw a single key.
        press(15)  # Tab
        press(107)  # End
        check("pre-existing word", events[-1][1:3] + events[-1][4:5], ["má", 2, False])
        press(3)
        check("re-edit pre-existing word", events[-1][1], "mà")
        press(15)  # Tab to an existing sentence.
        press(107)
        for _ in range(4):
            press(105)
        press(2)
        check("retone inside a sentence", events[-1][1], "left cá end")

        codes = dict(
            zip(
                "1234567890qwertyuiopasdfghjklzxcvbnm ",
                [*range(2, 12), *range(16, 26), *range(30, 39), *range(44, 51), 57],
            )
        )
        codes["<"] = 14  # Backspace
        codes[","] = 51
        codes["."] = 52

        def type_text(name, keys, expected, pause=0):
            press(30, True)
            press(14)
            start = len(events)
            for ch in keys:
                kb.press(codes[ch])
                time.sleep(pause)
            wait_for(lambda: len(events) > start and events[-1][1] == expected, 1)
            time.sleep(0.15)
            check(name, events[-1][1], expected)

        for pace in (0.08, 0.035, 0):
            type_text(
                f"continuous {pace}",
                "xin chao2 tie6ng1 vie6t5 " * 3,
                "xin chào tiếng việt " * 3,
                pace,
            )
        type_text("automatic selection", "test select", "test select", 0.04)
        type_text("before caret move", "test can", "test can", 0.05)
        press(2)
        check("caret moved without keys", events[-1][1:3], ["test cán", 7])
        type_text("backspace", "xin can1<2", "xin cà", 0.08)
        type_text(
            "mixed",
            "linux 2026, to6i ye6u tie6ng1 vie6t5. hello world",
            "linux 2026, tôi yêu tiếng việt. hello world",
            0.035,
        )
        repeats = int(os.environ.get("PASSAGE_REPEATS", "20"))
        type_text(
            "long passage",
            "xin chao2 tie6ng1 vie6t5 " * repeats,
            "xin chào tiếng việt " * repeats,
        )
        # A user selection is ordinary replacement, unlike an inline URL
        # suggestion. Check both the visible value and the final caret.
        press(15)
        press(30, True)
        check("selected field", events[-1][1:3] + events[-1][5:], ["má", 0, 2])
        press(3)
        check("selection replacement", events[-1][1:3], ["2", 1])
        visit_fixture()
        address()
        control = copy()
        prefix = 2 if control else 1
        if not control:
            press(1)
            address(prefix)
            control = copy()
        press(1)
        switch("unikey")
        address(prefix)
        actual = copy()
        if control:
            check("autocomplete after " + "ca"[:prefix], actual, control)
        else:
            print(browser, "INCONCLUSIVE: no autocomplete in keyboard-us control")
            results.append(False)
        press(1)
        address()
        press(2)
        press(30, True)  # Ctrl+A
        check("address", copy(), "cá")
        press(1)
        address()
        press(2)  # VNI acute
        press(3)  # Retone to grave, without leaving the address bar
        press(30, True)
        check("address retone", copy(), "cà")
        press(1)
        address()
        press(49)  # n, keeping the inline completion for candy.localhost
        press(2)
        press(30, True)
        check("address can1", copy(), "cán")
        press(1)
        press(38, True)
        press(30, True)
        for code in (45, 30, 2):  # xa1, no seeded completion
            press(code)
        press(30, True)
        check("address xa1", copy(), "xá")
        if browser == "firefox" and control:
            # Starting inside a page can reset the input context during Ctrl+L.
            press(1)
            visit_fixture("?focus=1")
            switch("unikey")
            address(prefix)
            check("autocomplete after Ctrl+L from page input", copy(), control)
    finally:
        (logs / (browser + ".json")).write_text(
            json.dumps(events, ensure_ascii=False, indent=2)
        )
        stop(proc)


results = []


def main():
    trace = home / "trace-fcitx"
    kwin = launch(
        "kwin",
        [
            "kwin_wayland",
            "--virtual",
            "--no-lockscreen",
            "--no-global-shortcuts",
            "--no-kactivities",
            "--socket",
            "unikey-test",
            "--inputmethod",
            str(trace) if trace.exists() else "/usr/bin/fcitx5",
        ],
    )
    try:
        os.environ.update(
            WAYLAND_DISPLAY="unikey-test",
            MOZ_ENABLE_WAYLAND="1",
            GTK_IM_MODULE="wayland",
        )

        def ready():
            services = sp.check_output(
                ["busctl", "--user", "--no-pager", "--acquired", "list"], text=True
            )
            return all(
                name in services for name in ["org.kde.KWin ", "org.fcitx.Fcitx5 "]
            )

        if not wait_for(ready):
            raise RuntimeError("Fcitx not ready")
        kb = Keyboard(kwin.pid)
        with HTTPServer(("127.0.0.1", 0), Page) as server:
            threading.Thread(target=server.serve_forever, daemon=True).start()
            for browser in args.browsers or ["chrome", "firefox"]:
                try:
                    test(browser, f"http://127.0.0.1:{server.server_port}/", kb)
                except (OSError, RuntimeError, sp.SubprocessError) as error:
                    import traceback

                    traceback.print_exc()
                    print(browser, "ERROR", error)
                    results.append(False)
            server.shutdown()
    finally:
        stop(kwin)
    print(f"{sum(results)}/{len(results)} checks passed")
    return int(not results or not all(results))


sys.exit(main())
