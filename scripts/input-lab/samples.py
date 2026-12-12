"""Read the private probe log, preserving multiline snapshots."""
from pathlib import Path

PROBE = Path("probe.tsv")


def snapshot(line):
    usec, key, frontend, program, focused, context, flags, surrounding, valid, cursor, anchor, text = line.split("\t")
    return dict(usec=int(usec), key=key, frontend=frontend, program=program, focused=bool(int(focused)),
                context=context, flags=hex(int(flags)),
                surrounding=bool(int(surrounding)), valid=bool(int(valid)),
                cursor=int(cursor), anchor=int(anchor), text=bytes.fromhex(text).decode())
