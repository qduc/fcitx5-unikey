"""Audit completed composition trials. Individual probes never imply full support."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import sys

BASIC = frozenset("""
    commit-boundary repeat-tone consecutive-modifiers shape-and-tone grave-tone
    backspace-in-word backspace-across-boundary mixed-language continuous-sentence
    replace-selection restore-keystrokes restore-right-shift restore-after-punctuation
""".split())
NAVIGATION = frozenset("""
    retone-existing-word retone-existing-after-navigation retone-before-suffix
    modifier-inside-word retone-unicode-prefix retone-after-navigation
    retone-existing-after-ime-switch
""".split())
REPLACEMENT = {"retone-after-field-replacement", "restore-after-field-replacement"}
PROTECTED = {"private-existing", "private-selection", "private-typing", "private-exit"}
AXES = ("host", "composer", "suite", "configured_immediate", "display", "sandbox",
        "module", "app", "field", "key_delay_ms")


def assess(rows):
    """Require every operation for the declared delivery mode in every repeat."""
    if any(row["status"] == "mismatch" for row in rows):
        return "Failing"
    if not rows or any(row["status"] not in ("pass", "skipped") for row in rows):
        return "Unverified"
    field = rows[0]["field"]
    modes = {row.get("mode") for row in rows}
    if field in ("sensitive", "password") and modes == {"protected"}:
        required, skipped, label = PROTECTED, set(), "Protected checks passed"
    elif field in ("input", "textarea", "contenteditable"):
        navigation = NAVIGATION | ({"retone-multiline"} if field == "textarea" else set())
        if modes == {"immediate"}:
            required, skipped, label = BASIC | navigation | REPLACEMENT, set(), "Full"
        elif modes == {"preedit-retone"}:
            required = BASIC | navigation | REPLACEMENT | {"preedit-after-field-replacement"}
            skipped, label = set(), "Preedit + retone"
        elif modes == {"preedit"}:
            required = BASIC | {"preedit-after-field-replacement"}
            skipped, label = navigation, "Preedit only"
        else:
            return "Unverified"
    else:
        return "Unverified"

    expected = Counter((op, "pass") for op in required)
    expected.update((op, "skipped") for op in skipped)
    repeats = defaultdict(Counter)
    for row in rows:
        repeats[row["repeat"]][row["operation"], row["status"]] += 1
    if (sorted(repeats) != list(range(1, len(repeats) + 1)) or
            any(row.get("requested_repeats", len(repeats)) != len(repeats) for row in rows)):
        return "Unverified"
    return label if all(items == expected for items in repeats.values()) else "Unverified"


def audit(path):
    if path.is_dir():
        path = path / "results.jsonl"
    by_field = defaultdict(list)
    with path.open(encoding="utf-8") as stream:
        for line, data in enumerate(stream, 1):
            row = json.loads(data)
            if not isinstance(row, dict) or any(
                    name not in row for name in (*AXES, "repeat", "operation", "status")):
                raise ValueError(f"{path}:{line} is not a composition trial")
            if not isinstance(row["repeat"], int) or not all(
                    isinstance(row[name], str) for name in
                    ("host", "composer", "suite", "display", "module", "app", "field",
                     "operation", "status")):
                raise ValueError(f"{path}:{line} has invalid trial metadata")
            by_field[tuple(row[name] for name in AXES)].append(row)
    if not by_field:
        raise ValueError(f"No trials in {path}")

    for axes, rows in by_field.items():
        counts = Counter(row["status"] for row in rows)
        yield {**dict(zip(AXES, axes)), "run": path.parent.name, "result": assess(rows),
               "counts": dict(counts), "repeats": len({row["repeat"] for row in rows}),
               "problems": sorted({row["operation"] for row in rows
                                   if row["status"] in ("mismatch", "error")})}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reports", type=Path, nargs="+", help="report directories or results.jsonl files")
    parser.add_argument("--json", action="store_true", help="emit one summary per field in JSON Lines format")
    args = parser.parse_args()
    failed = False
    if not args.json:
        print("| Run | Host | Composer | Method | Display | Module | App | Field | Result | Pass | Skip | Wrong | Error |")
        print("| --- | --- | --- | --- | --- | --- | --- | --- | --- | ---: | ---: | ---: | ---: |")
    for path in args.reports:
        try:
            for summary in audit(path):
                failed |= summary["result"] in ("Failing", "Unverified")
                if args.json:
                    print(json.dumps(summary, ensure_ascii=False))
                    continue
                counts = summary["counts"]
                display = summary["display"] + (" (sandbox)" if summary["sandbox"] else "")
                cells = [summary["run"], summary["host"], summary["composer"], summary["suite"],
                         display, summary["module"], summary["app"], summary["field"], summary["result"]]
                cells += [str(counts.get(k, 0)) for k in ("pass", "skipped", "mismatch", "error")]
                print("| " + " | ".join(cells) + " |")
        except (ValueError, TypeError, OSError) as error:
            print(error, file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
