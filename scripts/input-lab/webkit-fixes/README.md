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

## Editable focus changes

A page can move focus between two editable elements during one JavaScript
task. WebKitGTK 2.54.3 coalesces the blur and compares input method states
using the purpose and hints. Two fields with the same purpose and hints can
therefore share the old preedit and editing history. The public input method
context receives surrounding data for the second field but lacks an editable
identity and can miss all of the reset and focus notifications. A snapshot
change also occurs during ordinary typing or caret movement in a single field.
[Web process focus state](https://github.com/WebKit/WebKit/blob/webkitgtk-2.54.3/Source/WebKit/WebProcess/WebPage/glib/WebPageGLib.cpp#L333-L360)
[UI process focus filter](https://github.com/WebKit/WebKit/blob/webkitgtk-2.54.3/Source/WebKit/UIProcess/API/glib/InputMethodFilter.cpp#L91-L105)

Set `LAB_WEBKIT_ADAPTER=trace` to record input context focus, reset, preedit
and surrounding notifications in the WebKit client log with no typed text.
The preedit replacement case reproduces the problem independently of deletion.

```sh
LAB_WEBKIT_ADAPTER=trace scripts/test-input-lab.sh --vni --preedit --app webkit \
  --module fcitx --field input --operation preedit-after-field-replacement
```

[The proposed WebKit patch](webkitgtk-2.54.3-editable-focus.patch) gives each
editable focus session an internal identifier, retains it during same-task
refocus of the same editable, and resets the old context when the identifier
changes. It clears the old preedit without committing its text into the new
editable. It also schedules a fresh editor state and filters surrounding
updates by focus identifier. A delete still depends on the toolkit's delivery
and on the currency of the editor state within the focused editable.

The patch applies to the `webkitgtk-2.54.3` tag and the upstream IPC generator
accepts the two changed serialization schemas. A patched WebKit runtime has
yet to be built and exercised. To test a private build, use its library,
typelib and matching WebKit subprocesses and run the focused API fixture.
It requires no Fcitx or IBus daemon. Stock WebKitGTK 2.54.3 passes the
same-element check and fails the distinct-element check with a fresh snapshot
arriving before any lifecycle event.

```sh
git -C "$WEBKIT_SOURCE" apply --check "$PWD/scripts/input-lab/webkit-fixes/webkitgtk-2.54.3-editable-focus.patch"
git -C "$WEBKIT_SOURCE" apply "$PWD/scripts/input-lab/webkit-fixes/webkitgtk-2.54.3-editable-focus.patch"

PYTHONPATH="$PWD/scripts/browser:$PWD/scripts/input-lab" \
  dbus-run-session -- /usr/bin/python3 -B scripts/input-lab/webkit-fixes/test-gtk-context.py --editable-focus
```

## App-managed preedit

An application that owns editable focus changes can use
[the preedit context helper](owner_context.py) with the public WebKitGTK API.
Attach it once the view is realized. Before moving to a different editable,
observe composition events in the editor and call `detach_preedit(view)`
while the old editable still has focus. If there is an active draft, wait
for WebKit's `compositionend` event in that editable before changing focus.
Detaching requests an asynchronous cancellation, and waiting for the event
keeps it from reaching the next editable. Wait for the application's focus
action to complete, then call `attach_preedit(view)`. Detach before
unrealizing the view. The helper disables surrounding-text retrieval and
deletion because the public API does not identify the editable that produced
a snapshot.

The helper requires the application to coordinate the transition before focus
changes. The stock lab WebView and its browser fixture keep their existing
lifecycle. The isolated verification sends actual X11 keys through
GtkIMContextSimple. It checks an active composition in the first field, a
distinct new commit in the second, and the original text in the first.

```sh
PYTHONPATH="$PWD/scripts/browser:$PWD/scripts/input-lab" \
  dbus-run-session -- /usr/bin/python3 -B scripts/input-lab/webkit-fixes/test-gtk-context.py --app-preedit
```
