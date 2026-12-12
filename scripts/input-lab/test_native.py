"""Reject GTK module fallback when comparing a local build with stock."""
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from native import check_runtime


class GtkModuleTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        self.plugin = root / "private build" / "im-fcitx5.so"
        self.plugin.parent.mkdir()
        self.plugin.touch()
        self.stock = root / "im-fcitx5.so"
        self.stock.touch()
        self.cache = root / "gtk3-immodules.cache"
        self.cache.write_text(f'# Test modules\n"{self.plugin}" \n"fcitx" "Fcitx5" "fcitx5" "/" "*"\n')
        environment = patch.dict(os.environ, LAB_DISPLAY="wayland",
                                 LAB_GTK3_MODULE_CACHE=str(self.cache))
        environment.start()
        self.addCleanup(environment.stop)

    def check(self, plugin, module="fcitx"):
        check_runtime("gtk3", module, dict(platform="WaylandDisplay", plugin=plugin))

    def test_exact_private_module(self):
        self.check(str(self.plugin))
        self.check(None, "wayland")

    def test_missing_or_stock_module(self):
        for plugin in (None, str(self.stock)):
            with self.subTest(plugin=plugin), self.assertRaises(RuntimeError):
                self.check(plugin)

    def test_ambiguous_cache(self):
        with self.cache.open("a") as cache:
            cache.write(f'"{self.stock}"\n')
        with self.assertRaises(RuntimeError):
            self.check(str(self.plugin))


if __name__ == "__main__":
    unittest.main()
