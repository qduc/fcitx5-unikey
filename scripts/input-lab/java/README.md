# Java Swing through XIM

Build the Fcitx5 addon, then run the fixture with Xvfb or XWayland.

```sh
scripts/input-lab/java/test.sh --display x11
scripts/input-lab/java/test.sh --display xwayland
APP_COMPOSER=telex BUILD_DIR=build scripts/input-lab/java/test.sh --display x11
```

The launcher needs a Java runtime that can launch a source file and includes
Swing/AWT, system Python 3 with PyGObject, and the [X11 lab
dependencies](../X11.md). Set `XVFB` to the absolute path of a local
Xvfb executable if needed. The default run tests UniKey VNI, standalone VNI
and Telex in separate disposable homes, session buses and authenticated
displays. Xvfb is the default display. XWayland runs inside the lab's virtual
KWin compositor. The fixture uses the build-tree addon and checks that the
private Fcitx process loaded it. The X11 helper sets
`XMODIFIERS=@im=fcitx` before launching Java.

The driver sends keys through XTest and checks the real Swing `JTextField`
and `JTextArea` from Java's event-dispatch thread. It reads committed text,
the caret and selection anchor in UTF-16 units, and Java's input method
events. Tests cover composition, a rapid passage, Backspace, two Shift
taps, selections, a seeded sentence with an emoji before the caret, and
multiline input in the text area. Reports in `build/swing-lab.*` contain the
Java version and addon digest, focused XIM context, and per-case state.

On OpenJDK 25.0.5.1 and Fcitx5 5.1.25, all 75 cases passed on each display,
25 per composer. Both displays reported an XIM context named `java`
without surrounding-text capability. For the boundary control,
the widgets remained empty while the VNI or Telex keys were typed. Pressing
Space delivered a Java `InputMethodEvent` committing `cá ` with the caret at
position 3. Word shape and tone changes before committing worked. A tone key
after navigation or in prefilled text remained literal, as expected for this
XIM path.
