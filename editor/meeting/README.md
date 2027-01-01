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

## Private beliefs

Each person starts with a private copy of the attendance estimate, two seating plans and yesterday's Garden walkthrough. Mara also has the ticket count, Ivo has a chair inspection, Bea has an Atrium sound check and Nico has a drilling notice. Only the observer can see all four files at once.

```sh
editor/meeting/rocket.sh --beliefs
editor/meeting/rocket.sh --beliefs --likely-first
```

Run sequentially. Each run creates its own `beliefs.jsonl`, `api.jsonl` and `meeting.html` in the printed directory. To rebuild a replay without inference, run `python3 -B editor/meeting/replay.py "$RUN/beliefs.jsonl" -o replay.html` with `RUN` set to a completed directory.

Select **Missed report** to see what Mara missed. Select **Relay** to see what changed when Bea repeated the record. The first four speakers each share their own document, then Bea relays Nico's notice in round two. This schedule and the trolley noise are part of the experiment. The model generates remarks and votes. Generated text can contradict the attached record, but it cannot add a source, change a rating or write into someone else's file.

### Confidence and decisions

Five binary propositions cover attendance, each room's capacity and whether each will be quiet. Each starts at even odds. The source ratings are assumptions for a toy experiment. We assume independent origins and equal error rates in either direction. A source with reliability `r` multiplies odds by `r / (1 - r)` if it supports the proposition and by its reciprocal if it disputes it. The code sums log odds in binary64. Each origin counts once, even when a new speaker passes along the record. Different records can still share a real-world cause, so treating them as independent could overstate confidence.

The **rule** requires at least 75% support for attendance, sufficient capacity and quiet. Both listed capacities exceed the expected 60 guests. It favors the Garden if both qualify and waits if neither qualifies. The **model** gets the evidence and chooses between the two venue names. It never receives the rule's recommendation. The model can disagree and has no abstention option. A difference between its two option scores measures a preference in that prompt. It is separate from confidence in the source.

The two presentations describe the same underlying probabilities. The default always states the original proposition. With `--likely-first`, 7.5% support for a quiet Garden becomes 92.5% support for a noisy Garden, with supporting and opposing labels reversed. Generated remarks may then diverge, so compare the evidence-only ballots to isolate wording.

### Replaying the evidence

* Model votes are private at opening, after the first round and after the second. The observer journal records local inputs before dispatch, replies, both ballot orders and score differences, the relay route, audience, confidence updates, runtime and peak process memory. The ordinary transcript never contains a ballot.
* **Evidence only** removes every utterance while retaining final records. **Initial + chat** restores opening records with each person's final transcript. A transcript can still mention a fact missing from the records.
* The rule is recalculated without each original and all its copies. The model separately revotes without conversation after removing the drilling notice, the sound check or the chair inspection, one at a time. A final probe changes only the notice rating to 55%. None of these replays modifies the live beliefs.

The reliability slider uses the final records and recalculates only the rule. Yesterday's walkthrough starts the Garden at 80% confidence in quiet, or 4 to 1 odds. A conflicting notice of reliability `r` changes those odds to `4 × (1 − r) / r`. At the 75% confidence threshold, the required odds are 3 to 1. The Garden qualifies through `r = 4/7` (about 57.14%). Above that, the rule recommends the Atrium if its capacity and quiet are adequately supported. Without the sound check, or without the Atrium floor plan, the rule waits. These thresholds describe the experiment's assumptions and cannot measure human trust.

In [the first two runs](../INSTANCE_RESEARCH.md#which-evidence-changes-a-private-decision), the rule ended with four recommendations for the Atrium while the local model kept voting for the Garden. The fixed wording run took 189.6 seconds at 505.8 MiB peak process RSS. The likely-first run took 169.1 seconds at 518.1 MiB. Both used the small CPU worker sequentially.

## Free-form discussion

Run `editor/meeting/rocket.sh --discussion` from vxR. Open `meeting.html` in the printed directory. Select **First words** to read the exchange. Click a line to see who heard it and which earlier remarks that speaker received. Select any private ballot to see its input and both option orders. All results are visible to the observer.

This is a separate test of discussion after everyone has the same information. The four people read the same brief about the seats, guests and drilling. They cast private ballots, speak twice in seating order, then vote again. The chair gets an open question about the venue. The installer, host and sound engineer get questions about their work. In the second round everyone can respond to the conversation. Each turn can be a new sentence or a pass. No rule supplies an objection, forces agreement or changes anyone's vote.

Run `editor/meeting/rocket.sh --discussion --fact-check` to keep the same opening and ballots while changing the discussion prompts. Once someone has spoken, each speaker gets a reminder from the shared brief. The first three responses address spare chairs, the indoor option and what the audience would hear. The second round asks for individual recommendations. The exact questions appear in the replay. This is a test of guided discussion. The moderator chooses the topics and the model supplies the replies.

Speech uses the model's vocabulary. Votes are restricted to the two place names and scored in both orders. Earlier ballots never enter anyone's prompt. The room is quiet. Each person receives their own remarks and the remarks that meet the hearing threshold at their seat. Quoted speech can be wrong. It stays separate from the confirmed facts.

### How to read a change of mind

* **Before** uses the brief alone. **After** adds the remarks available to that person.
* **Self only** keeps the brief and just the voter's own remarks. A change here can come from seeing one's own words again.
* **Remove one voice** repeats a ballot without one other person's lines. It runs for voters whose final answer differed from their first or self-only vote. Other replies stay fixed, including any echoes of the omitted person.
* A star marks a raw pick that flipped when the order of the labels changed. All seats share the same model. Treat a flip after discussion as sensitivity to a transcript. Establishing persuasion would require further controls for order, repetition, context length and wording.

The observer log `discussion.jsonl` saves a request before inference and its result afterwards. It records the prompt, heard turn IDs, replies, simulated levels, timing, memory high-water marks, ballot diagnostics and decoder stop conditions. `api.jsonl` links the Rocket-Next calls by request ID. The request log excludes transport nonces and private model reasoning. Rebuild a viewer from a completed observer log without running the model again.

```sh
python3 -B editor/meeting/replay.py "$MODEL/discussion.jsonl" -o discussion.html
python3 -B -m unittest discover -s editor/meeting -p 'test_*.py'
editor/meeting/rocket.sh --test-decoder
```

The last command is a separate, optional CPU integration test. It checks cached attention against full-context computation with the local weights. Run it when the model worker is idle.

### What changed after discussion

We tested four iterations with Qwen2.5-0.5B-Instruct-4bit on CPU. The opening and facts were identical in the open discussion and both fact-check trials. The pilot used a general opening prompt and different ballot phrasing. The launcher reproduces the open discussion and the last fact-check setup. The two other rows document development trials.

| Trial | What happened in the discussion | Time | Peak RSS |
| --- | --- | ---: | ---: |
| Pilot | The opening echoed the prompt. The other seats copied it. | 161.0 s | 497.0 MiB |
| Open discussion | Mara called the Garden quiet. Ivo and Nico passed in the first round. | 105.3 s | 449.0 MiB |
| General fact check | Three people replied “Your site note is correct.” | 121.8 s | 488.0 MiB |
| Concrete fact checks | Bea mentioned the quieter Atrium but credited Ivo incorrectly. Nico predicted clear sound despite the drilling. Three remarks reached the token limit. | 170.6 s | 494.7 MiB |

All initial and final votes favored the Garden. No speaker produced a clear challenge about the drilling. The outcome stayed on hold. In the last run Bea chose the Atrium when shown only her own remarks. Removing Mara, Ivo or Nico individually from the full transcript left Bea choosing the Garden each time. We ran the self-only comparison **after** the meeting, so it could not influence the final vote.

Across 32 speaking turns and 51 ballot requests we matched all 83 replies to the local API log. Every ballot's two raw picks favored the first position. The aggregated scores show one response to changing the transcript, with no reliable evidence of persuasion. Repeated turns, shared weights and identical inputs mean these are correlated observations.

## What changes between rooms

The only intervention is a simulated burst of trolley noise at Mara's seat during Nico's first report. Seats are fixed in metres. Speech starts at 60 dB at one metre and falls by 20 log₁₀(distance in metres). Background level rises from 37 to 59 dB for the affected earshot. A listener receives the sentence if speech exceeds noise by at least 6 dB. At 2.6 m Mara gets +14.7 dB in the quiet case and −7.3 dB in the masked case. She sees Nico speaking in both cases. These are illustrative thresholds and a scripted visual cue. No audio recording, room acoustics or rendered camera image enters the test.

Mara chooses whether to request one repeat. Each person then privately picks a venue. A tie or a Garden majority triggers an objection from Nico and a counterproposal from Bea, followed by one more ballot. A majority for the quiet Atrium passes. A tie or a majority for the noisy Garden stays on hold. This validity check belongs to the scenario. No real booking occurs.

In the original paired test, reports, objections and the wording of all choices are scripted. The model controls the request for clarification and the individual ballots. The rules baseline asks again if the sound report is missing and switches to the Atrium when it is known. The four seats share one set of model weights and receive separate observations. There is no training or persistent personality.

## Local Rocket-Next setup

The launcher expects the sibling checkout `../rocket-next` (tested at `e5eec30`), the Python runtime bundled with `/Applications/oMLX.app` and [the Qwen2.5-0.5B-Instruct-4bit folder](../README.md#opposing-traffic-and-local-planning) in `editor/build/omlx-models/`. Set `ROCKET_NEXT_ROOT` to change the checkout. The launcher does not download weights, start the normal flight service or connect to an existing Ollama server.

The worker loads Rocket-Next's FastAPI application through its ASGI interface. It checks `/health` and `/agents` before sending one `POST /next` per decision or speaking turn. Four generated seats have empty telemetry watch lists. The read-only `mission_review` route requires `think=true`. The local backend produces only public speech or a ballot. A reply must match the seat, request, model, action and spoken line and contain no command or recommendation. A failure stops the run.

A private, short-lived Ollama-compatible adapter listens on an ephemeral loopback port. It accepts only the pending prompt and translates the review format into a request for speech or a two-response ranking. NumPy reads the local Q4 weights one projection at a time and computes the language model on CPU. Both ballot options are scored in both letter positions. The winner has the higher sum of logits across the two orders. An order reversal flags sensitivity even if the aggregate appears decisive.

The launcher lowers process priority, requests single-threaded numerical libraries and allows one meeting worker per checkout. Context is limited to 768 tokens per pass. The macOS worker checks for normal system memory pressure and stops if peak process RSS exceeds 640 MiB at a decision boundary. Allocation can exceed that threshold during a pass. The worker exits after each experiment. Studio, OpenGL, the renderer and its binary64 pixel pipeline have no dependency on this experiment.

For a discussion turn the adapter generates tokens greedily until the end of a sentence, a line break, a stop token or the 36-token limit. It checks memory before every token, keeps a key and value cache for that line alone and scores the vocabulary in blocks of 4,096 rows. A six-token copy guard blocks exact continuations from the input or the current reply. The log records where it applied. This guard can also affect legitimate quotations.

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
