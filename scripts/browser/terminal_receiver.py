"""Record the committed lines typed into a test terminal without a shell."""

import json
import readline  # Enable real line editing, including Left and Right, in input().
import sys
from pathlib import Path


def main(ready, report):
    with report.open("w", encoding="utf-8", buffering=1) as lines:
        ready.touch()
        while True:
            try:
                line = input()
            except EOFError:
                break
            lines.write(json.dumps(line, ensure_ascii=False) + "\n")


if __name__ == "__main__":
    main(*(Path(path) for path in sys.argv[1:]))
