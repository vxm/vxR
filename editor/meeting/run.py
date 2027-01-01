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
    parser.add_argument("--beliefs", action="store_true", help="track private evidence and replay source changes")
    parser.add_argument("--likely-first", action="store_true", help="describe whichever side of a belief is more probable")
    parser.add_argument("--fact-check", action="store_true", help="ask speakers to check the proposal against their site notes")
    parser.add_argument("--output", type=Path, help="new directory for this experiment")
    args = parser.parse_args()
    if args.beliefs and (not args.rocket_next or args.discussion or args.fact_check):
        parser.error("use editor/meeting/rocket.sh --beliefs as a separate experiment")
    if args.likely_first and not args.beliefs:
        parser.error("--likely-first requires --beliefs")
    if args.discussion and not args.rocket_next:
        parser.error("use editor/meeting/rocket.sh --discussion for free-form speech")
    if args.fact_check and not args.discussion:
        parser.error("--fact-check requires --discussion")
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    policy = "discussion" if args.discussion else ("rocket-next" if args.rocket_next else "rules")
    label = "discussion-check" if args.fact_check else policy
    if args.beliefs:
        label = "beliefs-likely" if args.likely_first else "beliefs"
    directory = (args.output or REPO / "images/editor/meeting" / f"{stamp}-{label}").resolve()
    directory.mkdir(mode=0o700, parents=True, exist_ok=False)
    print(directory, flush=True)
    context = session(directory, args.rocket_next.resolve()) if args.rocket_next else nullcontext(rules)
    with context as decide:
        if args.beliefs:
            from belief_meeting import run_beliefs
            runs = [run_beliefs(directory, decide, likely_first=args.likely_first)]
        elif args.discussion:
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
