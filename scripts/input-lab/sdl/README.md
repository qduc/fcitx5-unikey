# SDL text input

Build the Fcitx5 addon, then run the SDL fixture in a disposable session.
The default suite tests UniKey VNI, standalone VNI and Telex. Set
`APP_COMPOSER` to one of `unikey-vni`, `standalone-vni` or `telex`
for a single composer.

```sh
scripts/input-lab/sdl/test.sh --display wayland
SDL_DELIVERY=immediate scripts/input-lab/sdl/test.sh --display x11
SDL_DELIVERY=immediate scripts/input-lab/sdl/test.sh --display xwayland
SDL_API=2 scripts/input-lab/sdl/test.sh --display wayland
```

The launcher needs a C compiler, `pkg-config`, SDL development headers
and system Python with PyGObject. `BUILD_DIR` selects the build-tree
addon. Set `XVFB` to the absolute path of a local executable when Xvfb
is outside `PATH`. [Display lab dependencies](../X11.md)

SDL3 is the default API. If the SDL3 runtime is installed without
development files, set `SDL3_INCLUDE` to the `include` directory from
a matching release. `SDL_API=2` uses the installed SDL2 or sdl2-compat
library. Set `SDL2_LIBRARY_DIR` to an absolute library directory to link
the fixture against a local SDL2 Classic runtime using the installed SDL2
headers. [SDL 3.4.22 release](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22),
[sdl2-compat](https://github.com/libsdl-org/sdl2-compat)

The client opens a real SDL window and enables text input. The driver
types via the lab's private virtual keyboard or XTest, captures SDL's
commit, composition and editing key events, then replays them into a
small editor model. The suite checks final Unicode text, caret position,
raw restoration with double Shift, Backspace in and between words,
and literal retone fallbacks after navigation and beside an emoji.
Per-case JSON and raw client traces go into `sdl-lab.*` under the build
directory. The report records the actual video driver, focused Fcitx
frontend and capability flags, SDL version, addon digest and Wayland
protocol messages.

## Delivery modes

`SDL_DELIVERY=preedit` is the default for this disposable profile.
It disables immediate commit and surrounding-text edits. The native
Wayland client showed inline composition before Space, then produced
the expected committed text.

With `SDL_DELIVERY=immediate`, both global options stay enabled. This
worked on SDL3 X11 and XWayland. On SDL3 native Wayland, the SDL client
announced text input without sending any surrounding snapshot. KWin
reported an empty snapshot to Fcitx with cursor and anchor at zero.
Fcitx marked it valid and kept advertising surrounding-text capability.
Before source verification, typing `ca1 ` produced commits of `c`,
`ca`, `cá` and Space, resulting in `ccacá `. With [source verification](../../../docs/adr/0003-composition-and-client-editing.md)
the addon waits for confirmation and eventually sends the literal `1`.
The stock Wayland control still fails with `ca1 ` instead of `cá `
(3 of 10 UniKey VNI cases passed). SDL 3.4.22 also leaves
the native Wayland deletion callback empty. [SDL Wayland event source](https://github.com/libsdl-org/SDL/blob/release-3.4.22/src/video/wayland/SDL_waylandevents.c#L3107-L3120)

On an affected engine build, the immediate control exits nonzero.
Enable host traces to collect the surrounding snapshots.

```sh
APP_COMPOSER=unikey-vni SDL_DELIVERY=immediate SDL_TRACE_ENGINE=1 \
  scripts/input-lab/sdl/test.sh --display wayland
```

With an addon that supports `PreeditApplications`, `SDL_DELIVERY=targeted`
keeps both global options enabled and adds only the fixture's app ID
(`sdl-client`) to that list.

```sh
SDL_DELIVERY=targeted scripts/input-lab/sdl/test.sh --display wayland
```

All 30 SDL3 cases passed with the per-application setting. The same
addon without the entry passed 1 of 10 immediate control cases.
SDL applications set their own IDs and choose which composition events
to display. These results establish the input events exposed to this
fixture and the resulting edits.

## Verified routes

These runs used Fcitx5 5.1.25 and KWin 6.8.4 on Fedora. Native Wayland
uses the preedit profile in this table. The X11 and XWayland runs kept
both global editing options enabled. SDL2 Classic was tested with
UniKey VNI using the locally extracted Debian package. [SDL2 Classic 2.32.4 package](https://deb.debian.org/debian/pool/main/libs/libsdl2/libsdl2-2.0-0_2.32.4+dfsg-1_amd64.deb)

| Runtime | Native Wayland | X11 | XWayland |
| --- | --- | --- | --- |
| SDL 3.4.22 | 30/30, Wayland text-input v3 | 30/30, XIM | 30/30, XIM |
| sdl2-compat 2.32.74 | 30/30, Wayland text-input v3 | 30/30, XIM | 30/30, XIM |
| SDL2 Classic 2.32.4 | 10/10, Wayland text-input v3 | 10/10, Fcitx D-Bus | 10/10, Fcitx D-Bus |

The XIM contexts advertised key-repeat reporting only and deferred
the boundary test's first text event to Space. SDL2 Classic's Fcitx
D-Bus contexts displayed inline composition. All three runtimes
left tone modifiers literal when used to retone committed text in
these tests.
