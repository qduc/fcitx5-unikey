"""Check activation when the GTK widget has focus but the IM does not."""
import unittest
from contextlib import ExitStack
from types import SimpleNamespace
from unittest.mock import Mock, call, patch

from composition import CODES, wait_for_activation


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

    def test_right_retries_until_the_input_context_is_focused(self):
        def context(*_):
            if self.kb.press.call_count < 2:
                raise RuntimeError("No focused context")
        self.focused_context.side_effect = context
        self.active_engine.side_effect = ["keyboard-us", "unikey"]

        wait_for_activation(self.kb, "fcitx", probe_focus=True)

        self.assertEqual(self.kb.press.call_args_list, [call(CODES["Right"])] * 2)
        self.switch_engine.assert_called_once_with(
            ["fcitx5-remote", "-s", "unikey"], check=True, timeout=2)

    def test_missing_focus_still_times_out(self):
        self.focused_context.side_effect = RuntimeError("No focused context")

        for probe_focus in (False, True):
            with self.subTest(probe_focus=probe_focus):
                self.kb.reset_mock()
                with self.assertRaisesRegex(RuntimeError, "focus and input method activation"):
                    wait_for_activation(self.kb, "fcitx", probe_focus=probe_focus)
                self.assertEqual(self.kb.press.call_count, 4 if probe_focus else 0)
                self.switch_engine.assert_not_called()

    def test_focused_context_does_not_receive_the_probe(self):
        self.active_engine.return_value = "unikey"

        wait_for_activation(self.kb, "fcitx", probe_focus=True)

        self.kb.press.assert_not_called()


if __name__ == "__main__":
    unittest.main()
