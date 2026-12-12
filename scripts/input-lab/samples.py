"""Read probe snapshots and observe the private lab editors."""
import time
from pathlib import Path

PROBE = Path("probe.tsv")


def wait_for_settled_editor(server):
    """Require live, consistent observations, independent of the expected text."""
    start = time.monotonic()
    trial = server.trial["id"]
    previous = server.report
    stable = None
    # Both widget and DOM reporters run about every 20 ms. Under load the
    # client may still be applying a burst after our usual 200 ms pause.
    time.sleep(0.2)
    while time.monotonic() - start < 3:
        report = server.report
        if report is previous or report.get("trial") != trial or not report.get("states"):
            time.sleep(0.01)
            continue
        previous = report
        states = report["states"]
        last = states[-1]
        if not last["active"]:
            raise RuntimeError("editor lost focus")
        # The final DOM sample has a new timestamp on every heartbeat.
        # The length also catches an edit undone between two samples.
        observed = (len(states), last["text"], last["cursor"], last["selection"],
                    last.get("preedit"))
        now = time.monotonic()
        if observed != stable:
            stable, since, count = observed, now, 1
        else:
            count += 1
            if count >= 3 and now - since >= 0.08:
                return round(1000 * (now - start))
    raise RuntimeError("editor stopped reporting or did not settle within 3 seconds")


def snapshot(line):
    usec, key, frontend, program, focused, context, flags, surrounding, valid, cursor, anchor, text = line.split("\t")
    return dict(usec=int(usec), key=key, frontend=frontend, program=program, focused=bool(int(focused)),
                context=context, flags=hex(int(flags)),
                surrounding=bool(int(surrounding)), valid=bool(int(valid)),
                cursor=int(cursor), anchor=int(anchor), text=bytes.fromhex(text).decode())
