"""Read the direct Qt Fcitx plugin's editing messages on the private bus."""

import re

INTERFACE = "org.fcitx.Fcitx.InputContext1"
MEMBERS = (
    "CommitString", "CommitStringWithCursor", "UpdateFormattedPreedit",
    "DeleteSurroundingText", "SetSurroundingText", "SetSurroundingTextPosition",
)
MESSAGE = re.compile(
    rb"^(?:signal|method call) [^\n]+ path=([^;]+); interface="
    + re.escape(INTERFACE.encode())
    + rb"; member=(\w+)\n((?:[ \t][^\n]*\n)*)",
    re.MULTILINE,
)
STRING = re.compile(r'^\s*string "(.*)"$', re.MULTILINE)
INTEGER = re.compile(r"^\s*u?int32 (-?\d+)$", re.MULTILINE)


def monitor_command():
    return [
        "dbus-monitor", "--session",
        *(f"interface='{INTERFACE}',member='{member}'" for member in MEMBERS),
    ]


def read_trace(path, offset):
    texts = {}
    events = []
    for message in MESSAGE.finditer(path.read_bytes()):
        context, name, body = message.groups()
        operation = name.decode()
        if operation not in MEMBERS:
            continue
        arguments = body.decode()
        strings = STRING.findall(arguments)
        numbers = [int(number) for number in INTEGER.findall(arguments)]
        if operation == "SetSurroundingText" and strings:
            texts[context] = strings[0]
        if message.start() < offset:
            continue
        event = {"operation": operation}
        if operation.startswith("SetSurroundingText") and len(numbers) >= 2:
            event.update(text=texts.get(context), cursor=numbers[0], anchor=numbers[1])
        elif operation in ("CommitString", "CommitStringWithCursor", "UpdateFormattedPreedit"):
            event["text"] = "".join(strings)
        elif operation == "DeleteSurroundingText" and len(numbers) == 2:
            event.update(offset=numbers[0], length=numbers[1])
        events.append(event)
    return events


def observed_composition(events, expected):
    for event in reversed(events):
        if event.get("text") != expected:
            continue
        if event["operation"] == "UpdateFormattedPreedit":
            return "fcitx-dbus", "preedit"
        if event["operation"] in ("CommitString", "CommitStringWithCursor"):
            return "fcitx-dbus", "committed"
    return None, None


def observed_carets(events, expected):
    reports = [
        (event.get("text"), event.get("cursor"))
        for event in events
        if event["operation"].startswith("SetSurroundingText")
        and event.get("cursor") == event.get("anchor")
    ]
    for report in expected:
        if report not in reports:
            return False
        reports = reports[reports.index(report) + 1:]
    return True
