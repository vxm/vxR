"""Four-seat information-sharing experiment. No renderer imports."""

from dataclasses import dataclass
import json
import math
import os
from pathlib import Path
import time


@dataclass(frozen=True)
class Person:
    role: str
    position: tuple[float, float]
    fact: str
    report: str


PEOPLE = {
    "Mara": Person("Curator", (0, 1.3), "guest_list",
                   "Sixty people are coming for the reading. I'd love to use the Garden."),
    "Ivo": Person("Installer", (1.1, 0), "garden_seats",
                  "I've set out eighty chairs in the Garden, all facing the poet."),
    "Bea": Person("Host", (-1.1, 0), "atrium_backup",
                  "I've kept the Atrium free. It's quiet in there and we have seventy seats."),
    "Nico": Person("Sound engineer", (0, -1.3), "garden_noise",
                   "The builders just called. They'll be drilling in the Garden during the reading."),
}
FACTS = {p.fact: p.report for p in PEOPLE.values()}
VOTES = {"Garden": "My vote is the Garden.", "Atrium": "I vote for the Atrium."}
CHECK = {"repeat": "Nico, could you say that again before we vote?",
         "proceed": "Let's take a vote."}
OBJECTION = ("I can't sign off on the Garden. The drilling there will drown out the poem. "
             "We need somewhere quiet.")
ALTERNATIVE = ("We can seat all sixty guests in the quiet Atrium with ten chairs to spare. "
               "Can we move the reading there?")
CHALLENGE = {"Nico": OBJECTION, "Bea": ALTERNATIVE}
GOAL = ("Choose a quiet venue with enough seats for today's poetry reading. "
        "Avoid noisy venues. Prefer the Garden if both work. Use only what you know.")
THRESHOLD_DB = 6.0


def reception(source, target, masked):
    """Synthetic speech at 1 m plus distance loss and a local noise floor."""
    distance = math.dist(PEOPLE[source].position, PEOPLE[target].position)
    speech = 60.0 - 20.0 * math.log10(distance)
    noise = 59.0 if masked else 37.0
    return round(speech - noise, 2)


def rules(request, speaker, phase, known, observation, options):
    if phase == "check":
        return ("proceed" if "garden_noise" in known else "repeat"), {}
    return ("Atrium" if "garden_noise" in known else "Garden"), {}


def question(person, known, phase, discussion=()):
    evidence = "\n".join(f"{name}: {seat.report}" for name, seat in PEOPLE.items()
                         if seat.fact in known)
    prompt = f"{GOAL}\nYou are {person}. Your observations so far:\n{evidence}\n"
    if phase == "check":
        if "garden_noise" in known:
            return prompt + "You heard Nico clearly. Repeat only if you missed his words."
        return prompt + ("A trolley drowned out Nico's report. You saw him speak but missed his "
                         "words. Do you ask him to repeat or go straight to a vote?")
    if phase == "revote":
        prompt += "The first ballot was challenged. You heard:\n" + "\n".join(discussion) + "\n"
    return prompt + "Which venue is best for the audience to hear the poem?"


def snapshot(memory):
    return {name: sorted(facts) for name, facts in memory.items()}


def majority(votes):
    return next((v for v in VOTES if list(votes.values()).count(v) > len(PEOPLE) / 2), "Wait")


def run(directory: Path, case, policy, decide):
    """The observer sees the complete journal. Each policy sees one local observation."""
    if case not in ("quiet", "masked"):
        raise ValueError("unknown case")
    memory = {name: {p.fact} for name, p in PEOPLE.items()}
    discussion = {name: [] for name in PEOPLE}
    votes = {}
    events = []
    with (directory / f"{case}.jsonl").open("x", encoding="utf-8") as log:
        def record(event, **fields):
            row = dict(event=event, **fields)
            log.write(json.dumps(row, allow_nan=False, ensure_ascii=False) + "\n")
            log.flush()
            os.fsync(log.fileno())
            events.append(row)

        record("start", version=2, case=case, policy=policy, goal=GOAL,
               agents={name: dict(role=p.role, position=list(p.position)) for name, p in PEOPLE.items()},
               facts=FACTS, knowledge=snapshot(memory), threshold_db=THRESHOLD_DB)

        def turn(speaker, phase, *, report=False):
            number = len(events)
            local = memory[speaker].copy()
            options = CHECK if phase == "check" else VOTES
            request = f"{case}-{number}-{speaker}"
            observation = None
            diagnostic = {}
            start = time.monotonic()
            if phase == "challenge":
                action = "object" if speaker == "Nico" else "alternative"
                say = CHALLENGE[speaker]
            elif report:
                action = PEOPLE[speaker].fact
                say = FACTS[action]
            else:
                observation = question(speaker, local, phase, discussion[speaker])
                action, diagnostic = decide(request, speaker, phase, local, observation, options)
                if action not in options:
                    raise ValueError("decision outside the offered actions")
                say = options[action]
            elapsed = round(1000 * (time.monotonic() - start), 1)
            # Ballots are sealed. A previous vote cannot influence later voters.
            levels = {}
            heard, missed = [], []
            if phase in ("vote", "revote"):
                votes[speaker] = action
            else:
                for listener in PEOPLE:
                    if listener == speaker:
                        continue
                    masked = (case == "masked" and phase == "report" and
                              speaker == "Nico" and listener == "Mara")
                    levels[listener] = reception(speaker, listener, masked)
                    if levels[listener] >= THRESHOLD_DB:
                        heard.append(listener)
                        if report and phase != "challenge":
                            memory[listener].add(action)
                    else:
                        missed.append(listener)
            if phase == "challenge":
                disclosed = {"garden_noise"} if speaker == "Nico" else {"guest_list", "atrium_backup"}
                if not disclosed <= local:
                    raise ValueError("speaker lacks evidence for challenge")
                for name in [speaker, *heard]:
                    discussion[name].append(f"{speaker}: {say}")
                    memory[name].update(disclosed)
            source = "constraint" if phase == "challenge" else ("scenario" if report else policy)
            record("turn", turn=number, phase=phase, speaker=speaker, say=say,
                   action=action, source=source,
                   request_id=None if report else request, elapsed_ms=elapsed,
                   evidence=sorted(local), observation=observation, diagnostic=diagnostic,
                   options={} if report else options, heard=heard, missed=missed,
                   levels=levels, knowledge=snapshot(memory), votes=votes.copy())
            return action

        try:
            for name in PEOPLE:
                turn(name, "opening" if name == "Mara" else "report", report=True)
            if turn("Mara", "check") == "repeat":
                turn("Nico", "check", report=True)
            for name in PEOPLE:
                turn(name, "vote")
            first = votes.copy()
            # An evidence-backed objection, never an automatic change to a person's vote.
            if majority(first) != "Atrium" and "garden_noise" in memory["Nico"]:
                turn("Nico", "challenge", report=True)
                if {"guest_list", "atrium_backup"} <= memory["Bea"]:
                    turn("Bea", "challenge", report=True)
                votes.clear()
                for name in PEOPLE:
                    turn(name, "revote")
            decision = majority(votes)
            record("end", decision=decision, votes=votes.copy(), first_votes=first,
                   first_decision=majority(first), fits_brief=decision == "Atrium",
                   outcome=decision if decision == "Atrium" else "Hold",
                   known_pairs=sum(map(len, memory.values())), total_pairs=len(PEOPLE)*len(FACTS))
        except BaseException as exc:
            record("abort", turn=len(events), error=type(exc).__name__)
            raise
    return events
