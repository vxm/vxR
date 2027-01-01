# Instances, particles and crowds in Studio

The first question is whether Studio can reproduce a particular instant. We want to stop on a collision, change a single input and inspect what happens to the same object under the same light. That requires stable identities, a clock shared by preview and export, and a way to distinguish movement caused by a policy from movement imposed by contact.

## Foundation in the current build

[Scene nodes](README.md#scene-nodes) expose the mesh prototype, its material and the placement's optional override. Keep one mesh and the material references in the document. [Particle Lab and Crowd Lab](README.md#particle-and-crowd-labs) use a separate timeline. Scrubbing does not append nodes, change the scene's clock or start vxR.

| Stage | Current contract |
| --- | --- |
| Authoring | Choose one active prototype or an instance of it. A lab can run on proxies alone. Parameters live in the lab window. |
| Evaluation | A seed and integer tick select an [immutable snapshot](InstanceSimulation.h) for one prototype. Each entry contains a one-based ID, position, velocity and ground contact. The time base is 120 Hz. Geometry and motion calculations use doubles. |
| Playback | The window samples absolute ticks. A slow redraw may skip presentations. The crowd solver visits every intervening tick. Seeking backwards rebuilds from the seeded layout. |
| Inspection | Particles show flight and contact. Crowd Lab compares steering at the same tick, with IDs or velocity vectors, directional crossings, solver corrections and waiting times. The [paired replay](#does-yielding-help-another-agent) measures the effect of a single brake. These are diagnostic views with proxy shapes. |
| Bake | [InstanceBake](InstanceBake.cpp) fits a shared PLY uniformly using the referenced vertices in double precision, centers it in X and Z and anchors its lowest vertex to the proxy bottom. One undoable append creates ordinary static `vxInstance` placements. All retain the prototype's orientation and material. |
| Render | Save the baked scene or pin it in A/B. The existing renderer reads ordinary mesh instances. No simulation runtime or learning framework is linked into vxR. |

A bake captures one instant. It does not store velocities, a live emitter, the test wall or animation. Two bakes append two batches. Undo before testing a replacement. IDs are stable inside a recipe. Generated node names may acquire suffixes to avoid collisions.

### What we tested

[Particle motion](InstanceSimulation.cpp) uses a seeded velocity per birth and axis. It evaluates ballistic flight and the times of successive impacts analytically. Vertical rebound speed is restitution times incoming speed. A frictionless ground preserves the horizontal velocity. In a 12-particle burst with seed 271828 and the default settings, tick 240 had 11 grounded and one in flight. Seeking back from tick 600 gave the same count. All 12 were grounded at tick 600. Baking into Copper Court raised the live node count from 16 to 28. Undo returned to 16, redo to 28 and a final undo to 16.

[The doorway study](CrowdSimulation.cpp) places discs at y equal to their radius and directs them through one gap in a wall at x = 0. Each tick, an agent requests a displacement toward a waypoint or its goal. A spatial grid limits the neighbor search. The solver restricts the step using separating planes for nearby discs and the nearest jamb or wall. It processes IDs in a fixed order, so later agents see the new positions of earlier agents. This gives a reproducible priority bias to investigate. It is a kinematic approximation with a speed limit. People have reaction times, inertia, individual intentions and social conventions that this model does not capture.

For the original steering rules we used 64 agents, radius 0.14, speed 1.4 scene units per second and seed 271828. A crossing counts when the trailing edge of a disc has cleared the wall, at x ≥ radius. The console and live Studio tests agreed on the narrow and wide cases at two and five seconds.

| Door width in scene units | 1 s | 2 s | 3 s | 4 s | 5 s |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0.9 | 2 | 12 | 23 | 36 | 48 |
| 1.6 | 4 | 20 | 41 | 56 | 64 |
| 3.4 | 8 | 32 | 56 | 64 | 64 |

These are results for a synthetic layout and one seed. Use them for software regression. They do not establish real pedestrian capacity. [Crowd tests](test_crowdsimulation.cpp) check replay, speed, contact, wall clearance and minimum pair separation between sampled ticks. [Particle tests](test_instancesimulation.cpp) check free flight, impacts, rest and seeking. [Bake tests](test_instancebake.cpp) cover mesh fit, validation and undo.

## Neural yielding experiment

**Can an agent anticipate a slowdown?** In the 0.9-unit doorway above, follow agent 4. At tick 29 the network scores the risk of a slowdown at 0.661 and reduces the requested speed from 1.400 to 1.220 units/s. The solver accepts that entire step. Under the original rules the agent loses 3.7% of its requested forward progress to contact constraints at tick 29 and 25.7% at tick 30. With the network the solver still takes 21.6% at tick 30. Early braking can soften an encounter without eliminating it.

**Check the cost of braking.** In [Crowd Lab](README.md#compare-a-neural-yield-with-the-original-steering), choose Bottleneck, With history and Find yield. For ticks 29–40, agent 4 loses 28.0% of requested progress to the solver in A and 19.5% in B. Measured against the original desired movement, B's total loss is 42.6%. Each step's total loss is `brake + (1 − brake) × forced loss`. Average the individual steps after combining those fractions. B gave up more ground despite needing less correction. A and B share an initial layout and clock, but can reach different states. The plot shows what happened under each policy. It cannot isolate the causal effect of one agent's decision.

### What the model learns

The [offline experiment](crowd_yield.cpp) runs the existing rules for five seconds. For each approach step it records the requested displacement `r` and the solver's accepted displacement `a`. Lost progress is `clamp(1 − dot(a,r) / dot(r,r), 0, 1)`, zero for an empty request or after crossing. A positive example means **at least 25% mean loss over the coming 12 ticks** (100 ms), starting with that step. We skip incomplete windows at the end. Only the label looks ahead.

The [network](YieldNetwork.h) has 270 double-precision parameters. It uses the separate inputs suggested by the [material embedding experiments](../ROADMAP.md#embedding-experiments), with its own training data and weights.

| Encoder | Inputs at the start of a tick | Outputs |
| --- | --- | ---: |
| Agent | Radius and preferred speed | 3 |
| Surroundings | Door width, position, heading and pooled proximity, density and closing motion of neighbors within one scene unit | 8 |
| History | Previous forced loss, two exponential averages of loss and a running near-stop average | 4 |

The three tanh encoders feed eight tanh units and one sigmoid. No agent ID enters the network. A second model trains from the same initialization and sample order with the four history inputs zeroed during fitting and playback. It still sees neighbors' current velocities. Both use [Adam and binary cross-entropy](YieldTrainer.h), 12 epochs, batches of 64, learning rate 0.003 and seed 81751. Studio uses [frozen weights](YieldWeights.h).

**The steering response is hand-written.** For an approaching agent with a neighbor ahead and score `p > 0.5`, reduce the requested speed by a fraction `0.8 × (p − 0.5)`, at most 40%. Keep the heading. An invalid score leaves the original request intact. All agents make their proposals before the same contact solver runs. The training signal describes this solver's constraints under the original rules. We have no human decisions or evidence about social intent in this experiment.

### Forecasts on unseen runs

We split whole runs before forming windows. Training used 90 runs with 16, 28, 40, 52 or 60 agents, six widths from 0.95 to 3.20, varying speeds and radii, and seeds 1000–1089. Sampling every sixth tick gave 168,219 examples, including 59,750 positives. The 24 test runs combine 32 or 64 agents, widths 0.9, 1.6, 2.1 or 3.4 and seeds 271828, 314159 or 161803, all at radius 0.14 and speed 1.4. Every run uses the same one-way doorway design and fixed solver priority.

We scored each predictor on the **same trajectories generated by the rules**. Of 327,352 overlapping approach windows sampled each tick, 104,812 were positive. The last-window control repeats whether the preceding 100 ms met the loss threshold. Lower Brier score means lower mean squared probability error.

| Predictor | Precision | Recall | F1 | Brier score |
| --- | ---: | ---: | ---: | ---: |
| Last 100 ms | 86.62% | 86.11% | 0.8636 | 0.08706 |
| Network without history | 92.64% | 95.05% | 0.9383 | 0.02904 |
| Network with history | 92.97% | 95.12% | 0.9403 | 0.02766 |

History mattered more just before a new slowdown. With less than 1% mean loss in the preceding 100 ms, only 2,533 of 181,190 windows were positive. History raised recall from 60.3% to 70.3%, while precision fell from 83.8% to 81.4%. Adjacent windows share most of their observations. Treat the 24 runs as the experimental units.

### What changes when agents act on predictions

Each policy then drove its own five-second simulation from the same 24 starting layouts. The network now observes the consequences of its own decisions.

| Policy | Through / 1,152 | Corrected steps | Mean correction (u) | Mean wait (s) | Worst wait (s) | Mean passage (s) | RMS acceleration (u/s²) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Rules | 1,096 | 40.95% | 0.813 | 0.168 | 2.592 | 2.373 | 9.385 |
| Network without history | 1,084 | 40.11% | 0.467 | 0.148 | 2.050 | 2.446 | 7.594 |
| Network with history | 1,081 | 40.32% | 0.478 | 0.145 | 2.075 | 2.434 | 7.792 |

Correction sums the lengths of the solver's changes to requested steps per agent, excluding voluntary braking. Corrected steps count changes above 5% of a normal stride during approach. Wait accumulates time below 10% of preferred speed before crossing. Passage time includes everyone, capped at five seconds. Acceleration uses consecutive velocities across the full simulation.

**Keep the rules as the baseline.** With history the solver corrected 41% less distance, yet corrected almost as often and 15 fewer agents crossed. Voluntary braking removed another 0.404 units per agent on average. In the narrow 64-agent example mean wait actually rose from 0.576 to 0.617 seconds and crossings fell from 48 to 44. At width 3.4 all three policies passed all 64 agents without braking or solver corrections. Better forecasts alone do not establish better steering.

### Reproduce the study

From the repository root after [building Studio](README.md), run the report, inspect the narrow example by tick and ID, or retrain into a separate file.

```sh
editor/build/crowd_yield
editor/build/crowd_yield --trace > decisions.csv
editor/build/crowd_yield --train > regenerated-weights.h
cmp editor/YieldWeights.h regenerated-weights.h
```

The CSV records each transition ending at the given tick. Positions are after the step and velocities are in units/s. The prediction is blank for the rules and for agents already clear at the start of the step. The [network tests](test_yieldnetwork.cpp) check gradients, repeatability and invalid inputs. `crowd_yield --verify` checks predictive signal on the held-out runs. Neither test requires improved throughput.

## Does yielding help another agent?

**At tick 121, agent 7 eases off and agent 10 clears the door 25 ms earlier.** They are walking in opposite directions. Agent 7 clears at the same tick either way. Five agents gain time and one loses time. The group saves 10 person-ticks, about 83 ms summed across people. For 53 agents we cannot observe both crossings within the test window. Those later consequences remain uncertain.

This case uses 64 agents, radius 0.14, speed 1.4, door width 1.05 and seed 271828. From the same snapshot at tick 120, agent 10 needs 47 more ticks under the rules and 44 with the yield. The [regression test](test_cooperation.cpp) replays that single choice independently and checks clearance and group time against the simulation's forecast.

### How a yield qualifies

The [solver](CrowdSimulation.cpp) still runs at 120 Hz. In opposing traffic the two groups start on opposite sides and aim for different halves of the opening. The lane preference is scripted. A disc is through when `direction × x ≥ radius`. The [opposing traffic tests](test_opposing.cpp) check swept separation, jamb clearance, rewind and reflection across the wall. Reflection keeps the same ID priority. An early ID can still have an advantage, and mirrored results alone cannot establish fairness.

1. Every 30 ticks (250 ms), collect approaching agents whose remaining distance along the x axis is less than 90 ticks of travel at preferred speed. Require at least two candidates. Take up to eight closest to clearance, then skip anyone without a neighbor within one scene unit.
2. Copy the complete state. In one copy, everyone follows the rules. For each alternative, shorten **one** actor's requested step by 40% for up to 24 ticks (200 ms) while approaching. Let everyone react under the same collision constraints. Simulate 90 ticks (750 ms) with no further offers in these copies.
3. For each approaching agent, subtract the alternative clearance time from the baseline time. If the agent fails to clear in either branch, count that pair as **censored** and substitute 90 ticks for each missing arrival. **Net** sums these capped savings, including the actor. **Cost** is the actor's extra time, negative if the actor benefits. Helped and hurt count positive and negative savings respectively.
4. Among other agents with both crossings observed, report the one with the largest saving. A yield qualifies only if this recipient saves at least three ticks, the actor clears in both branches and net savings are positive. The recipient is identified after replay. This measures who benefited, without establishing whom the actor intended to help.

The cooperative policy selects the highest scoring qualifying offer, or keeps walking. A separate planner can choose among verified offers or decline. Only one actor can brake per decision. Later decisions can change the actual future, so adding the overlapping forecasts would double count time. Measure whole runs separately.

### What the benefit network learned

[Training](crowd_cooperate.cpp) uses the rules to generate 240 five-second runs, half with opposing traffic. Each direction setting combines five widths (0.92, 1.05, 1.25, 1.48, 1.8), three counts (16, 28, 40) and eight trials with varying radii and speeds. Seeds are 4041–4160 and 4241–4360. The target is whether a proposed yield qualifies in paired replay. This [new set of weights](BenefitWeights.h) uses the same 270-parameter architecture, optimizer and batch size as the slowdown network, with 32 epochs and seed 91772. The inputs substitute normalized remaining distance and a traffic-mode flag for the original longitudinal position and rear proximity. The score sees only pre-motion observations.

**The model alone is unreliable.** On the held-out rules trajectories, just 24 of 2,610 proposed yields qualified. The Brier score was 0.009396, slightly worse than always predicting zero (0.009195). In the 22 decisions with at least one qualifying action, the network ranked a useful one first five times. Uniform random selection would average three. With so few events the difference is inconclusive. The earlier 95.1% recall measured impending slowdown, a different target. Here **every candidate still undergoes the paired physics check**. The small network orders alternatives and the replay determines eligibility.

### Five-second outcomes

Each row covers the same 12 runs within a traffic mode, combining 32 or 64 agents, widths 0.9, 1.2 or 1.6, and seeds 271828 or 314159 at radius 0.14 and speed 1.4. These are held out from benefit training. The 1.05 example above is a separate demonstration. The earlier slowdown model trained on one-way traffic only. Its opposing runs test transfer.

| Traffic | Policy | Through / 576 | Right / left | Mean passage (s) | Mean wait (s) | Worst wait (s) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| One-way | Rules | 535 | 535 / 0 | 2.725 | 0.263 | 2.183 |
| One-way | Slowdown | 515 | 515 / 0 | 2.828 | 0.227 | 1.925 |
| One-way | Cooperative | 534 | 534 / 0 | 2.722 | 0.266 | 2.067 |
| Opposing | Rules | 514 | 257 / 257 | 2.683 | 0.448 | 4.042 |
| Opposing | Slowdown | 508 | 252 / 256 | 2.756 | 0.365 | 3.450 |
| Opposing | Cooperative | 517 | 258 / 259 | 2.677 | 0.438 | 4.000 |

Mean passage includes all agents and caps time at five seconds. Wait counts time below 10% of preferred speed before clearance. Across seven one-way interventions, one fewer agent cleared than under the rules. Across ten opposing interventions, three more cleared. The slowdown model had the shortest waits in both cases. These modest differences warrant more trials and a comparison with choosing a qualifying action at random.

## Local planning with oMLX

The [local helper](omlx_crowd.py) requests a decision only when a yield qualifies. Both tests started from the 64-agent opposing case above. They used temperature zero and a one-token answer. The motion solver retains control of positions and velocities. The model can only select or decline an offered brake.

| Policy or recorded plan | Through / 64 | Right / left | Mean passage (s) | Mean wait (s) | Worst wait (s) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Rules | 47 | 23 / 24 | 3.411 | 0.761 | 2.850 |
| Slowdown | 49 | 25 / 24 | 3.392 | 0.487 | 1.917 |
| Cooperative | 50 | 25 / 25 | 3.353 | 0.633 | 2.275 |
| Qwen2.5-0.5B-Instruct-4bit | 50 | 25 / 25 | 3.353 | 0.633 | 2.275 |
| SmolVLM-500M-Instruct-4bit | 47 | 23 / 24 | 3.411 | 0.761 | 2.850 |

**Text.** Qwen received simulated consequences for up to three actions plus the option to keep walking. At tick 121 it selected the first offer, agent 7 yielding for agent 10. The alternative would have saved agent 6 four ticks, cost agent 9 eight ticks and saved the group nine ticks. After the first choice no further actions qualified. The one reply also agrees with simply choosing the first option.

**First-person view.** SmolVLM received the leading candidate's view and two numbers for left and right footstep intensity, without IDs, scores or future outcomes. It declined three times, for agent 7 at ticks 121 and 151 and agent 8 at tick 181. Its first refusal changed the later offers. These runs test two different interfaces on one layout. They give no evidence that either model understood courtesy, used a particular sensory cue or would generalize.

The [sensor model](CrowdSenses.cpp) draws a 224 × 140 sRGB view from the previous snapshot, with occlusion by the wall and other walkers. Orange and blue encode travel direction on proxy figures. Lighting, contact shadows and haze are approximations separate from vxR's physical renderer. Relative footstep power scales with squared speed and inverse squared distance, with stereo panning and an attenuated detour around a jamb for blocked paths. The saved 350 ms, 24 kHz stereo clip uses synthetic pulses, delays and filtering from that frozen state. It illustrates the cues for the listener. Only the numeric sound levels accompany the image sent to the model. This experiment has no calibrated sound pressure, room acoustics or microphone input.

### Evidence and replay

The local, untracked directory `images/editor/crowd/cooperation-01/` contains `report.txt`, `text-results.txt` and `eye-results.txt`. The two `.jsonl` logs record the recipe, model, offered choices, decisions and completion status. The eye log names the PNG and WAV observations at ticks 120, 150 and 180. The corresponding `text.json` and `eye.json` hold the 18 actor IDs, with zero for no intervention. The [lab session logger](LabLog.cpp) separately records observed frames, recipe revisions, trial totals and selected agent decisions. Rewinds can repeat ticks and playback can skip displayed frames. Decision vectors are displacements per tick.

From the repository root, replay both plans without a local model. The fifth entry is the decision at tick 121. The engine rechecks any requested brake against the current simulation.

```sh
editor/build/crowd_cooperate
printf '%s\n' '0 0 0 0 7 0 0 0 0 0 0 0 0 0 0 0 0 0' | editor/build/crowd_cooperate --replay 64 .14 1.4 1.05 271828 1
printf '%s\n' '0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0' | editor/build/crowd_cooperate --replay 64 .14 1.4 1.05 271828 1
```

## Which evidence changes a private decision?

The [Rocket-Next belief experiment](meeting/README.md#private-beliefs) gives each seat its own set of source IDs, estimated probabilities and recorded history. A listener can miss a document and receive it later from another person. Repeating one origin never increases the weight of that origin. Source exchange follows a scripted schedule, while the model supplies speech and ballots.

We ran two versions with the same four people and records. The default showed the probability of each original proposition. The alternative expressed an unlikely proposition through its more likely opposite. The sound engineer's drilling notice changed from 7.5% quiet to 92.5% noisy. The facts and the rule did not change.

| Evidence delivered | Mara | Ivo | Bea | Nico |
| --- | --- | --- | --- | --- |
| Opening rule recommendation | Garden | Garden | Garden | Wait |
| Bea shares the Atrium sound check | Garden | Garden | Garden | Atrium |
| Nico shares the drilling notice | Garden | Atrium | Atrium | Atrium |
| Bea relays Nico's document | Atrium | Atrium | Atrium | Atrium |

The effect of a document depended on what the listener already knew. Nico already had the notice. He needed confirmation of a quiet alternative. Mara missed his report. Her estimate for a quiet Garden fell from 80% to 7.55% only when the copy reached her. Without the original notice, everyone preferred the Garden. Without the Atrium sound check or seating plan, everyone waited. Removing the extra chair inspection made no difference.

**Model result.** We checked 88 API replies across both runs, including 16 generated remarks and 72 ballots with the control replays. Each individual pass selected its first option. Combining scores across both option orders gave the Garden on every ballot. In the silent final-evidence comparison, switching the wording reduced the average Garden score advantage from 1.515 to 1.475 logits. These scores are sensitive to prompt wording. They provide no reliable evidence of persuasion. Generated speech sometimes contradicted the source or attributed a remark to the wrong speaker.

**Next test.** Swap venue names and remove the default Garden preference independently. Compare the model with an abstaining policy before using a ballot to drive crowd motion. Treat the source reliabilities as experimental inputs and test correlated sources before using these estimates outside the toy scene.

## Proposed work in order

### 1. Let a simulation travel with the scene

Store an optional versioned recipe next to the authored scene, keyed by a persistent emitter ID. Record prototype references, emitter and obstacle transforms, seed, tick rate, time interval, parameter values, solver revision and geometry fingerprints. Generate an instance ID from the emitter ID and birth ordinal. Keep a separately editable material override keyed by that ID. Moving a card in the node editor should have no effect on the recipe.

Add emitter, obstacle and goal connections in the node editor. Send the resulting snapshots to the OpenGL viewport in batches sharing one prototype buffer. Keep **Bake** as an explicit conversion to ordinary placements. In Wrangler, pin the recipe and exact tick together with the scene. Reject a resume when a dependency has changed. For the first acceptance test, reopen, seek out of order, undo a parameter change and compare every ID and transform with the original run.

### 2. Replace the test floor with measured contact

Start in Copper Court with one stone dropped onto a plane, then the same stone on the rendered sand height field. Share the height field's triangulation, transform, diagonal convention and units with the renderer. Check contact against the actual triangle under the stone. Add swept sphere tests for steps, corners and thin walls, then sliding friction, spin and energy loss. Introduce particle contacts after those single-object tests pass.

For each contact record the tick, point, normal, incoming and outgoing velocities, penetration and change in mechanical energy. Compare bounce height with the analytical plane case. Test a resting object for drift, a fast object for tunneling and a pile for artificial energy gain. Only then try a shallow flow of quartz around the partly buried Venus.

### 3. Study one crowd decision before adding a city

Keep the two-way layout fixed and reverse or permute solver priority independently of lane assignments. Compare the scripted lanes with agents that must negotiate a side. Vary one of door width, local density, preferred speed or right-of-way. Add a finite acceleration budget, reaction time and route choice before attempting stairs or multiple rooms. Track throughput, individual waiting times, overtaking, near contacts, stalls and the slowest agents. A higher count can hide starvation.

### 4. Learn a yielding preference

**Can the agent name who will benefit?** Choose a recipient from local observations before simulating alternatives. Compare its predicted gain with the realized gain, track the actor's cost and extend the horizon until both cross. Compare against a simple time-to-contact rule and randomly timed brakes with the same total amount of braking. Report the slowest travelers in each direction and the decisions that moved a delay to someone out of view.

Train on independently authored or observed examples of yielding. Obtain permission for recorded trajectories and document units and sampling rate. Try a persistent style code and swap it between agents with the same body and goal. Give agents identical present states after different delays. Measure inference time separately from contact resolution and save the policy digest, normalization constants, observation definition and history state with each checkpoint.

**A visual test for vxR.** Follow one numbered agent as it hesitates at a slit of sunlight, yields and re-enters the light. Hold the camera, lens, HDRI and render seed fixed. Compare trajectories first, then shadows and reflections at matched ticks. A moving shadow belongs to the simulation. To diagnose image instability, replay the same frozen snapshot and camera.

### 5. Scale only after measuring

Benchmark 64, 256, 1,024 and then larger groups outside the current 64-agent lab limit. Record neighbor counts, tick cost, memory, snapshot size, viewport upload, renderer acceleration updates and peak frame time separately. Keep deterministic neighbor ordering. Parallelize independent observations first. Concurrent writes to neighboring agents would change the current sequential solver. Evaluate any new ordering against the single-thread reference.

For animation, cache snapshots by tick and recipe fingerprint. Use stable IDs to match shutter samples. Split intervals at births, impacts and disappearances. Compare a static bake with a zero-shutter motion sample before enabling motion blur or temporal denoising. Check sequence restart at a nonzero tick against uninterrupted output.

### 6. Let the rendered world inform decisions

**Can someone see an arrival around a corner?** Place an opaque screen in Sun Court. Let an approaching walker cast a shadow across sunlit sand or appear in the copper Venus. Render from another agent's eye. On the same physical trajectory, hide just the shadow or reflection in the observation, then delay it or pair it with footsteps from a different trial. Count how early the observer yields, false alarms and who gains time. Repeat on unseen HDRI angles and independent render seeds.

**Can a footprint carry a message?** Give footsteps a mass budget shared by the sand height field, airborne particles and settled grains. Send a second group through after the first has left. Show them real tracks, erased tracks or tracks from a different route while keeping physical ground contact identical. Measure route changes, slips, sediment balance and the change in RGB64 light reflected onto Venus. This needs terrain contact, sand transport and a way to vary what agents see independently of what they touch.

**Spend the time between frames.** Let a local planner propose several short actions from partial observations, including waiting, taking a side and giving a specific neighbor space. Simulate the alternatives on independent copies with a fixed worker budget. Save the sensory inputs, model revision, candidate actions, measured outcomes and chosen command at each decision tick. Train a smaller policy on those choices and test it on new layouts. Replay the recorded commands for rendering so model latency never changes simulation time.
