"""Check the before-Space evidence for desktop editor trials."""

import unittest

from apps import observed_carets, observed_composition, observed_vscode_retone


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

    def test_vscode_retone(self):
        path = (("cá", 1), ("cá", 2))
        trace = [
            'zwp_text_input_v3#49.set_surrounding_text("cáac", 1, 1)',
            'zwp_text_input_v3#49.set_surrounding_text("cáac", 3, 3)',
            'zwp_text_input_v3#49.delete_surrounding_text(3, 0)',
            'zwp_text_input_v3#49.commit_string("")',
            'zwp_text_input_v3#49.commit_string("cà ")',
            'zwp_text_input_v3#49.set_surrounding_text("cà  cá", 4, 4)',
        ]
        self.assertTrue(observed_vscode_retone(trace, path, "cà "))
        for index, old, new in (
            (0, "1, 1", "3, 3"), (1, "3, 3", "3, 1"), (1, "ac", "a"),
            (2, "3, 0", "2, 0"), (2, "3, 0", "3, 1"), (2, "#49", "#50"),
            (4, "cà ", "cá "), (5, "4, 4", "3, 3"), (5, "4, 4", "4, 3"),
            (5, "cà ", "má "), (5, "#49", "#50"),
        ):
            with self.subTest(index=index, old=old, new=new):
                wrong = trace.copy()
                wrong[index] = wrong[index].replace(old, new)
                self.assertFalse(observed_vscode_retone(wrong, path, "cà "))
        for incomplete in (trace[1:], trace[:-1], trace[:2] + trace[3:],
                           trace[:3] + trace[2:], trace[:4] + trace[4:][::-1]):
            self.assertFalse(observed_vscode_retone(incomplete, path, "cà "))

    def test_vscode_unicode_offsets(self):
        trace = [
            'zwp_text_input_v3#49.set_surrounding_text("giữ 🙂 má; cuối", 14, 14)',
            'zwp_text_input_v3#49.delete_surrounding_text(3, 0)',
            'zwp_text_input_v3#49.commit_string("mà ")',
            'zwp_text_input_v3#49.set_surrounding_text("giữ 🙂 mà ; cuốiiối", 15, 15)',
        ]
        path = (("giữ 🙂 má; cuối", 8),)
        self.assertTrue(observed_vscode_retone(trace, path, "giữ 🙂 mà ; cuối"))
        trace[0] = trace[0].replace("14, 14", "8, 8")
        self.assertFalse(observed_vscode_retone(trace, path, "giữ 🙂 mà ; cuối"))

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
