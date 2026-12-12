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
editable. When a page replaces the old element entirely, WebCore also
discards its detached composition node without changing the new selection.
It schedules a fresh editor state and filters surrounding updates by focus
identifier. A delete still depends on the toolkit's delivery and on the
currency of the editor state within the focused editable.

### Build and test in a private prefix

Use the [WebKitGTK 2.54.3 source release](https://webkitgtk.org/releases/webkitgtk-2.54.3.tar.xz)
with the usual WebKitGTK build tools and development libraries. Set
`WEBKIT_SOURCE` to the absolute path of the extracted source and
`WEBKIT_BUILD` to a new build directory. The GTK release tarball omits the
WPE client, so skip that file's patch when using the tarball. From a Git
checkout of the full `webkitgtk-2.54.3` tag, apply the full patch with
`git apply`.

The X11 recipe below disables libdrm. The 2.54.3 release still references
libdrm-only functions in the graphics diagnostics and DMA-BUF renderer with
that option. Apply the separate [no-libdrm build fix](webkitgtk-2.54.3-no-libdrm-build.patch)
for this configuration.

```sh
awk '/^diff --git/ { include = ($0 !~ /\/wpe\/WPEWebView\.cpp$/) } include' \
  scripts/input-lab/webkit-fixes/webkitgtk-2.54.3-editable-focus.patch |
  patch -d "$WEBKIT_SOURCE" -p1 --forward
patch -d "$WEBKIT_SOURCE" -p1 --forward \
  < scripts/input-lab/webkit-fixes/webkitgtk-2.54.3-no-libdrm-build.patch

CC=clang CXX=clang++ cmake -S "$WEBKIT_SOURCE" -B "$WEBKIT_BUILD" -G Ninja \
  -DCMAKE_INSTALL_PREFIX="$WEBKIT_BUILD/prefix" -DCMAKE_INSTALL_LIBDIR=lib \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG" \
  -DCMAKE_C_FLAGS_RELEASE="-O1 -DNDEBUG" -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld \
  -DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=lld -DCMAKE_MODULE_LINKER_FLAGS=-fuse-ld=lld \
  -DPORT=GTK -DUSE_GTK4=OFF -DENABLE_INTROSPECTION=OFF \
  -DENABLE_DOCUMENTATION=OFF -DENABLE_WAYLAND_TARGET=OFF -DENABLE_MINIBROWSER=OFF \
  -DUSE_GSTREAMER=OFF -DENABLE_VIDEO=OFF -DENABLE_WEB_AUDIO=OFF \
  -DENABLE_WEB_RTC=OFF -DENABLE_WEB_CODECS=OFF -DENABLE_WEBGL=OFF \
  -DUSE_SYSTEM_SYSPROF_CAPTURE=OFF -DUSE_LIBHYPHEN=OFF -DUSE_LIBSECRET=OFF \
  -DUSE_LIBBACKTRACE=OFF -DUSE_SKIA_OPENTYPE_SVG=OFF -DUSE_GBM=OFF -DUSE_LIBDRM=OFF \
  -DUSE_JPEGXL=OFF -DUSE_AVIF=OFF -DENABLE_XSLT=OFF -DENABLE_SPELLCHECK=OFF \
  -DENABLE_SPEECH_SYNTHESIS=OFF -DUSE_WPE_RENDERER=OFF -DENABLE_GAMEPAD=OFF
cmake --build "$WEBKIT_BUILD" --parallel 6
cmake --install "$WEBKIT_BUILD"
```

The optional features disabled here reduce dependencies for the X11 test.
You can supply development packages and generator tools from a private
prefix through CMake, pkg-config and the compiler's search paths. The
layout above installs the instrumented library and its matching WebKit
subprocesses under `$WEBKIT_BUILD/prefix`. The patch leaves the public
WebKitGTK API unchanged, so the test can use the stock 2.54.3 WebKit2 4.1
typelib. In the isolated X11 test, the patched GTK3 runtime passed both
focus checks. Stock WebKitGTK 2.54.3 passed the same-element check and
failed the distinct-element check with a fresh snapshot arriving before any
lifecycle event. This private runtime was built and tested with GTK3/X11.

```sh
LD_LIBRARY_PATH="$WEBKIT_BUILD/prefix/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
PYTHONPATH="$PWD/scripts/browser:$PWD/scripts/input-lab" \
  dbus-run-session -- /usr/bin/python3 -B scripts/input-lab/webkit-fixes/test-gtk-context.py --editable-focus
```

To use the same runtime in the input lab, set `LAB_WEBKIT_LIBRARY_DIR` to
the absolute directory containing the private `libwebkit2gtk-4.1.so.0`.
The launcher applies the library search path only to the WebKit client.
`versions.txt` records the requested directory, and the WebKit client log
records the loaded library. The client exits if another library was loaded.

```sh
LAB_WEBKIT_LIBRARY_DIR="$WEBKIT_BUILD/prefix/lib" \
  scripts/test-input-lab.sh --vni --preedit --app webkit --display x11 \
  --module fcitx --field input --field textarea --field contenteditable \
  --operation preedit-after-field-replacement
```

With the stock GTK input context, the patched runtime passed preedit field
replacement in all three field types through both Fcitx GTK and native IBus
GTK. Stock WebKitGTK failed all three with each host. Use `VNI_HOST=ibus`
and `--module ibus` for the native IBus trial.

With the adapter enabled, the patched runtime also passed the twelve
immediate tests with each host. These cover retoning after field replacement
and caret navigation, retoning before a suffix, and discarding restoration
history on field replacement. In some Fcitx runs the first field did not
advertise surrounding text by the lab's initial capability check. Those
immediate cases were unavailable in that run and were exercised in a
separate run after capability negotiation.

```sh
LAB_WEBKIT_LIBRARY_DIR="$WEBKIT_BUILD/prefix/lib" LAB_WEBKIT_ADAPTER=1 \
  scripts/test-input-lab.sh --vni --app webkit --display x11 --module fcitx \
  --field input --field textarea --field contenteditable \
  --operation restore-after-field-replacement --operation retone-after-field-replacement \
  --operation retone-existing-after-navigation --operation retone-before-suffix
```

For native IBus, set `VNI_HOST=ibus` and use `--module ibus --ibus-immediate`.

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
The same assertions passed with Vietnamese VNI preedit through private
Fcitx and native IBus daemons, using `cá` in the first field and committing
`chào ` in the second.

```sh
PYTHONPATH="$PWD/scripts/browser:$PWD/scripts/input-lab" \
  dbus-run-session -- /usr/bin/python3 -B scripts/input-lab/webkit-fixes/test-gtk-context.py --app-preedit
```
