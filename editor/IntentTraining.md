# Inferring a private floor priority

An observer asks which of three priorities could explain another speaker's behaviour during an overlap. A missing viewpoint or a slow reaction can also explain why someone keeps speaking. The model therefore reports all three probabilities and can abstain.

## What the observer learns

[IntentObservation.cpp](IntentObservation.cpp) measures two things locally. How long did both voices appear active? Did the incoming speaker stop first? The observer may be the original speaker or a bystander. If the original speaker finishes first, the observer knows only a lower bound on how long the incoming speaker would have continued.

Overlaps shorter than 100 ms and missing cues leave the prior at one third per goal. Otherwise the overlap rounds to the nearest 50 ms, with a final bin at 800 ms and above. [IntentPolicy.h](IntentPolicy.h) looks up the matching stop or continuation row in [the learned table](IntentCounts.h). For each goal the estimate is `(count + 1) / (row total + 3)`. A named inference requires at least 15 training observations in the row and at least 70% probability for one goal. Agent identity, private priorities, repair scores, the notice and final votes never enter that lookup.

## Independent synthetic performances

[train_intent.cpp](train_intent.cpp) runs the same [handoff policy](RepairTraining.md) as Interaction Lab. It chooses one incoming speaker and one of the three other seats uniformly. Each performance runs under neutral, protect and press with all other inputs fixed. The other incoming speaker stays neutral. When no recognition event occurs, all goals take identical actions, so one simulation supplies all three observations. This gives a balanced prior over the three configured priorities and avoids counting three witnesses of the same event as independent evidence.

The generator draws reaction delays from 200–1500 ms, early starts from 0–1000 ms, requests from 700–2100 ms and replies from 1100–3000 ms. Each pair of seats has a symmetric path with a 2–10 ms lag. A visible path occurs 80% of the time and has a signal-to-noise ratio of 8–24 dB. Other paths have −3 to 16 dB. These are synthetic signal conditions. The trainer reads no recordings or replay labels.

Training used 524,288 performances starting at seed 311000000. Each priority supplied 70,513 usable observations. The holdout used 131,072 new performances starting at 511000000. Of those, 17,525 supplied a usable observation for each goal. The three observations within each performance are matched and correlated.

## Holdout results

| Local evidence | Observations | Named inferences | Correct among answers |
|---|---:|---:|---:|
| Incoming speaker stopped first | 436 | 239 | 237 |
| Continued, rounded overlap under 250 ms | 48,215 | 0 | — |
| Continued, rounded overlap at least 250 ms | 3,924 | 0 | — |
| All usable observations | 52,575 | 239 | 237 |

Coverage was **0.45%** of usable observations and **54.8%** of observed stops. The 239 answers averaged 98.46% confidence and 99.16% were correct. Forcing a choice on every usable observation would have yielded 33.95% accuracy. The mean multiclass Brier score, summing squared errors across the three goals, was 0.66273 compared with 0.66667 for a uniform prior. Most overlaps reveal very little.

| Incoming speaker stopped after | Highest estimate | Decision | Holdout matches for leading goal |
|---|---|---|---:|
| 100 ms | Protect 99.64% | Protect | 132/132 |
| 150 ms | Neutral 63.14% | Abstain | 126/194 |
| 200 ms | Neutral 96.07% | Neutral | 62/64 |
| 650 ms | Press 96.72% | Press | 8/8 |

For example, stopping at 150 ms can reflect early recognition followed by a neutral delay, or later recognition followed by immediate protection. The two paths look the same to a witness. The high confidence at 650 ms comes from just 58 training observations and has only eight holdout checks. These probabilities depend on the synthetic speaker, priority rules, observer visibility and equal prior. Calibration on different populations or actual human conversations remains untested.

## Four missed notices

We replayed the four archived performances under each private priority. The columns show the assigned priority. Each cell gives the observer's decision and the probability of its leading hypothesis. An uncertain result names the leading hypothesis in parentheses.

| Seed | Speaker | Neutral | Protect turn | Press ahead |
|---|---|---|---|---|
| 98500064 | Ivo | Uncertain (neutral 63.1%) | Protect 99.6% | Uncertain (press 38.8%) |
| 99500042 | Nico | Neutral 96.1% | Uncertain (neutral 63.1%) | Press 96.7% |
| 99500073 | Ivo | Uncertain (neutral 63.1%) | Protect 99.6% | Uncertain (press 40.0%) |
| 100500057 | Nico | Neutral 96.1% | Uncertain (neutral 63.1%) | Press 96.7% |

With the divider affecting both sight and sound, all three observers had equivalent evidence in each exchange. Six of the 12 exchanges received a prediction and all six matched. The other six stayed uncertain. In particular, Ivo's neutral stop and Nico's protective stop both took 150 ms. Each produced 63.1% neutral, 36.7% protect and 0.1% press. Keeping the floor until the other speaker finished also gave too little evidence to infer that Ivo was pressing ahead.

We checked all 48 branches against the earlier replay, including controls that bypassed the divider's effect on sight, sound or both. Removing the new observer records and events left the same dialogue, timing and decisions. These four cases were selected because an earlier policy missed the notice. Use the separate holdout above to assess how often the model can answer.

## Beliefs across meetings

Each of the six observer–speaker pairs has a separate [memory](IntentMemory.h). For every new meeting the predicted prior is `0.85 × previous posterior + 0.15 × uniform`. Equivalently, a speaker retains their priority with probability 0.90 and moves to either alternative with probability 0.05 each. We chose this transition rate for the experiment. The observer never receives a change flag.

When a row has at least 15 training observations, multiply the predicted prior by the single-meeting probabilities and normalize. The balanced training prior makes these probabilities proportional to the likelihoods. With no usable cue or too little training support the prior simply carries forward. The memory threshold remains 70%. A confident forecast can therefore survive a meeting without fresh evidence. The UI marks these cases **Prior only** and the logs set `updated` to false. A continued overlap can also carry very little information even when `updated` is true.

[Replay](replay_memory.py) reopens the saved series in a new process for each performance and checks every update independently. The dialogue, floor policy and ballot still run without feedback from these beliefs. We vary synthetic speech and timing on one recorded script. The exercise measures persistence across performances of that script.

### Four original cases and a reversal

In the original four neutral cases in seed order, Mara's probability that Ivo was neutral went from 63.1% to 58.7%, then 72.5% and 66.6%. Two individually ambiguous 150 ms stops put the combined belief above the reporting threshold for one meeting. Mara's estimate of neutral for Nico reached 96.1% at the second meeting and 99.4% at the fourth.

In a second demonstration we selected the first twelve seeds from 216000000 onward where a neutral control gave the floor back at least once. A stable replay keeps Ivo neutral and Nico protective. In the changing replay Ivo becomes protective at meeting 5. Nico presses ahead in meetings 6–8, then returns to protecting the speaker. Below are Mara's beliefs about Nico. The three observers had equivalent views, so the table uses one witness.

| Meeting | Nico's assigned goal | Local observation | Single meeting | With memory |
|---|---|---|---|---|
| 3 | Protect | Stopped at 100 ms | Protect 99.6% | Protect 99.6% |
| 4 | Protect | Stopped at 150 ms | Uncertain | Protect 91.0% |
| 5 | Protect | Too brief | Uncertain | Protect 82.3% from prior |
| 6 | Press | Stopped at 600 ms | Press 98.8% | Press 94.2% |
| 7 | Press | Stopped at 600 ms | Press 98.8% | Press 99.9% |
| 8 | Press | Continued through overlap | Uncertain | Press 89.9% |
| 9 | Protect | Stopped at 150 ms | Uncertain | Uncertain, neutral leads at 62.5% |
| 10 | Protect | Stopped at 100 ms | Protect 99.6% | Protect 99.7% |

The same 150 ms stop at meeting 9 in the stable replay produced 83.6% protect. The earlier meetings explain the difference. The first twelve consecutive seeds, with no selection for handbacks, produced no confident forecasts. The replay saves one series JSON per condition, full comparison logs and `confidence.csv` for all seats. See the [Studio and CLI instructions](README.md#remembering-other-speakers).

### Independent sequences

[check_intent_memory.cpp](check_intent_memory.cpp) runs 3,600 matched pairs of 18 meetings. One observer follows one speaker per pair. The six pairings and six permutations of the goals are balanced. Both worlds share the same initial goal, timings, speech seeds and signal conditions. One world holds the goal fixed. The other changes it on meetings 7 and 13. The score includes every meeting, even when the observer missed the overlap.

| Condition | Method | Correct / forecasts above threshold | Multiclass Brier score ↓ |
|---|---|---:|---:|
| Stable, 64,800 meetings | Single meeting | 48 / 48 | 0.666046 |
| Stable, 64,800 meetings | Memory | 187 / 187 | 0.662520 |
| Changing, 64,800 meetings | Single meeting | 50 / 50 | 0.666095 |
| Changing, 64,800 meetings | Memory | 128 / 189 | 0.667248 |

The memory model made 61 errors after changes. All favoured the preceding goal and 46 lacked a usable overlap. At the exact switch it made 32 forecasts in 7,200 meetings, of which 27 were stale. The model had no opportunity to see a new cue in many of those meetings. Its probabilities improved slightly with stable goals and worsened with frequent changes. A uniform forecast scores 0.666667. Coverage stayed below 0.3% in every condition.

The validation log records the evidence row for every meeting, detailed probabilities for every named forecast and a complete sample trajectory. Treat inferred priorities as hypotheses. Tests with different persistence assumptions and change rates are needed before using them to steer behaviour.

## Reproduction

Run these commands from the repository root with a configured Studio build and fresh log paths.

~~~sh
work=$(mktemp -d)
cmake --build editor/build -j 2 --target train_intent
editor/build/train_intent --verify --log "$work/check.jsonl"
editor/build/train_intent --train --log "$work/training.jsonl" > "$work/IntentCounts.h"
cmp editor/IntentCounts.h "$work/IntentCounts.h"
~~~

The trainer uses one CPU thread. The logs record seeds, counts, posterior probabilities, coverage, Brier scores and calibration by confidence range. Triplets with a stop or a rounded overlap of at least 250 ms also record their observer and three row indices. A stop adds 17 to the time bin. Confidence groups use the lower bound in percent, with 90 including the upper endpoint. Calibration uses the highest-probability goal even on abstentions. The `answered` group isolates the model's actual choices.
