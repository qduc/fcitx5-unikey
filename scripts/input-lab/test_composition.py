"""Check activation when the GTK widget has focus but the IM does not."""
import unittest
from contextlib import ExitStack
from types import SimpleNamespace
from unittest.mock import Mock, call, patch

from composition import CODES, wait_for_activation, wait_for_browser_keyboard


class ActivationTest(unittest.TestCase):
    def setUp(self):
        patches = ExitStack()
        self.addCleanup(patches.close)
        self.kb = Mock()
        self.focused_context = patches.enter_context(patch("composition.focused_context"))
        self.active_engine = patches.enter_context(patch("composition.active_engine"))
        self.switch_engine = patches.enter_context(patch("composition.sp.run"))
        patches.enter_context(patch("composition.NATIVE", None))
        self.elapsed = 0
        patches.enter_context(patch("composition.monotonic", lambda: self.elapsed))
        patches.enter_context(patch("apps.time", SimpleNamespace(
            monotonic=lambda: self.elapsed, sleep=self.sleep)))

    def sleep(self, seconds):
        self.elapsed += seconds

    def test_browser_waits_for_key_delivery_to_the_editor(self):
        def states():
            return [dict(event="keyup", key="ArrowRight", active=False),
                    dict(event="keyup", key="ArrowLeft", active=True),
                    dict(event="keyup", key="ArrowRight", active=self.kb.press.call_count >= 2)]
        wait_for_browser_keyboard(self.kb, states)
        self.assertEqual(self.kb.press.call_args_list, [call(CODES["Right"])] * 2)

    def test_browser_without_key_delivery_fails_setup(self):
        with self.assertRaisesRegex(RuntimeError, "focused browser editor"):
            wait_for_browser_keyboard(self.kb, lambda: [dict(event="ready")])
        self.assertEqual(self.kb.press.call_count, 4)

    def test_right_retries_until_the_input_context_is_focused(self):
        def context(*_):
            if self.kb.press.call_count < 2:
                raise RuntimeError("No focused context")
        self.focused_context.side_effect = context
        self.active_engine.side_effect = ["keyboard-us", "unikey"]

        wait_for_activation(self.kb, "fcitx", app="gtk3", empty_setup=True)

        self.assertEqual(self.kb.press.call_args_list, [call(CODES["Right"])] * 2)
        self.switch_engine.assert_called_once_with(
            ["fcitx5-remote", "-s", "unikey"], check=True, timeout=2)

    def test_missing_focus_still_times_out(self):
        self.focused_context.side_effect = RuntimeError("No focused context")

        cases = (("gtk3", True, "fcitx", 4), ("gtk4", True, "fcitx", 4),
                 ("gtk3", False, "fcitx", 0), ("gtk3", True, "ibus", 0),
                 ("qt5", True, "fcitx", 0))
        for app, empty, module, expected in cases:
            with self.subTest(app=app, empty=empty, module=module):
                self.kb.reset_mock()
                with self.assertRaisesRegex(RuntimeError, "missing focused context"):
                    wait_for_activation(self.kb, module, app=app, empty_setup=empty)
                self.assertEqual(self.kb.press.call_count, expected)
                self.switch_engine.assert_not_called()

    def test_wrong_engine_still_times_out_without_a_probe(self):
        self.active_engine.return_value = "keyboard-us"
        with self.assertRaisesRegex(RuntimeError, "wrong active input method"):
            wait_for_activation(self.kb, "fcitx", app="gtk3", empty_setup=True)
        self.kb.press.assert_not_called()

    def test_focused_context_does_not_receive_the_probe(self):
        self.active_engine.return_value = "unikey"

        wait_for_activation(self.kb, "fcitx", app="gtk4", empty_setup=True)

        self.kb.press.assert_not_called()


if __name__ == "__main__":
    unittest.main()
