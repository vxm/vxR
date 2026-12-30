# The meeting

Can a group recover from one person missing a crucial sentence? Can it still make the wrong decision after everyone knows the facts?

Four people need a quiet space for a poetry reading. Mara expects sixty guests and likes the Garden. Ivo has set out eighty chairs there. Bea can offer the quiet Atrium with seventy seats. Nico has just learned that the Garden will be noisy during the reading. Each person starts with only their own report.

## Run the comparison

From the vxR checkout, run either or both commands. The rules run uses the Python standard library on macOS. The model run is optional.

```sh
python3 -B editor/meeting/run.py
editor/meeting/rocket.sh
```

Each prints a new directory under `images/editor/meeting/`. Open its **meeting.html** locally. Step with the arrow keys, jump to the missed line or an objection, or select a line in the transcript. The two columns align by phase and person so a repeat on one side leaves the other side unchanged. The viewer is an observer and can inspect all the facts. A speaker receives only their own evidence.

To compare policies for the same interruption, point `RULES` and `MODEL` at the two printed directories. This uses only the saved logs.

```sh
python3 -B editor/meeting/replay.py "$RULES/masked.jsonl" "$MODEL/masked.jsonl" -o comparison.html
python3 -B editor/meeting/test_meeting.py
```

## What changes between rooms

The only intervention is a simulated burst of trolley noise at Mara's seat during Nico's first report. Seats are fixed in metres. Speech starts at 60 dB at one metre and falls by 20 log₁₀(distance in metres). Background level rises from 37 to 59 dB for the affected earshot. A listener receives the sentence if speech exceeds noise by at least 6 dB. At 2.6 m Mara gets +14.7 dB in the quiet case and −7.3 dB in the masked case. She sees Nico speaking in both cases. These are illustrative thresholds and a scripted visual cue. No audio recording, room acoustics or rendered camera image enters the test.

Mara chooses whether to request one repeat. Each person then privately picks a venue. A tie or a Garden majority triggers an objection from Nico and a counterproposal from Bea, followed by one more ballot. A majority for the quiet Atrium passes. A tie or a majority for the noisy Garden stays on hold. This validity check belongs to the scenario. No real booking occurs.

Reports, objections and the wording of all choices are scripted. The model controls the request for clarification and the individual ballots. The rules baseline asks again if the sound report is missing and switches to the Atrium when it is known. The four seats share one set of model weights and receive separate observations. There is no training, free-form dialogue or persistent personality in this trial.

## Local Rocket-Next setup

The launcher expects the sibling checkout `../rocket-next` (tested at `e5eec30`), the Python runtime bundled with `/Applications/oMLX.app` and [the Qwen2.5-0.5B-Instruct-4bit folder](../README.md#opposing-traffic-and-local-planning) in `editor/build/omlx-models/`. Set `ROCKET_NEXT_ROOT` to change the checkout. The launcher does not download weights, start the normal flight service or connect to an existing Ollama server.

The worker loads Rocket-Next's FastAPI application through its ASGI interface. It checks `/health` and `/agents` before sending one `POST /next` per decision. Four generated seats have empty telemetry watch lists. The read-only `mission_review` route requires `think=true`. The local backend scores two allowed responses without generating hidden reasoning. A reply must match the seat, request, model, action and spoken line and contain no command or recommendation. A failure stops the run.

A private, short-lived Ollama-compatible adapter listens on an ephemeral loopback port. It accepts only the pending prompt and translates the review format into a two-response ranking. NumPy reads the local Q4 weights one projection at a time and computes the language model on CPU. Each answer is scored in both letter positions. The winner has the higher sum of logits across the two orders. An order reversal flags sensitivity even if the aggregate appears decisive.

The launcher lowers process priority, requests single-threaded numerical libraries and allows one meeting worker per checkout. Context is limited to 768 tokens per pass. The macOS worker checks for normal system memory pressure and stops if peak process RSS exceeds 640 MiB at a decision boundary. Allocation can exceed that threshold during a pass. The worker exits after the pair. Studio, OpenGL, the renderer and its binary64 pixel pipeline have no dependency on this experiment.

## Evidence and first result

Every turn is flushed to `quiet.jsonl` or `masked.jsonl`. The logs include each listener's signal level, received facts, available actions, observation text, selected line, order diagnostics, timing and votes. API requests have corresponding IDs in `api.jsonl`. An aborted run keeps its partial evidence. The replay requires an end record. The logs contain the decision evidence and observable actions only.

| Observed in the first paired trial | Quiet room | Masked speech |
| --- | --- | --- |
| Chair asked for a repeat | No | Yes |
| Facts held across all four seats after the check | 16 / 16 | 16 / 16 |
| Initial model vote | Garden 4–0 | Garden 4–0 |
| After the scripted challenge | Garden 3–1 | Garden 3–1 |
| Outcome | Hold | Hold |
| Raw picks changed by reversing options | 8 / 9 | 8 / 9 |
| Rules baseline | Atrium 4–0 | Atrium 4–0 |

Only Bea changed her vote. All 18 decision requests matched the API log. The paired model run peaked at 406.4 MiB process RSS on this Mac. Several decisions had identical evidence across rooms. The 18 calls are correlated observations from one scenario. They do not establish human-like reasoning or reliable sensitivity to sound.
