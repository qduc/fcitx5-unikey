# Experimental WebKitGTK surrounding-text adapter

The lab normally uses WebKitGTK's built-in GTK3 input context. WebKitGTK
2.54.3 forwards preedit, commits, and surrounding-text retrieval from GTK,
but its GTK wrapper omits the `delete-surrounding` signal. The optional lab
adapter connects that signal to the public `WebKitInputMethodContext` API.
The WebKit engine, GTK input module, and loopback DOM fixture stay the same.
[WebKitGTK 2.54.3 GTK input context](https://github.com/WebKit/WebKit/blob/webkitgtk-2.54.3/Source/WebKit/UIProcess/API/gtk/WebKitInputMethodContextImplGtk.cpp#L109-L130)

Compare deletion probes over the native Wayland, Fcitx GTK and IBus GTK paths.

```sh
scripts/test-input-lab.sh --app webkit --field input --module wayland --module fcitx --module ibus
LAB_WEBKIT_ADAPTER=1 scripts/test-input-lab.sh --app webkit --field input --module wayland --module fcitx --module ibus
```

The adapter converts the GTK deletion range from Unicode characters to UTF-16
using the current WebKit snapshot. Its isolated regression opens WebKit under
Xvfb, requests deletion through GTK and checks the resulting WebKit snapshots.
It covers BMP text, ranges crossing or containing an emoji, selections,
out-of-range requests and password fields. Use system Python with GTK3 and
WebKitGTK 4.1 introspection and put Xvfb on the path or set `XVFB`.
[WebKit deletion signal](https://webkitgtk.org/reference/webkit2gtk/stable/signal.InputMethodContext.delete-surrounding.html)

```sh
PYTHONPATH="$PWD/scripts/browser:$PWD/scripts/input-lab" \
  dbus-run-session -- /usr/bin/python3 -B scripts/input-lab/webkit-fixes/test-gtk-context.py
```

Use real caret navigation to verify that the client supplies a fresh snapshot
before replacing a previously committed tone.

```sh
LAB_WEBKIT_ADAPTER=1 scripts/test-input-lab.sh --vni --app webkit --module fcitx --module ibus \
  --field input --operation retone-existing-after-navigation --operation retone-before-suffix
LAB_WEBKIT_ADAPTER=1 VNI_HOST=ibus scripts/test-input-lab.sh --vni --ibus-immediate --app webkit \
  --field input --operation retone-existing-after-navigation --operation retone-before-suffix
```

The adapter is confined to the lab. A same-tick replacement of a focused
editable can still preserve an old composition or surrounding snapshot in
WebKit. Set `LAB_WEBKIT_ADAPTER=trace` to record input context focus, reset,
preedit and surrounding notifications in the WebKit client log with no typed
text. The preedit replacement case reproduces the missed focus independently
of deletion.

```sh
LAB_WEBKIT_ADAPTER=trace scripts/test-input-lab.sh --vni --preedit --app webkit \
  --module fcitx --field input --operation preedit-after-field-replacement
```
