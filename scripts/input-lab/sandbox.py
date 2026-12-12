"""Run the GTK fixture with a private filesystem and Wayland connection."""

import shutil
from pathlib import Path


def command(argv, env):
    """Wrap native.editor's child command, preserving its stdin/stdout pipes."""
    python, flags, source, app = argv
    if app not in ("gtk3", "gtk4") or env.get("GTK_IM_MODULE") != "wayland":
        raise RuntimeError("The sandbox requires a GTK editor using native Wayland input")

    bwrap = shutil.which("bwrap", path=env.get("PATH", "/usr/bin:/bin"))
    if bwrap is None:
        raise RuntimeError("Bubblewrap (bwrap) must be installed to run the sandboxed editor")

    runtime = Path(env["XDG_RUNTIME_DIR"]).resolve()
    home = Path(env["HOME"]).resolve()
    if env.get("WAYLAND_DISPLAY") != "unikey-test" or not runtime.is_relative_to(home):
        raise RuntimeError("The sandbox requires the input lab's private KWin session")
    wayland = runtime / "unikey-test"
    if wayland.is_symlink() or not wayland.is_socket():
        raise RuntimeError(f"Expected a Wayland socket at {wayland}")

    child = [
        bwrap,
        "--unshare-all", "--unshare-user", "--disable-userns",
        "--die-with-parent", "--new-session",
        "--clearenv",
        "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp",
        "--perms", "0700", "--dir", "/home/editor",
        "--perms", "0700", "--dir", "/run/editor",
        "--ro-bind", str(Path(python).resolve(strict=True)), "/usr/bin/python3",
        "--ro-bind", str(Path(source).resolve(strict=True)), "/app/native.py",
        "--ro-bind", str(wayland), "/run/editor/unikey-test",
    ]
    for directory in (
        "/usr/lib", "/usr/lib64", "/etc/fonts", "/usr/share/fontconfig",
        "/usr/share/fonts", "/usr/share/glib-2.0/schemas", "/usr/share/glvnd",
        "/usr/share/icons", "/usr/share/X11/xkb",
    ):
        if Path(directory).is_dir():
            child.extend(("--ro-bind", directory, directory))
    for directory in ("lib", "lib64"):
        if Path(f"/usr/{directory}").is_dir():
            child.extend(("--symlink", f"usr/{directory}", f"/{directory}"))

    child_env = {
        "LANG": "C.UTF-8",
        "HOME": "/home/editor",
        "XDG_RUNTIME_DIR": "/run/editor",
        "WAYLAND_DISPLAY": "unikey-test",
        "GDK_BACKEND": "wayland",
        "GTK_IM_MODULE": "wayland",
        "GSETTINGS_BACKEND": "memory",
        "NO_AT_BRIDGE": "1",
        "LIBGL_ALWAYS_SOFTWARE": "1",
    }
    if env.get("TRACE_WAYLAND") == "1":
        child_env["WAYLAND_DEBUG"] = "client"
    for key, value in child_env.items():
        child.extend(("--setenv", key, value))
    child.extend(("--chdir", "/home/editor", "--", "/usr/bin/python3", flags, "/app/native.py", app))
    return child, {}
