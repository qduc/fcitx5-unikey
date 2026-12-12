"""Open the input lab's loopback editor in a disposable WebKitGTK view."""

import os
import sys
from pathlib import Path
from urllib.parse import urlsplit

import gi
from native import loaded_library

gi.require_version("Gdk", "3.0")
gi.require_version("Gtk", "3.0")
gi.require_version("WebKit2", "4.1")
from gi.repository import Gdk, Gtk, WebKit2


def main(url):
    address = urlsplit(url)
    if address.scheme != "http" or address.hostname != "127.0.0.1" or address.port is None:
        raise ValueError("The WebKitGTK fixture requires a loopback editor URL")

    version = f"{WebKit2.get_major_version()}.{WebKit2.get_minor_version()}.{WebKit2.get_micro_version()}"
    library = loaded_library("libwebkit2gtk-4.1.so")
    if library_dir := os.environ.get("LAB_WEBKIT_LIBRARY_DIR"):
        expected = Path(library_dir) / "libwebkit2gtk-4.1.so.0"
        if not library or not Path(library).samefile(expected):
            raise RuntimeError(f"Requested WebKitGTK library {expected}, loaded {library}")
    display = Gdk.Display.get_default().__gtype__.name
    print(f"WebKitGTK {version} via {display}")
    print(f"WebKitGTK library {library}")

    context = WebKit2.WebContext.new_ephemeral()
    proxy = WebKit2.NetworkProxySettings.new("http://127.0.0.1:1", ["127.0.0.1"])
    context.get_website_data_manager().set_network_proxy_settings(WebKit2.NetworkProxyMode.CUSTOM, proxy)
    view = WebKit2.WebView.new_with_context(context)
    adapter = os.environ.get("LAB_WEBKIT_ADAPTER")
    if adapter in ("1", "trace"):
        sys.path.insert(0, str(Path(__file__).with_name("webkit-fixes")))
        from gtk_context import install

        install(view, trace=adapter == "trace")
        print("Using the lab's WebKitGTK surrounding-delete adapter")
    window = Gtk.Window(title="WebKitGTK input lab")
    window.set_default_size(800, 600)
    window.add(view)
    window.connect("destroy", lambda _window: Gtk.main_quit())

    def restrict_navigation(_view, decision, kind):
        if kind == WebKit2.PolicyDecisionType.RESPONSE:
            return False
        if kind == WebKit2.PolicyDecisionType.NAVIGATION_ACTION:
            if decision.get_navigation_action().get_request().get_uri() == url:
                return False
        decision.ignore()
        return True

    failed = False

    def fail(message):
        nonlocal failed
        failed = True
        print(message, file=sys.stderr)
        Gtk.main_quit()
        return True

    view.connect("decide-policy", restrict_navigation)
    view.connect("load-failed", lambda _view, _event, _uri, error: fail(error.message))
    view.connect("web-process-terminated", lambda _view, reason: fail(reason.value_nick))
    window.show_all()
    view.grab_focus()
    view.load_uri(url)
    Gtk.main()
    return int(failed)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
