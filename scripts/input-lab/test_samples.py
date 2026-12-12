"""Exercise lab sampling with a simulated client clock, without a desktop."""
import unittest
from types import SimpleNamespace
from unittest.mock import patch

from samples import wait_for_settled_editor


class Client:
    trial = {"id": 1}

    def __init__(self, update):
        self.elapsed = 0
        self.report = {}
        self.update = update

    def sleep(self, seconds):
        self.elapsed += round(seconds * 1000)
        state = self.update(self.elapsed)
        if state is not None:
            self.report = dict(trial=1, states=[dict(ms=self.elapsed, active=True,
                                                     text="ca", cursor=2, selection=[]) | state])

    def observe(self):
        clock = SimpleNamespace(monotonic=lambda: self.elapsed / 1000, sleep=self.sleep)
        with patch("samples.time", clock):
            return wait_for_settled_editor(self)


class SamplingTest(unittest.TestCase):
    def test_dom_sample_timestamp_alone_does_not_delay_a_result(self):
        self.assertLess(Client(lambda ms: {}).observe(), 320)

    def test_late_edit_and_caret_change_need_a_new_quiet_interval(self):
        def update(ms):
            return dict(text="ca" if ms < 250 else "cán", cursor=2 if ms < 310 else 3)
        self.assertGreaterEqual(Client(update).observe(), 390)

    def test_stopped_client_cannot_confirm_its_last_state(self):
        with self.assertRaisesRegex(RuntimeError, "stopped reporting"):
            Client(lambda ms: {} if ms < 220 else None).observe()

    def test_preedit_churn_and_focus_loss(self):
        with self.assertRaisesRegex(RuntimeError, "did not settle"):
            Client(lambda ms: dict(preedit=str(ms))).observe()
        with self.assertRaisesRegex(RuntimeError, "lost focus"):
            Client(lambda ms: dict(active=ms < 260)).observe()


if __name__ == "__main__":
    unittest.main()
