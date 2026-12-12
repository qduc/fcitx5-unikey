"""Shared private XIM display and build-tree addon checks."""

import os
from contextlib import ExitStack, contextmanager
from pathlib import Path

from apps import private_session
from x11 import private_x11, xwayland


@contextmanager
def desktop(logs, display):
    with ExitStack() as stack:
        if display == "x11":
            yield stack.enter_context(private_x11(logs))
        else:
            parent = stack.enter_context(private_session(logs, start_input_method=False))
            yield stack.enter_context(xwayland(logs, parent))


def verify_addon(kb):
    pid = kb.owner("org.fcitx.Fcitx5")
    module = Path(os.environ["FCITX_ADDON_DIRS"].split(":")[0]) / "libunikey.so"
    if str(module) not in Path(f"/proc/{pid}/maps").read_text():
        raise RuntimeError("Private Fcitx did not load the build-tree UniKey addon")
