"""Compare a quiet meeting and a masked sentence. Defaults to no model."""

import argparse
from contextlib import nullcontext
import datetime
from pathlib import Path
import resource
import sys

from meeting import run, rules
from replay import write_replay
from rocket import REPO, session


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rocket-next", type=Path, metavar="CHECKOUT")
    parser.add_argument("--output", type=Path, help="new directory for this experiment")
    args = parser.parse_args()
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    policy = "rocket-next" if args.rocket_next else "rules"
    directory = (args.output or REPO / "images/editor/meeting" / f"{stamp}-{policy}").resolve()
    directory.mkdir(mode=0o700, parents=True, exist_ok=False)
    print(directory, flush=True)
    context = session(directory, args.rocket_next.resolve()) if args.rocket_next else nullcontext(rules)
    with context as decide:
        runs = []
        for case in ("quiet", "masked"):
            events = run(directory, case, policy, decide)
            runs.append(events)
            print(case, events[-1], flush=True)
        write_replay(directory / "meeting.html", runs)
    if sys.platform == "darwin":
        print(f"Peak process RSS {resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024**2:.1f} MiB")


if __name__ == "__main__":
    main()
