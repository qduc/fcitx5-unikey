"""Check the before-Space evidence for desktop editor trials."""

import unittest

from apps import observed_carets, observed_composition


class DesktopTraceTest(unittest.TestCase):
    suffix = 'zwp_text_input_v2#28.commit_string("á")'
    correct = 'zwp_text_input_v2#28.set_surrounding_text("cá", 3, 3)'

    def test_suffix_and_its_acknowledgment(self):
        trace = [
            'zwp_text_input_v2#28.commit_string("a")',
            'zwp_text_input_v2#28.delete_surrounding_text(1, 0)',
            'zwp_text_input_v2#28.commit_string("")',
            self.suffix, self.correct,
            'zwp_text_input_v2#28.preedit_string("", "")',
        ]
        self.assertEqual(observed_composition(trace, "cá"), ("zwp_text_input_v2", "committed"))
        self.assertTrue(observed_carets(trace, [("cá", 2)]))

    def test_unconfirmed_suffix(self):
        for trace in (
            [self.suffix],
            [self.correct, self.suffix],
            [self.suffix, self.correct.replace("#28", "#29")],
            [self.suffix, self.correct.replace("3, 3", "3, 1")],
            [self.suffix, self.correct.replace("cá", "caá")],
            [self.suffix, self.correct, self.correct.replace("3, 3", "1, 1")],
            [self.suffix, self.correct, 'zwp_text_input_v2#28.delete_surrounding_text(2, 0)'],
            [self.suffix.replace("á", "à"), self.correct],
        ):
            with self.subTest(trace=trace):
                self.assertEqual(observed_composition(trace, "cá"), (None, None))

    def test_whole_word_and_preedit(self):
        for event, mode in (("preedit_string", "preedit"), ("commit_string", "committed")):
            trace = [f'zwp_text_input_v3#30.{event}("cá")']
            self.assertEqual(observed_composition(trace, "cá"), ("zwp_text_input_v3", mode))


if __name__ == "__main__":
    unittest.main()
