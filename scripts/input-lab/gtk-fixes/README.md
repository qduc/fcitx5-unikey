# GTK input module and private field experiments

## GTK 4 private fields on Wayland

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

## Exercise Fcitx's GTK4 input module

Fcitx5 GTK 5.1.8 also omits the private hint from its D-Bus capability
mapping. Its companion patch sets `Sensitive` on a private entry and clears
that capability when the hints change. Use the GTK4 development files and
build dependencies for the Fcitx5 GTK4 module. This build uses the existing
GTK4 runtime.

```sh
curl -fL https://codeload.github.com/fcitx/fcitx5-gtk/tar.gz/refs/tags/5.1.8 \
  -o "$gtk_work/fcitx5-gtk-5.1.8.tar.gz"
(cd "$gtk_work" && sha256sum -c <<'SUMS'
377f91d3c681184fbb3f7164fd44706c33f531d12e8c7fd87a5cc6cd3dc40080  fcitx5-gtk-5.1.8.tar.gz
SUMS
)
tar -xzf "$gtk_work/fcitx5-gtk-5.1.8.tar.gz" -C "$gtk_work"
patch -d "$gtk_work/fcitx5-gtk-5.1.8" -p1 --fuzz=0 \
  < "$gtk_fix/fcitx5-gtk-5.1.8-private-hint.patch"
cmake -S "$gtk_work/fcitx5-gtk-5.1.8" -B "$gtk_work/fcitx-gtk-build" -G Ninja \
  -DENABLE_GIR=OFF -DENABLE_GTK2_IM_MODULE=OFF -DENABLE_GTK3_IM_MODULE=OFF \
  -DENABLE_GTK4_IM_MODULE=ON -DBUILD_ONLY_PLUGIN=ON
cmake --build "$gtk_work/fcitx-gtk-build" --target im-fcitx5-gtk4
gtk_module_path="$gtk_work/fcitx-gtk-module"
mkdir -p "$gtk_module_path/4.0.0/immodules"
ln -sfn "$gtk_work/fcitx-gtk-build/gtk4/libim-fcitx5.so" \
  "$gtk_module_path/4.0.0/immodules/libim-fcitx5.so"

LAB_GTK4_MODULE_PATH="$gtk_module_path" \
  scripts/test-input-lab.sh --vni --gtk 4.0 --field sensitive \
  --field password --module fcitx
```

The protected-field cases passed with the rebuilt module under Wayland and
isolated X11. The patched D-Bus module added capability bit `1 << 36` before
the private entry received keys. The report records the loaded GTK input
module under `runtime.plugin`. The Fcitx controller did not consistently
identify a unique focused context for the protected fields with this
module, so those reports may show a null context.

## Re-editing an unchanged word after a GTK reset

On Fedora 45 with Fcitx 5.1.25 and fcitx5-gtk 5.1.8, both GTK 3.24.52 and
4.24.2 can leave a literal `má2` instead of changing `má` to `mà` in VNI.
The input module reports `má` at offset 2. A Right key and a GTK Reset
invalidate the engine's copy. The module still has the same cached text,
cursor and anchor, so it suppresses the next identical report. In the
session bus trace, the digit press follows Reset without a new report.
The next text update already contains `má2`.

The [module patch](fcitx5-gtk-5.1.8-reset-surrounding.patch) clears the
deduplication cache on Reset for ordinary contexts. The next GTK retrieval
then reports the text before the digit press. It requests no text on Reset.
The engine must still invalidate its own copy because navigation or Reset
can move the caret or replace the document.

To reproduce, use the 5.1.8 sources from the preceding section, with the
private-field patch applied. Install the GTK3 development files as well.
Use the local `gtk-query-immodules-3.0` executable if its name has no
`-64` suffix. Keep the generated cache private to this experiment.

```sh
patch -d "$gtk_work/fcitx5-gtk-5.1.8" -p1 --fuzz=0 \
  < "$gtk_fix/fcitx5-gtk-5.1.8-reset-surrounding.patch"
cmake -S "$gtk_work/fcitx5-gtk-5.1.8" -B "$gtk_work/fcitx-gtk-build" -G Ninja \
  -DENABLE_GIR=OFF -DENABLE_GTK2_IM_MODULE=OFF -DENABLE_GTK3_IM_MODULE=ON \
  -DENABLE_GTK4_IM_MODULE=ON -DBUILD_ONLY_PLUGIN=ON
cmake --build "$gtk_work/fcitx-gtk-build" --target im-fcitx5-gtk3 im-fcitx5-gtk4
gtk-query-immodules-3.0-64 "$gtk_work/fcitx-gtk-build/gtk3/im-fcitx5.so" \
  > "$gtk_work/gtk3-immodules.cache"

LAB_GTK3_MODULE_CACHE="$gtk_work/gtk3-immodules.cache" \
LAB_GTK4_MODULE_PATH="$gtk_module_path" \
  scripts/test-input-lab.sh --vni --gtk 3.0 --gtk 4.0 --module fcitx \
    --display wayland --field input --field textarea --key-delay-ms 1 \
    --operation retone-existing-word --operation retone-existing-after-navigation \
    --repeat 15
```

For stock, omit both module overrides. A matched VNI run passed 119 of
120 cases on stock and 120 of 120 with just the Reset patch. The miss is
timing dependent. With the patch the trace showed the full unchanged
`má` after Reset and before the tone key. Both clients record the loaded
module in `runtime.plugin`. The lab rejects a private GTK3 cache with
multiple modules or an unexpected library. The patch does not guarantee
a fresh report after navigation when GTK sends no Reset. Use preedit for
new words if this path is unavailable and retype the word when needed.

A second GTK 4 Entry check used the VNI seed `giữ 🙂 má`, with the cursor
after the last word. Left and Right moved the caret away and back before
the digit `2`. The stock module passed 117/120 trials. The three misses
left `giữ 🙂 má2` at position 9. The trace again showed a Reset without
a fresh report before the digit. The private module with both fixes
passed 120/120, producing `giữ 🙂 mà` at position 8. This measures one
timing and module version. Repeat the following command with
`LAB_GTK4_MODULE_PATH="$gtk_module_path"` to test the private build.

```sh
scripts/test-input-lab.sh --vni --gtk 4.0 --module fcitx --display wayland \
  --field input --key-delay-ms 12 --operation retone-unicode-prefix --repeat 120
```
