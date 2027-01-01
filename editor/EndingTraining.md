# Forecasting the end of a speaking turn

The question for an incoming speaker is “Will this voice or visible speech stop within 200 ms?” The [forecast](EndingPolicy.h) uses observations available at that seat. [MeetingTimeline.cpp](MeetingTimeline.cpp) decides whether to act on it. The forecasts are independent of the question-asking network and the venue recommendation.

## What the listener can observe

The recorded meeting contains no time-aligned audio or face motion. A **synthetic speaker** emits noisy, normalized traces of pitch, speaking rate and mouth opening every 20 ms. The speaker plans a final gesture starting 275–400 ms before stopping, with ±30 ms of channel variation, a 205–315 ms ramp and variable strength. In 10% of performances this gesture is absent. A separate draw in 22% of performances schedules a temporary dip which may mimic an ending if it falls within the speech. These are experimental assumptions. The three signals share an underlying gesture, so their agreement is easier to predict than in many real conversations.

The listener compares the latest three available samples in each channel with its first three. It waits for 100 ms of history before reporting a change. Audio supplies pitch drop and slowing, with acoustic delay. Sight supplies mouth closing. Missing channels give zero features. No future samples enter the window. A fixed seed reproduces the traces even on a rewind.

The network also receives two availability flags, elapsed time divided by the nominal estimate (capped at two, then centered on one), and the nominal estimate in seconds minus 1.6. The **elapsed control** sees the same inputs with the three gesture features zeroed in both training and testing. Neither network receives the planned length, the seed, the end time or another seat's perception. Labels refer to the first currently active channel to end, usually sight when both are available.

## Training and checks

[train_ending.cpp](train_ending.cpp) generates 24,576 independent examples, one observation per performance. It chooses a request or relay with equal probability. Requests last 700–2,100 ms with a 1,200 ms estimate. Relays last 1,100–3,000 ms with a 2,000 ms estimate. Duration and observation time within the active line use uniform integer draws. The channel mix is one quarter voice, one quarter sight and half both, with audio lagging sight by 1–14 ms in the combined case. The target is one when at most 200 ms remain. Voice seeds start at 2,100,000,000 for training and 2,200,000,000 for testing, outside the study's range.

Both networks have six tanh hidden units, a sigmoid output and 55 binary64 coefficients. Each starts from the same initialization and uses binary cross-entropy with Adam, 24 epochs, batches of 64 and a step size of 0.01. [Frozen weights](EndingWeights.h) run locally.

| Held-out observation metric | Elapsed control | With gestures |
|---|---:|---:|
| Correct at 0.5 out of 8,192 | 7,219 (88.12%) | 7,841 (95.72%) |
| Brier score, lower is better | 0.08874 | 0.03188 |
| Endings detected at 0.8 out of 1,057 | 63 | 669 |
| False alarms at 0.8 out of 7,135 | 2 | 27 |

Always predicting continuation would score 87.1% accuracy. The gesture network detects more endings and makes more false alarms. These results describe **individual synthetic observations**. A meeting samples repeated, correlated observations and checks for sustained confidence. Its relevant outcomes are time saved, interruptions and lost messages against always yielding. Real speech recognition and real-world calibration remain untested.

## Reproduction

From the repository root in a configured Studio build, run the following commands. Each log path must be fresh.

~~~sh
work=$(mktemp -d)
cmake --build editor/build -j 2 --target train_ending
editor/build/train_ending --verify --log "$work/verify.jsonl"
editor/build/train_ending --train --log "$work/training.jsonl" > "$work/EndingWeights.h"
cmp editor/EndingWeights.h "$work/EndingWeights.h"
~~~

The trainer uses one CPU thread. Logs pair observations and held-out predictions by seed. They include the planned duration and true outcome for offline evaluation. Verification checks causal prefixes, masking, score bounds and improvement over the elapsed control. Rebuilding on a different math library may change low bits of coefficients.
