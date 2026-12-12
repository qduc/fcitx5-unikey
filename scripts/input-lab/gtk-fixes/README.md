# GTK 4 private fields on Wayland

GTK 4.24.2 defines `GTK_INPUT_HINT_PRIVATE` to request that an input method
avoid updating personalized data. The Wayland input context drops that hint
when it sends the content type. The patch maps it to the text-input-v3
`sensitive_data` bit, which tells the input method that typed text should not
be stored. The field keeps its existing input purpose and visibility.
[GTK input hints](https://gnome.pages.gitlab.gnome.org/gtk/gtk4/flags.InputHints.html)
[Wayland text-input-v3](https://wayland.app/protocols/text-input-unstable-v3#zwp_text_input_v3:enum:content_hint)

## Build a local GTK library

Run from the checkout root with a C compiler, Meson 1.8 or newer, Ninja, and
the GTK 4.24.2 build dependencies for Wayland and X11. The X11 backend
provides symbols used by the distro's GTK input modules when GTK loads them.
The tested configuration used
the Fedora 45 GTK 4.24.2 runtime and installed typelibs. The additional
development packages used by the build were `graphene-devel`,
`wayland-protocols-devel`, `libdrm-devel`, `libjpeg-turbo-devel`,
`libtiff-devel`, `libwebp-devel`, and `liblerc-devel`. The `libtiff-4`
pkg-config file on Fedora requires `libwebp` and `Lerc`.

```sh
gtk_work="$PWD/build/gtk-private-repro"
gtk_fix="$PWD/scripts/input-lab/gtk-fixes"
mkdir -p "$gtk_work"
curl -fL https://download.gnome.org/sources/gtk/4.24/gtk-4.24.2.tar.xz \
  -o "$gtk_work/gtk-4.24.2.tar.xz"
(cd "$gtk_work" && sha256sum -c <<'SUMS'
05561abc25d1b1400136bf79ab68830cb4b053d1922ae97e551b3f19755bf3cb  gtk-4.24.2.tar.xz
SUMS
)
tar -xJf "$gtk_work/gtk-4.24.2.tar.xz" -C "$gtk_work"
patch -d "$gtk_work/gtk-4.24.2" -p1 --fuzz=0 \
  < "$gtk_fix/gtk-4.24.2-wayland-private-hint.patch"
meson setup "$gtk_work/build" "$gtk_work/gtk-4.24.2" \
  --prefix=/usr --buildtype=plain -Dwayland-backend=true -Dx11-backend=true \
  -Dintrospection=disabled -Dmedia-gstreamer=disabled -Dvulkan=disabled \
  -Dprint-cups=disabled -Dbuild-demos=false -Dbuild-testsuite=false \
  -Dbuild-examples=false -Dbuild-tests=false
ninja -C "$gtk_work/build" gtk/libgtk-4.so.1.2400.2
```

## Exercise protected fields

The lab launches the GTK4 client with the build-tree library. The testing
compositor and Fcitx use their existing libraries. Run the same command with
an empty `LAB_GTK4_LIBRARY_DIR` for a stock GTK comparison.

```sh
LAB_GTK4_LIBRARY_DIR="$gtk_work/build/gtk" TRACE_WAYLAND=1 \
  scripts/test-input-lab.sh --vni --gtk 4.0 --field sensitive \
  --field password --module wayland
```

On stock GTK, Fcitx saw the ordinary flags `0x72` for the private entry.
The patched client sends `set_content_type(4224, 0)`, adding the `0x80`
Wayland hint while keeping the ordinary purpose. Fcitx then reports
`0x1000000072` for the private entry. Password fields keep their hidden
and sensitive content hints. The patched client passed all eight
protected-field cases. The report records the loaded GTK library path
under `runtime.library` in `results.jsonl`.
