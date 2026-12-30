# Instances, particles and crowds in Studio

The first question is whether Studio can reproduce a particular instant. We want to stop on a collision, change a single input and inspect what happens to the same object under the same light. That requires stable identities, a clock shared by preview and export, and a way to distinguish movement caused by a policy from movement imposed by contact.

## Foundation in the current build

[Scene nodes](README.md#scene-nodes) expose the mesh prototype, its material and the placement's optional override. Keep one mesh and the material references in the document. [Particle Lab and Crowd Lab](README.md#particle-and-crowd-labs) use a separate timeline. Scrubbing does not append nodes, change the scene's clock or start vxR.

| Stage | Current contract |
| --- | --- |
| Authoring | Choose one active prototype or an instance of it. A lab can run on proxies alone. Parameters live in the lab window. |
| Evaluation | A seed and integer tick select an [immutable snapshot](InstanceSimulation.h) for one prototype. Each entry contains a one-based ID, position, velocity and ground contact. The time base is 120 Hz. Geometry and motion calculations use doubles. |
| Playback | The window samples absolute ticks. A slow redraw may skip presentations. The crowd solver visits every intervening tick. Seeking backwards rebuilds from the seeded layout. |
| Inspection | Particles show flight and contact. The crowd shows IDs or velocity vectors and the number of discs completely through the door. These are diagnostic views with proxy shapes. |
| Bake | [InstanceBake](InstanceBake.cpp) fits a shared PLY uniformly using the referenced vertices in double precision, centers it in X and Z and anchors its lowest vertex to the proxy bottom. One undoable append creates ordinary static `vxInstance` placements. All retain the prototype's orientation and material. |
| Render | Save the baked scene or pin it in A/B. The existing renderer reads ordinary mesh instances. No simulation runtime or learning framework is linked into vxR. |

A bake captures one instant. It does not store velocities, a live emitter, the test wall or animation. Two bakes append two batches. Undo before testing a replacement. IDs are stable inside a recipe. Generated node names may acquire suffixes to avoid collisions.

### What we tested

[Particle motion](InstanceSimulation.cpp) uses a seeded velocity per birth and axis. It evaluates ballistic flight and the times of successive impacts analytically. Vertical rebound speed is restitution times incoming speed. A frictionless ground preserves the horizontal velocity. In a 12-particle burst with seed 271828 and the default settings, tick 240 had 11 grounded and one in flight. Seeking back from tick 600 gave the same count. All 12 were grounded at tick 600. Baking into Copper Court raised the live node count from 16 to 28. Undo returned to 16, redo to 28 and a final undo to 16.

[The doorway study](CrowdSimulation.cpp) places discs at y equal to their radius and directs them through one gap in a wall at x = 0. Each tick, an agent requests a displacement toward a waypoint or its goal. A spatial grid limits the neighbor search. The solver restricts the step using separating planes for nearby discs and the nearest jamb or wall. It processes IDs in a fixed order, so later agents see the new positions of earlier agents. This gives a reproducible priority bias to investigate. It is a kinematic approximation with a speed limit. People have reaction times, inertia, individual intentions and social conventions that this model does not capture.

We used 64 agents, radius 0.14, speed 1.4 scene units per second and seed 271828. A crossing counts when the trailing edge of a disc has cleared the wall, at x ≥ radius. The console and live Studio tests agreed on the narrow and wide cases at two and five seconds.

| Door width in scene units | 1 s | 2 s | 3 s | 4 s | 5 s |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0.9 | 2 | 12 | 23 | 36 | 48 |
| 1.6 | 4 | 20 | 41 | 56 | 64 |
| 3.4 | 8 | 32 | 56 | 64 | 64 |

These are results for a synthetic layout and one seed. Use them for software regression. They do not establish real pedestrian capacity. [Crowd tests](test_crowdsimulation.cpp) check replay, speed, contact, wall clearance and minimum pair separation between sampled ticks. [Particle tests](test_instancesimulation.cpp) check free flight, impacts, rest and seeking. [Bake tests](test_instancebake.cpp) cover mesh fit, validation and undo.

## Proposed work in order

### 1. Let a simulation travel with the scene

Store an optional versioned recipe next to the authored scene, keyed by a persistent emitter ID. Record prototype references, emitter and obstacle transforms, seed, tick rate, time interval, parameter values, solver revision and geometry fingerprints. Generate an instance ID from the emitter ID and birth ordinal. Keep a separately editable material override keyed by that ID. Moving a card in the node editor should have no effect on the recipe.

Add emitter, obstacle and goal connections in the node editor. Send the resulting snapshots to the OpenGL viewport in batches sharing one prototype buffer. Keep **Bake** as an explicit conversion to ordinary placements. In Wrangler, pin the recipe and exact tick together with the scene. Reject a resume when a dependency has changed. For the first acceptance test, reopen, seek out of order, undo a parameter change and compare every ID and transform with the original run.

### 2. Replace the test floor with measured contact

Start in Copper Court with one stone dropped onto a plane, then the same stone on the rendered sand height field. Share the height field's triangulation, transform, diagonal convention and units with the renderer. Check contact against the actual triangle under the stone. Add swept sphere tests for steps, corners and thin walls, then sliding friction, spin and energy loss. Introduce particle contacts after those single-object tests pass.

For each contact record the tick, point, normal, incoming and outgoing velocities, penetration and change in mechanical energy. Compare bounce height with the analytical plane case. Test a resting object for drift, a fast object for tunneling and a pile for artificial energy gain. Only then try a shallow flow of quartz around the partly buried Venus.

### 3. Study one crowd decision before adding a city

Use a side-by-side experiment in which the same people approach a doorway from two directions. Vary one of door width, local density, preferred speed or right-of-way. Mirror the layout and reverse the priority order to measure bias. Add a finite acceleration budget, reaction time and route choice before attempting stairs or multiple rooms. Track throughput, individual waiting times, overtaking, near contacts, stalls and the slowest agents. A higher count can hide starvation.

### 4. Give the agents a learned preference

The first neural experiment should ask **when does an agent choose to yield?** Keep the geometric solver as the last step. Start from the existing rule-based motion, record its request and its constrained displacement separately, then run a learned policy through the same constraints. No network is trained or loaded by Studio today.

Use three small embeddings with separate inputs. This borrows the experimental structure of the [material, environment and history work](../ROADMAP.md#embedding-experiments). Agent motion needs its own training data and model.

| Input | Information available at the current tick | Intervention |
| --- | --- | --- |
| Agent | Radius, speed preference, acceleration budget and a persistent style code sampled once per agent | Swap style between two agents with the same body and goal. Exclude the numeric ID as a feature. |
| Surroundings | Goal bearing, local wall clearance and relative positions and velocities of nearby agents, expressed in the agent's frame | Mirror the doorway, move a jamb or remove one neighbor. Pool neighbor features in a permutation-invariant layer. |
| History | A short sequence of past requested velocities, actual velocities, contact corrections and time spent waiting | Give two agents the same present state after different delays. Remove the history input to test whether it changes the decision. |

Start with a small feedforward network on the concatenated vectors. Predict a bounded preferred velocity for the next tick and optionally a probability of yielding. Freeze the policy during each rollout. Read every observation from the same start-of-tick snapshot before resolving contacts. Log proposed and accepted motion, constraint corrections and inference time. Fall back to the baseline for missing models or invalid outputs. Preserve double precision through evaluation and contact calculations, and keep model imports outside the renderer.

**First controls.** Compare the existing rule, a network trained to imitate it, and a network without the history embedding. A successful imitation test demonstrates reproducibility of the teacher. It cannot show behavior the teacher never exhibited. A second study needs independently observed or authored examples of yielding. Obtain permission for any recorded trajectories and document their units and sampling rate.

**Holdouts.** Split whole layouts and trajectories before constructing training windows. Reserve unseen doorway widths, densities, opposing traffic and seeds. Report multi-second rollouts as well as one-step prediction error. Compare paired seeds, transit times, acceleration, clearance, correction frequency, stalls and tail waiting time. Reject a policy that seems smooth only because the contact solver keeps correcting it. Replay with IDs permuted and mirrored geometry. Save the policy digest, normalization constants, observation definition and history state with each checkpoint.

**A visual test for vxR.** Follow one numbered agent as it hesitates at a slit of sunlight, yields and re-enters the light. Hold the camera, lens, HDRI and render seed fixed. Compare trajectories first, then shadows and reflections at matched ticks. A moving shadow belongs to the simulation. To diagnose image instability, replay the same frozen snapshot and camera.

### 5. Scale only after measuring

Benchmark 64, 256, 1,024 and then larger groups outside the current 64-agent lab limit. Record neighbor counts, tick cost, memory, snapshot size, viewport upload, renderer acceleration updates and peak frame time separately. Keep deterministic neighbor ordering. Parallelize independent observations first. Concurrent writes to neighboring agents would change the current sequential solver. Evaluate any new ordering against the single-thread reference.

For animation, cache snapshots by tick and recipe fingerprint. Use stable IDs to match shutter samples. Split intervals at births, impacts and disappearances. Compare a static bake with a zero-shutter motion sample before enabling motion blur or temporal denoising. Check sequence restart at a nonzero tick against uninterrupted output.
