"""Rocket-Next meeting with private, source-backed beliefs and frozen-input replays."""

from dataclasses import replace
import json
import os
from pathlib import Path
import time

from beliefs import (FACTS, PRIVATE, SOURCES, THRESHOLD, catalogue, initial_records,
                     share, snapshot, without)
from discussion import BALLOT, peak_mib
from meeting import PEOPLE, GOAL, THRESHOLD_DB, reception


def prompt_for(state, history, cards=(), *, speak=False, sources=SOURCES, likely_first=False):
    """Construct a single participant's input without the observer's complete brief."""
    lines = [GOAL, "Your records (confidence in each statement):"]
    for fact, probability in state["probabilities"].items():
        reports = [key for key in sources if key in state["sources"] and sources[key].fact == fact]
        if not reports:
            lines.append(f"Unknown: {FACTS[fact]}.")
            continue
        # Present the complementary event without changing the underlying facts,
        # source ratings, transcript, or the independent recommendation.
        complement = likely_first and probability < 0.5
        claim = FACTS[fact]
        if complement:
            probability = 1 - probability
            claim = ("The Garden will be noisy during the reading" if fact == "garden_quiet"
                     else "It is false that " + claim)
        evidence = ", ".join(f"{sources[k].label} {'for' if sources[k].supports != complement else 'against'} "
                             f"{sources[k].reliability:.0%}" for k in reports)
        lines.append(f"{claim}: {probability:.1%} ({evidence}).")
    if history:
        lines.append("Conversation (unverified remarks):")
        lines.extend(f'{person}: {json.dumps(line, ensure_ascii=False)}' for _, person, line in history)
    if speak:
        if cards:
            lines.extend(f"{sources[k].label}: {sources[k].claim()}." for k in cards)
            lines.append("What does this report mean for our choice of venue? Speak to the group.")
        else:
            lines.append("Do you agree with the others? Give your own recommendation and a reason.")
    else:
        lines.append("Which venue do you choose for the reading?")
    return "\n".join(lines)


def run_beliefs(directory: Path, decide, *, likely_first=False):
    records = initial_records()
    initial = snapshot(records)
    history = {name: [] for name in PEOPLE}
    events, votes, unstable = [], {}, {}
    started = time.monotonic()
    request_count = 0
    with (directory / "beliefs.jsonl").open("x", encoding="utf-8") as log:
        def record(event, **fields):
            row = dict(event=event, **fields)
            log.write(json.dumps(row, allow_nan=False, ensure_ascii=False) + "\n")
            log.flush()
            os.fsync(log.fileno())
            events.append(row)

        record("start", version=1, case="beliefs", goal=GOAL, facts=FACTS, threshold=THRESHOLD,
               likely_first=likely_first,
               agents={n: dict(role=p.role, position=list(p.position)) for n, p in PEOPLE.items()},
               sources=catalogue(), states=initial, hearing_threshold_db=THRESHOLD_DB,
               masked=dict(speaker="Nico", listener="Mara", turn=4),
               relay=dict(speaker="Bea", source="notice", turn=7))

        def ask(name, stage, state, chat, cards=(), sources=SOURCES):
            nonlocal request_count
            request_count += 1
            request = f"beliefs-{request_count}-{name}"
            speak = stage == "speak"
            observation = prompt_for(state, chat, cards, speak=speak, sources=sources,
                                     likely_first=likely_first)
            options = None if speak else BALLOT
            fields = dict(request_id=request, speaker=name, stage=stage)
            record("request", **fields, observation=observation, options=options,
                   context_turns=[turn for turn, _, _ in chat], state=state, cards=list(cards))
            start = time.monotonic()
            result, diagnostic = decide(request, name, stage, set(state["sources"]), observation, options)
            elapsed = round(1000 * (time.monotonic() - start), 1)
            if not speak and result not in BALLOT:
                raise ValueError("invalid ballot")
            record("response", **fields, result=result, elapsed_ms=elapsed,
                   diagnostic=diagnostic, peak_mib=peak_mib())
            return result, diagnostic

        def ballot(stage, states, *, chat=False, sources=SOURCES):
            choices, sensitive = {}, []
            for name in PEOPLE:
                local = history[name] if chat else []
                result, diagnostic = ask(name, stage, states[name], local, sources=sources)
                choices[name] = result
                if diagnostic["forward"] != diagnostic["reverse"]:
                    sensitive.append(name)
            record("ballot", stage=stage, votes=choices, unstable=sensitive)
            print(stage, choices, flush=True)
            return choices, sensitive

        try:
            votes["initial"], unstable["initial"] = ballot("initial", initial)
            for index in range(8):
                turn = index + 1
                speaker = list(PEOPLE)[index % 4]
                # Evidence follows a disclosed schedule, independent of model wording.
                cards = [PRIVATE[speaker]] if turn <= 4 else []
                if turn == 7 and "notice" in records[speaker]:
                    cards = ["notice"]
                say, diagnostic = ask(speaker, "speak", snapshot(records)[speaker],
                                      history[speaker], cards)
                levels = {n: reception(speaker, n, turn == 4 and n == "Mara")
                          for n in PEOPLE if n != speaker}
                heard = [n for n in levels if levels[n] >= THRESHOLD_DB]
                missed = [n for n in levels if n not in heard]
                records, changes = share(records, speaker, cards, heard)
                if say.casefold().strip(" .!\"'") != "pass":
                    for name in [speaker, *heard]:
                        history[name].append((turn, speaker, say))
                states = snapshot(records)
                record("speech", turn=turn, speaker=speaker, say=say, round=1 + index // 4,
                       heard=heard, missed=missed, levels=levels, cards=cards, updates=changes,
                       states=states, diagnostic=diagnostic, request_id=f"beliefs-{request_count}-{speaker}")
                print(f"{turn}. {speaker}: {say}", flush=True)
                if turn in (4, 8):
                    stage = "round1" if turn == 4 else "final"
                    votes[stage], unstable[stage] = ballot(stage, states, chat=True)

            # Cross the original and final evidence with silence and a frozen transcript.
            votes["evidence_only"], unstable["evidence_only"] = ballot("evidence_only", states)
            votes["initial_with_chat"], unstable["initial_with_chat"] = ballot(
                "initial_with_chat", initial, chat=True)

            # Drop all copies of an origin. These checks never feed back into the meeting.
            controls, probes = {}, {}
            for key in SOURCES:
                changed = snapshot(without(records, key))
                controls[key] = {n: s["recommendation"] for n, s in changed.items()}
                record("omit", source=key, states=changed)
                if key in ("notice", "soundcheck", "chairs"):
                    probe, sensitive = ballot("without_" + key, changed)
                    probes[key] = dict(votes=probe, unstable=sensitive)
            weaker = dict(SOURCES, notice=replace(SOURCES["notice"], reliability=0.55))
            changed = snapshot(records, weaker)
            record("weaken", source="notice", reliability=0.55, states=changed)
            probe, sensitive = ballot("weaker_notice", changed, sources=weaker)
            probes["weaker_notice"] = dict(votes=probe, unstable=sensitive)
            record("end", votes=votes, unstable=unstable, controls=controls, probes=probes,
                   requests=request_count, peak_mib=peak_mib(),
                   elapsed_ms=round(1000 * (time.monotonic() - started), 1))
        except BaseException as exc:
            record("abort", request_number=request_count, error=type(exc).__name__, peak_mib=peak_mib())
            raise
    return events
