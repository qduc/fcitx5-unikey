# Wayland surrounding text presence

SDL 3.4.22 enables `zwp_text_input_v3` and supplies its cursor rectangle. It
omits `set_surrounding_text`, as the protocol specifies for editors that cannot
report text. KWin 6.8.4 initializes v3 surrounding text to an empty string
and zero offsets. It sends `zwp_input_method_context_v1.surrounding_text("", 0, 0)`
when adopting that state, including for SDL. A genuinely empty editor generates
the same event, so Fcitx and its engines cannot distinguish the two.
[Wayland text-input-v3 protocol](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/main/unstable/text-input/text-input-unstable-v3.xml)

The KWin patch records whether the client supplied surrounding text in its
double-buffered v3 state. Enable and disable reset that state on commit. The
v1 bridge forwards genuine empty or nonempty reports and omits unavailable
reports. If a forwarded report becomes unavailable while the same v1 context
is active, KWin sends a reset to retire the old report.

The Fcitx 5.1.25 patch advertises the v1 surrounding capability after receiving
and validating a report, including a genuine empty report. It clears the
snapshot and capability on reset, deactivation, or an invalid report. A later
valid report restores the capability. The Fcitx change is scoped to
input-method-v1, which KWin uses in these tests.

## Build privately

Use a Fcitx 5.1.25 runtime and matching development files, a build environment
that satisfies KWin 6.8.4's dependencies, and SDL 3.4.22 runtime and headers.
Set `KWIN_ARCHIVE` and `FCITX_ARCHIVE` to the absolute paths of the release
source archives. Set `WAYLAND_PROTOCOLS_XML` to the directory containing
`unstable/text-input/` and `SDL3_INCLUDE` to the directory containing
`SDL3/SDL.h`.
[KWin 6.8.4 release archive](https://download.kde.org/stable/plasma/6.8.4/kwin-6.8.4.tar.xz)
[Fcitx 5.1.25 release archive](https://github.com/fcitx/fcitx5/archive/refs/tags/5.1.25.tar.gz)

Run from the UniKey repository root. Each build is local to the temporary
work directory.

```bash
root=$PWD
fixes=$root/scripts/input-lab/wayland-fixes
mkdir -p "$root/build"
work=$(mktemp -d "$root/build/wayland-presence.XXXXXXXX")
export CCACHE_DIR="$work/ccache"

tar -xf "$KWIN_ARCHIVE" -C "$work"
kwin_src=$work/kwin-6.8.4
patch -d "$kwin_src" -p1 < "$fixes/kwin-6.8.4-text-input-v3-surrounding-presence.patch"
cmake -G Ninja -S "$kwin_src" -B "$work/build-kwin" \
  -DCMAKE_BUILD_TYPE=Release '-DCMAKE_CXX_FLAGS_RELEASE=-O0 -DNDEBUG' \
  '-DCMAKE_C_FLAGS_RELEASE=-O0 -DNDEBUG' \
  -DBUILD_TESTING=ON -DKWIN_BUILD_X11=OFF -DKWIN_BUILD_KCMS=OFF \
  -DKWIN_BUILD_NOTIFICATIONS=OFF -DKWIN_BUILD_SCREENLOCKER=OFF \
  -DKWIN_BUILD_TABBOX=OFF -DKWIN_BUILD_RUNNERS=OFF -DKWIN_BUILD_OVERVIEW=OFF \
  -DKWIN_BUILD_GLOBALSHORTCUTS=OFF -DKWIN_BUILD_DECORATIONS=OFF
cmake --build "$work/build-kwin" --parallel 8 --target \
  kwin_wayland testTextInputV3Interface testInputMethod eis nightlight screencast \
  screenshot buttonsrebind gamecontroller BounceKeysPlugin MouseKeysPlugin \
  SlowKeysPlugin StickyKeysPlugin TouchpadShortcutsPlugin
cp "$fixes/launch-private-kwin.sh" "$work/kwin-private"

tar -xf "$FCITX_ARCHIVE" -C "$work"
fcitx_src=$work/fcitx5-5.1.25
patch -d "$fcitx_src" -p1 < "$fixes/fcitx5-5.1.25-waylandim-v1-surrounding-presence.patch"
cmake -G Ninja -S "$fixes" -B "$work/waylandim" \
  -DFCITX_SOURCE_DIR="$fcitx_src" -DWAYLAND_PROTOCOLS_PKGDATADIR="$WAYLAND_PROTOCOLS_XML"
cmake --build "$work/waylandim" --parallel 6

mkdir "$work/lab"
git archive fbe84b6 | tar -x -C "$work/lab"
patch -d "$work/lab" -p1 < "$fixes/private-transport-lab-fbe84b6.patch"
cmake -S "$work/lab" -B "$work/lab-build" -DENABLE_QT=OFF
cmake --build "$work/lab-build" --parallel 4
```

## Verify

The historical UniKey checkout enables immediate mode and predates its
application-side fallback for SDL. The SDL run checks final text, caret,
preedit, and relevant application-side edit events. The Qt and GTK controls
check that clients that supply genuine surrounding text retain immediate
editing. The launcher loads the private KWin EIS plugin for injecting test
keys and disables other installed KWin plugins in the lab's temporary profile
to avoid mixing their private ABI with the rebuild.

```bash
test_profile=$(mktemp -d /tmp/kwin-presence.XXXXXXXX)
mkdir -m700 "$test_profile/home" "$test_profile/runtime"
HOME="$test_profile/home" XDG_RUNTIME_DIR="$test_profile/runtime" \
  QT_PLUGIN_PATH="$work/build-kwin/bin" LIBGL_ALWAYS_SOFTWARE=1 \
  ctest --test-dir "$work/build-kwin" --output-on-failure \
  -R '^(kwayland-testTextInputV3Interface|kwin-testInputMethod)$'

BUILD_DIR="$work/lab-build" SDL3_INCLUDE="$SDL3_INCLUDE" \
  APP_COMPOSER=unikey-vni SDL_DELIVERY=stock SDL_TRACE_ENGINE=1 \
  LAB_KWIN_BINARY="$work/kwin-private" LAB_WAYLANDIM_DIR="$work/waylandim" \
  "$work/lab/scripts/input-lab/sdl/test.sh" --display wayland

BUILD_DIR="$work/lab-build" LAB_KWIN_BINARY="$work/kwin-private" \
  LAB_FCITX_IBUS_DIR="$work/waylandim" TRACE_WAYLAND=1 TRACE_EDITS=1 \
  "$work/lab/scripts/test-input-lab.sh" --vni --gtk 4.0 --qt 6 \
  --display wayland --module wayland --field textarea
```

The input lab uses the historically named `LAB_FCITX_IBUS_DIR` to prepend a
private add-on directory. Drop `LAB_KWIN_BINARY` to compare with installed KWin.
Drop `LAB_WAYLANDIM_DIR` to compare with the installed Fcitx frontend on SDL.

The original four-way comparison below predates source verification in
the addon. With verification enabled the [stock control](../sdl/README.md#delivery-modes)
passed 3 of 10. The first tone key remained literal because SDL never
acknowledged the source word. Use preedit on this path.

| KWin | Fcitx WaylandIM | SDL3 VNI |
| --- | --- | --- |
| Stock | Stock | 1/10 |
| Stock | Patched | 1/10 |
| Patched | Stock | 1/10 |
| Patched | Patched | 10/10 |

With both patches, the SDL client and the v1 bridge each sent zero surrounding
reports during the trials. GTK 4 using text-input-v3 and Qt 6 using
text-input-v2 each passed 23/23 textarea cases and each supplied genuine empty
reports. The KWin text-input-v3 server suite passed all 62 cases across its two
protocol versions. The KWin input-method integration suite passed all 28
cases, including a test that revokes a previously reported empty string and
then accepts a nonempty report in the same v1 context. Verification used
native Wayland clients and a nested compositor with XWayland disabled.
