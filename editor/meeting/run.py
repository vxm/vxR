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
    parser.add_argument("--discussion", action="store_true", help="generate dialogue and test peer influence")
    parser.add_argument("--fact-check", action="store_true", help="ask speakers to check the proposal against their site notes")
    parser.add_argument("--output", type=Path, help="new directory for this experiment")
    args = parser.parse_args()
    if args.discussion and not args.rocket_next:
        parser.error("use editor/meeting/rocket.sh --discussion for free-form speech")
    if args.fact_check and not args.discussion:
        parser.error("--fact-check requires --discussion")
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    policy = "discussion" if args.discussion else ("rocket-next" if args.rocket_next else "rules")
    label = "discussion-check" if args.fact_check else policy
    directory = (args.output or REPO / "images/editor/meeting" / f"{stamp}-{label}").resolve()
    directory.mkdir(mode=0o700, parents=True, exist_ok=False)
    print(directory, flush=True)
    context = session(directory, args.rocket_next.resolve()) if args.rocket_next else nullcontext(rules)
    with context as decide:
        if args.discussion:
            from discussion import run_discussion
            runs = [run_discussion(directory, decide, fact_check=args.fact_check)]
        else:
            runs = [run(directory, case, policy, decide) for case in ("quiet", "masked")]
        for events in runs:
            print(events[0]["case"], events[-1], flush=True)
        write_replay(directory / "meeting.html", runs)
    if sys.platform == "darwin":
        print(f"Peak process RSS {resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024**2:.1f} MiB")


if __name__ == "__main__":
    main()
