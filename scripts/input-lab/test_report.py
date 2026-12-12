"""Regression checks for per-field compatibility grades, without a GUI."""
import json
from pathlib import Path
import tempfile
import unittest

from report import BASIC, NAVIGATION, PROTECTED, REPLACEMENT, assess, audit


def trials(mode="immediate", field="input"):
    navigation = NAVIGATION | ({"retone-multiline"} if field == "textarea" else set())
    if mode == "protected":
        operations = PROTECTED
    elif mode == "preedit":
        operations = BASIC | navigation | {"preedit-after-field-replacement"}
    else:
        operations = BASIC | navigation | REPLACEMENT
        if mode == "preedit-retone":
            operations |= {"preedit-after-field-replacement"}
    return [dict(mode=mode, field=field, repeat=1, requested_repeats=1, operation=name,
                 status="skipped" if mode == "preedit" and name in navigation else "pass")
            for name in operations]


class ReportTest(unittest.TestCase):
    def test_complete_suite(self):
        self.assertEqual(assess(trials()), "Full")
        self.assertEqual(assess(trials(field="textarea")), "Full")
        self.assertEqual(assess(trials("preedit")), "Preedit only")
        self.assertEqual(assess(trials("protected", "password")), "Protected checks passed")

    def test_missing_and_duplicate_checks(self):
        cases = trials()
        self.assertEqual(assess(cases[:-1]), "Unverified")
        self.assertEqual(assess(cases + cases[:1]), "Unverified")
        self.assertEqual(assess([dict(row, field="textarea") for row in cases]), "Unverified")
        self.assertEqual(assess([dict(row, requested_repeats=2) for row in cases]), "Unverified")
        cases[0]["status"] = "skipped"
        self.assertEqual(assess(cases), "Unverified")

    def test_preedit_with_committed_text_editing(self):
        cases = trials("preedit-retone", "textarea")
        self.assertEqual(assess(cases), "Preedit + retone")
        for operation in ("preedit-after-field-replacement", "retone-multiline",
                          "restore-after-field-replacement", "retone-after-field-replacement"):
            incomplete = [row for row in cases if row["operation"] != operation]
            self.assertEqual(assess(incomplete), "Unverified")
        cases[0]["mode"] = "immediate"
        self.assertEqual(assess(cases), "Unverified")

    def test_repeated_failure_outweighs_setup_error(self):
        cases = trials()
        rows = [dict(row, requested_repeats=2, repeat=i) for row in cases for i in (1, 2)]
        self.assertEqual(assess(rows), "Full")
        rows[0]["status"] = "error"
        self.assertEqual(assess(rows), "Unverified")
        rows[-1]["status"] = "mismatch"
        self.assertEqual(assess(rows), "Failing")

    def test_isolate_fields_and_modules(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "results.jsonl"
            with path.open("w") as stream:
                for module, field in (("fcitx", "input"), ("fcitx", "textarea"), ("ibus", "input")):
                    cases = trials(field=field)
                    if module == "ibus":
                        cases[0]["status"] = "mismatch"
                    for row in cases:
                        row.update(host="fcitx", composer="unikey", suite="vni", display="wayland",
                                   sandbox=None, key_delay_ms=12, module=module, app="qt6",
                                   configured_immediate=True)
                        print(json.dumps(row), file=stream)
            summaries = list(audit(path.parent))
            self.assertEqual([summary["result"] for summary in summaries], ["Full", "Full", "Failing"])
            self.assertEqual([summary["counts"]["pass"] for summary in summaries], [22, 23, 21])


if __name__ == "__main__":
    unittest.main()
