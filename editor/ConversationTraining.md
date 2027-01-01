# Learning when to wait or ask again

Each decision trades a chance of recovering one intelligible line against the cost of taking more time. The offline trainer generates two outcomes for the same synthetic encounter, one with the action and one without it. It trains a separate network for each decision. No meeting recordings or saved agent states enter training.

## What an agent knows

* `yieldFloor` receives local audible and visual cues, elapsed time since the cue divided by the expected turn length (capped at 1.5), and expected seconds divided by three (capped at 1). At least one cue must be present.
* `askRepeat` receives local detection, visibility, comprehension and the fraction of previous observed lines understood, smoothed as `(hits + 1) / (observations + 2)`. The current line is excluded from the history. A missed line needs an audible or visual cue. An understood line cannot trigger a request.

Invalid inputs produce no action. The networks have no access to names, positions, private beliefs, the true end of a turn, another listener's reception or whether a reply will arrive. Studio only runs the frozen weights. Each network uses four inputs, five tanh units, a sigmoid output and 31 binary64 parameters. Scores above 0.5 trigger an eligible action. Scores express a utility-weighted preference and should never be read as confidence in a fact.

## Synthetic outcomes and assumptions

**Waiting.** At a separate listener, compare starting now with waiting for the current line to finish plus one 120 Hz tick. A line is understood with a baseline signal-to-noise ratio of at least 6 dB if the mixed ratio also reaches 6 dB or at most 20% of the line is masked. The gain is the change in the listener's understood-line count, less 0.06 for resuming and 0.08 per second of delay. A cue-free case gets a negative label of −0.06.

Expected length ranges from 0.75 to 2.5 seconds. True duration is 94–106% of that estimate. Elapsed time ranges from 0 to 115% of the estimate. While the line is active the probabilities of hearing and seeing it are 0.80 and 0.65 independently. The hidden listener has a voice level of 0–23 dB and a competitor at 3–23 dB relative to background noise. The competitor lasts 0.7–2.5 seconds with a start offset of ±8 ms. These ranges use uniform draws. Levels combine in linear power.

**Asking again.** A hidden channel reliability `q` is uniform between zero and one. Two to seven previous observations each succeed independently with probability `q`. Current audio detection and visibility occur with probabilities 0.70 and 0.55. Detected speech is understood with probability `q`. A missed, observed line earns one point if the question reaches the speaker, the speaker helps, and the reply reaches the listener. These chances are `q`, 0.85 and `q` respectively. Every request costs 0.12, including unanswered and unnecessary requests.

The costs are experimental assumptions in units of one understood line. They aim to limit repeated interruptions. The teacher models a single exchange and omits longer-term social consequences.

## Frozen results

Adam trains for 24 epochs on 12,288 pairs per network with batches of 64 and a step size of 0.012. The binary cross-entropy target is the sign of the paired gain and its weight is the absolute gain. Training seeds are 314159 and 314160. Development used separate draws with seeds 271828 and 271829. The fixed cost of resuming was added because a delay charge alone encouraged waiting on nearly every cue.

Each row below uses 4,096 held-out cases. The reactive policy acts on every eligible cue. Net gain is averaged across all cases, with zero gain for inaction.

| Decision and test seed | Policy | Actions | Useful actions | Net gain per case |
| --- | --- | ---: | ---: | ---: |
| Wait, 618033 | Reactive | 3,320 | 1,423 | 0.24543 |
| Wait, 618033 | Learned | 2,839 | 1,423 | 0.25374 |
| Repeat, 618034 | Reactive | 2,039 | 343 | 0.02400 |
| Repeat, 618034 | Learned | 893 | 267 | 0.03902 |

The learned policy avoided 481 waits without losing a useful wait on this sample. It made 1,146 fewer requests and gave up 76 recoveries. A higher cost for missing a line could change that trade-off. These cases come from the same generator as training. Actual meeting decisions require a separate replay comparison.

## Reproduce from the repository root

```sh
work=$(mktemp -d)
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -fno-fast-math -ffp-contract=off \
    editor/train_conversation.cpp -o "$work/train_conversation"
"$work/train_conversation" --verify --log "$work/check.jsonl"
"$work/train_conversation" --train --log "$work/train.jsonl" > "$work/ConversationWeights.h"
cmp editor/ConversationWeights.h "$work/ConversationWeights.h"
```

`--verify` checks the frozen models for finite scores, selective actions and positive mean gain above the reactive baseline. `--train` prints a new header to stdout after checking the retrained models and sends summaries to stderr. Both modes can log to a fresh JSONL file. Logs include session settings, inputs, eligibility, paired gain, test scores, actions and aggregate results. The trainer runs on one CPU thread. Small differences across math libraries can affect byte comparisons.
