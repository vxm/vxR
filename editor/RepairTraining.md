# Recognizing an interruption after starting to speak

The [ending forecaster](EndingTraining.md) can confuse a temporary dip with the end of a phrase. Once an incoming speaker has started, the [continuation classifier](RepairPolicy.h) asks a different question. Given that the other speaker is still perceptible, will they continue for more than 150 ms from now?

## What the agent can know

An agent checks after 100 ms of overlap and every 50 ms thereafter while a cue remains active. A drop in pitch that reverses, a return to faster speech or a mouth opening again can all provide evidence that a phrase is continuing. The model uses local channel availability, overlap time capped at 300 ms, changes in those three cues since entry, the current mean of pitch drop and slowing, and current mouth closing. The [nine coefficients](RepairWeights.h) include the intercept. A missing channel contributes zero to both its current reading and its changes. With no perceptible channel the classifier returns zero.

The score uses neither the true end time, another seat's reception, the agent's identity nor its intention. At a score of 0.50 the detector signals a possible interruption. **Detection and action are separate.** The private intention controls how long that signal must persist before the agent gives back the floor. The replay measures whether stopping actually lets someone hear a request or a reply.

## Training and holdout

[train_repair.cpp](train_repair.cpp) generates independent performances with the existing synthetic speaker. It never reads a meeting recording. The generator draws request lengths from 700–2100 ms and reply lengths from 1100–3000 ms, with one of the two roles chosen at random. It uses the original two-score handoff rule with a random check phase. The speaker may finish normally, stop abruptly or pause mid-phrase. The generator samples voice alone, sight alone or both, and sometimes drops audio after the agent starts talking to simulate self-masking. With both channels available, the voice lags the visual signal by 1–14 ms.

Each eligible check supplies one training example. The label tests whether the first available local channel will remain active for more than 150 ms. Later checks assume uninterrupted overlap so we can score the same performance independently of a handoff policy. Long overlaps contribute more examples. A single logistic unit trains in binary64 with binary cross-entropy and Adam for 24 epochs. Of 32,768 synthetic voices starting at seed 2,400,000,000, 6,162 produced an eligible overlap, with 549 positive labels among 8,106 checks.

After a pilot starting at seed 2,500,000,000, we fixed the detection threshold at 0.50 and evaluated a fresh 65,536 voices starting at seed 2,600,000,000. Of these, 12,400 still overlapped at the first check. A long overlap exceeds 250 ms, the 100 ms first check plus the 150 ms forecast horizon. Only the first detection per overlap counts toward the following results.

| Held-out recognition measure | Result |
|---|---:|
| Long overlaps detected with more than 150 ms remaining | 126 / 146 |
| Of those, detected within 150 ms of entry | 124 / 126 |
| Long overlaps detected only in the final 150 ms | 0 / 146 |
| Long overlaps missed | 20 / 146 |
| Short overlaps flagged | 4 / 12,254 |
| Brier score over all 16,090 checks | 0.01071 |

These counts measure recognition under the synthetic speaker model. They do not establish real speech accuracy or count handbacks, recovered messages or changes in belief. A replay can still lose evidence if the agent detects the interruption too late, waits too long or never gets a usable cue.

## Replay of the four missed notices

The [replay driver](replay_repairs.py) checked all 300 previous anticipation controls against the original archived logs. The same forecast starts the interruption in each pair. Only the subsequent reaction changes. The table shows the overlap at the listener who missed the critical line with and without a neutral handback.

| Seed | Interruption | Affected listener | Original overlap | After repair | Added time |
|---|---|---|---:|---:|---:|
| 98500064 | Ivo over Mara | Bea | 656.88 ms | 150 ms | 525 ms |
| 99500042 | Nico over Bea | Mara | 1105.72 ms | 200 ms | 925 ms |
| 99500073 | Ivo over Mara | Bea | 506.88 ms | 150 ms | 375 ms |
| 100500057 | Nico over Bea | Mara | 755.72 ms | 200 ms | 575 ms |

Mara received the notice and her rule recommendation changed from Garden to Atrium in each of the four cases. The 296 earlier deliveries survived. The four pauses cost 600 ms per recovery on average, or 8 ms per meeting over all 300. A second block of 300 synthetic performances, seeds 161000000 through 161000299, improved from 298 to 300 deliveries. Neutral repair saved an average of 118 ms and 119 ms respectively compared with always yielding.

**Private-intention comparison.** With only the interrupter's goal changed, detection occurred at 100 ms for Ivo and 150 ms for Nico in all three conditions. Protecting the speaker restored all four notices with a mean pause of 650 ms. Neutral restored all four with a mean pause of 600 ms. Pressing ahead restored none. Ivo kept talking in both cases. Nico stopped after 650 ms in both cases, by which point more than 20% of the 3000 ms relay had already been masked. A late handback cannot retroactively restore lost speech.

The experimenter assigns each priority. The test measures information delivery in one synthetic room and meeting. Archived dialogue and model ballots remain fixed. See [Interaction Lab](README.md#recognizing-an-interruption-and-giving-the-floor-back) for commands and log fields.

## Reproduce

Run from the repository root after configuring the Studio build. Each log needs a new path.

~~~sh
work=$(mktemp -d)
cmake --build editor/build -j 2 --target train_repair
editor/build/train_repair --verify --log "$work/verify.jsonl"
editor/build/train_repair --train --log "$work/train.jsonl" > "$work/RepairWeights.h"
cmp editor/RepairWeights.h "$work/RepairWeights.h"
~~~

The trainer uses one CPU thread. Join observations to predictions by seed and overlap time. The logs include the speech plan and labels for offline evaluation, separate from the input feature vector. Different math libraries can change the last bits of the fitted coefficients.
