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
