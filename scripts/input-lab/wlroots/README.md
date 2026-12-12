# Native Wayland composition on Sway

`--display sway` runs the native GTK and Qt editors in a private headless
Sway session. It exercises text-input-v3 from the toolkit and input-method-v2
from Fcitx5, using the UniKey addon built from this checkout. The runner
checks the focused Fcitx frontend is `wayland_v2` and reads back committed
text, preedit, cursor and selection from the real widget. It starts Sway
with a software renderer, a private Wayland socket and XWayland disabled.

From the checkout root, use the regular lab dependencies plus Sway, a C
compiler, `pkg-config`, `wayland-scanner`, and development files for
`wayland-client` and `xkbcommon`. Set `SWAY` to an absolute binary path if
the executable is outside `PATH`. For example, on Fedora 45 with the
matching wlroots runtime already available, the Sway RPM can be unpacked
into the build tree. The generated lab config supplies everything Sway
needs for this session.

```sh
work="$PWD/build/wlroots-work"
mkdir -p "$work/rpms" "$work/root"
dnf download --destdir="$work/rpms" sway-1.12-2.fc45.x86_64
rpm2cpio "$work/rpms/sway-1.12-2.fc45.x86_64.rpm" | \
  (cd "$work/root" && cpio -id --quiet ./usr/bin/sway)
export SWAY="$work/root/usr/bin/sway"
```

Use an existing checkout build, or build the addon in a dedicated directory.
The report prints the directory containing `results.jsonl` and `versions.txt`.
The `display` column is `sway` and `module` is `wayland`.

```sh
export BUILD_DIR="$PWD/build/wlroots-work/addon-build"
export CCACHE_DISABLE=1
cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=OFF -DENABLE_TEST=OFF
cmake --build "$BUILD_DIR" --parallel 6
scripts/test-input-lab.sh --display sway --vni --gtk 3.0 --gtk 4.0 --qt 6
scripts/test-input-lab.sh --display sway --telex --gtk 3.0 --gtk 4.0 --qt 6
scripts/test-input-lab.sh --display sway --vni --gtk 3.0 --gtk 4.0 \
  --field password --key-delay-ms 25
```

For a shorter ordinary-field run, select `--operation commit-boundary`
and `--operation retone-existing-word`. Use `TRACE_WAYLAND=1` to record
protocol traffic for Fcitx and the toolkit. Pass the printed report
directory to `python3 scripts/input-lab/report.py` for a field-level summary.
The virtual keyboard uses a fixed US keymap for the session. Its protocol
XML comes from `src/lib/fcitx-wayland/input-method-v2` in Fcitx5 5.1.25.

## Verified results

The tested versions were Sway 1.12, wlroots 0.20.2, Fcitx5 5.1.25, GTK
3.24.52 and 4.24.2, and Qt 6.12.1 with PySide6. The full immediate-commit
suite passed all 135 ordinary input and textarea trials per input method
with the stock toolkits. Both VNI and Telex verified committed-word
retoning and field replacement. The protected trials used VNI.

| Client | Password | Sensitive hint |
| --- | --- | --- |
| GTK3 | 4/4 | Fixture unavailable |
| GTK4 | 4/4 | Stock GTK4 omits the Wayland hint. Patched GTK4 passed 4/4. |
| Qt6 | Stock Qt6 failed the ordinary composition control. Patched Qt6 passed 4/4. | Stock Qt6 failed to activate the new field. Patched Qt6 passed 4/4. |

Fedora's Qt 5.15.18 native Wayland client uses text-input-v2. The Sway
control advertised text-input-v3, which that client left unbound, and the
composition probe timed out waiting for the Fcitx context.

Patched GTK4 also passed the four password trials. The privacy suite checks
existing text, selection replacement, typing without composition, and
ordinary composition when leaving a protected field. Both patched clients
reported the protected capability in Fcitx. [GTK4 private build](../gtk-fixes/README.md)
[Qt6 private build](qt-native/README.md)

After building GTK4 privately, use its build-tree library with the same
fixture.

```sh
LAB_GTK4_LIBRARY_DIR="$gtk_work/build/gtk" TRACE_WAYLAND=1 \
  scripts/test-input-lab.sh --display sway --vni --gtk 4.0 \
  --field password --field sensitive --key-delay-ms 25
```
