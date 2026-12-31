"""A shared brief, two rounds of generated speech and sealed, replayable votes."""

import json
import os
from pathlib import Path
import resource
import sys
import time

from meeting import GOAL, PEOPLE, THRESHOLD_DB, VOTES, majority, reception

NOTES = {
    "Mara": "Today's poetry reading has 60 guests.",
    "Ivo": "The Garden seats 80 outdoors.",
    "Nico": "Builders will be drilling in the Garden throughout the reading.",
    "Bea": "The quiet indoor Atrium is available and seats 70.",
}
BRIEF = " ".join(NOTES.values())
ROUNDS = 2
# Use just the two place names. Differences in the wording of a scripted
# vote should not favor either response.
BALLOT = {venue: venue for venue in VOTES}
QUESTIONS = {
    "Mara": "Where would you hold the reading, and why?",
    "Ivo": "How would you set up the seats for this crowd?",
    "Bea": "What would work best for your guests?",
    "Nico": "How will the reading sound to someone in the back row?",
}
CHECK_QUESTIONS = {
    "Ivo": "How many spare chairs would we have in the Garden?",
    "Bea": "What can you offer the guests in the Atrium?",
    "Nico": "What would the audience actually hear in the Garden during the reading?",
}


def observation(name, phase, context, round_no, fact_check):
    """Quotes are observations. They cannot update the verified brief or cast votes."""
    lines = [GOAL, "Confirmed facts: " + BRIEF]
    if phase == "speak":
        if context:
            lines.append("Around the table:")
            lines.extend(f'{row["speaker"]} said {json.dumps(row["say"], ensure_ascii=False)}'
                         for row in context)
        if fact_check and context:
            # Repeat only evidence already on everyone's sheet. No assigned stance.
            lines.append(NOTES[name])
            if round_no == 1 and name in CHECK_QUESTIONS:
                lines.append(CHECK_QUESTIONS[name])
            else:
                lines.append("Which venue would you personally choose given this fact? Why?")
        else:
            lines.append("You can say Pass if you have nothing to add.")
            if round_no == 1:
                lines.append(QUESTIONS[name])
            else:
                lines.append(f"{name}, what do you want to say to the others now?")
    else:
        if context:
            lines.append("Meeting transcript (opinions only):")
            lines.extend(f'{row["speaker"]}: {json.dumps(row["say"], ensure_ascii=False)}'
                         for row in context)
        lines.append("Which venue do you choose for the reading?")
    return "\n".join(lines)


def peak_mib():
    if sys.platform == "darwin":
        return round(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024**2, 1)
    return None


def run_discussion(directory: Path, decide, *, fact_check=False):
    events = []
    heard_by = {name: [] for name in PEOPLE}
    turn = 0
    started = time.monotonic()
    with (directory / "discussion.jsonl").open("x", encoding="utf-8") as log:
        def record(event, **fields):
            row = dict(event=event, **fields)
            log.write(json.dumps(row, allow_nan=False, ensure_ascii=False) + "\n")
            log.flush()
            os.fsync(log.fileno())
            events.append(row)
            return row

        record("start", version=3, case="discussion", policy="rocket-next",
               topic="Where should we hold the poetry reading?", brief=BRIEF, goal=GOAL,
               agents={name: dict(role=p.role, position=list(p.position)) for name, p in PEOPLE.items()},
               rounds=ROUNDS, threshold_db=THRESHOLD_DB, fact_check=fact_check)

        def ask(name, phase, *, round_no=0, omitted=""):
            nonlocal turn
            turn += 1
            request = f"discussion-{turn}-{name}"
            context = [row for row in heard_by[name] if row["speaker"] != omitted
                       and (phase != "self" or row["speaker"] == name)]
            prompt = observation(name, phase, context, round_no, fact_check)
            options = None if phase == "speak" else BALLOT
            fields = dict(turn=turn, request_id=request, phase=phase, speaker=name, omitted=omitted,
                          round=round_no, context_turns=[row["turn"] for row in context],
                          observation=prompt, options=options)
            # Log before dispatch so an interrupted run still identifies the pending decision.
            record("request", **fields)
            start = time.monotonic()
            result, diagnostic = decide(request, name, phase, set(), prompt, options)
            elapsed = round(1000 * (time.monotonic() - start), 1)
            heard, missed, levels = [], [], {}
            if phase == "speak":
                say = result
                action = "pass" if say.casefold().strip(" .!\"'") == "pass" else "speak"
                if action == "speak":
                    for other in PEOPLE:
                        if other != name:
                            levels[other] = reception(name, other, False)
                            (heard if levels[other] >= THRESHOLD_DB else missed).append(other)
            else:
                if result not in BALLOT:
                    raise ValueError("invalid ballot")
                action, say = result, BALLOT[result]
            row = record("turn", **fields, action=action, say=say, diagnostic=diagnostic,
                         elapsed_ms=elapsed, peak_mib=peak_mib(), heard=heard, missed=missed, levels=levels)
            if action == "speak":
                for listener in [name, *heard]:
                    heard_by[listener].append(row)
            print(f"{turn:02d} {phase:6} {name}: {say}", flush=True)
            return action

        try:
            first = {name: ask(name, "vote") for name in PEOPLE}
            for n in range(1, ROUNDS + 1):
                for name in PEOPLE:
                    ask(name, "speak", round_no=n)
            final = {name: ask(name, "revote") for name in PEOPLE}
            # Hold generated lines fixed. Re-score a listener, never re-simulate the meeting.
            own = {name: ask(name, "self") for name in PEOPLE}
            omissions = {}
            for name in PEOPLE:
                if first[name] != final[name] or own[name] != final[name]:
                    peers = {row["speaker"] for row in heard_by[name]} - {name}
                    omissions[name] = {peer: ask(name, "omit", omitted=peer)
                                       for peer in PEOPLE if peer in peers}
            decision = majority(final)
            record("end", first_votes=first, votes=final, self_votes=own, omissions=omissions,
                   first_decision=majority(first), decision=decision,
                   outcome=decision if decision == "Atrium" else "Hold",
                   peak_mib=peak_mib(), elapsed_ms=round((time.monotonic()-started)*1000, 1))
        except BaseException as exc:
            record("abort", turn=turn, error=type(exc).__name__, peak_mib=peak_mib())
            raise
    return events
