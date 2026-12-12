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
WebKit. The preedit replacement case reproduces this independently of deletion.
The native Wayland transport can also fail immediate composition even when
individual deletion probes pass.
