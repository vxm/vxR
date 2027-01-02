# vxR Studio

Studio is a macOS OpenGL editor for vxR text scenes (`.vx`) and [Studio binary scenes](SCENE_FORMAT.md) (`.vxb`). The app has its own CMake project and links AppKit, OpenGL and QuartzCore. The renderer has no editor dependency. Studio gives the separate vxR process a text snapshot for each render.

## Launch

From the repository root on macOS with CMake and the Apple command line tools installed, run

~~~sh
cmake -S editor -B editor/build -DCMAKE_BUILD_TYPE=Release
cmake --build editor/build -j 2
open editor/build/vxRStudio.app
~~~

You can also double-click [Launch.command](Launch.command) in Finder. It builds the editor and opens the app. The initial file is [Sun Court](../scenes/brutalist/court.vx). To start with another scene, pass a path to the executable.

~~~sh
editor/build/vxRStudio.app/Contents/MacOS/vxRStudio scenes/ggx_conductors.vx
~~~

The app expects this checkout to remain at its build location. If macOS requests access to the folder containing your scenes, use the system dialog. **Open** lets you select a scene if the initial file is unavailable.

## Workspaces

Use the six tabs above the viewport or ⌘1 through ⌘6. The row below the tabs changes with the task. The scene, selection and document undo history stay together. Labs and the node editor open beside the scene.

| Workspace | Start here |
| --- | --- |
| ⌘1 Scene | Place a mesh, create a linked instance, save a group or pick a focus point. |
| ⌘2 Shaders | Select surfaces, create or assign a material, inspect it and pin a comparison. |
| ⌘3 Nodes | Follow connections, browse shaders or find the next unresolved input. |
| ⌘4 Render | Set the lens and frame, start a still, queue A/B tests or inspect RGB64 values. |
| ⌘5 Crowds | Open either simulation lab, inspect placements or select an instance family. |
| ⌘6 Agents | Jump to Room, Agents, Timing or Memory in Interaction Lab. |

Filter the scene list by category, then search by name, type, conductor or explicit shader reference. Filters narrow the list. Use **Solo** to isolate objects in the viewport.

For a short material experiment, open **File → Open Copper Court** and save a copy. Select two opaque objects. In **Shaders**, choose **New shader…**, select **Brushed bronze** and assign it to the selection. One undo reverses creation and both bindings. Use **Nodes → Shaders** to inspect the links, then **Render → Render Setup…** for a still using the current edits.

## Saving and converting scenes

**Open** accepts both formats. **Save** (⌘S) keeps the current format. Studio checks for outside changes before replacing the file atomically. **Save a Copy…** (⇧⌘S) keeps the format and opens the new copy. Use **File → Save Binary Copy (.vxb)…** or **File → Save Text Copy (.vx)…** to switch formats. The copy includes unsaved edits and adjusts known relative asset paths for its new directory. While switching to the copy, Studio keeps your view, selection, open inspector and draft still settings for this session. Keep the original assets accessible.

The [storage guide](SCENE_FORMAT.md) explains which data belongs to the scene, the renderer and the labs. VXB 1 keeps the complete source and a checked binary64 index. It may use more disk space than text. Keep using `.vx` for the renderer CLI and text diffs.

To convert without launching the interface, use fresh output names in an existing directory. The converter refuses to overwrite an existing file.

~~~sh
studio=editor/build/vxRStudio.app/Contents/MacOS/vxRStudio
"$studio" --convert-scene editor/examples/Copper-Court.vx Copper-Court.vxb
"$studio" --convert-scene Copper-Court.vxb Copper-Court-copy.vx
~~~

## First edit

1. Choose **Save a Copy** to open a working copy. The editor rewrites relative mesh, height, density, image, lens and texture references when changing folders. Assets stay in place.
2. Click Venus in the viewport and open **Material** in the right sidebar. Try changing copper roughness from 0.33 to 0.12. **Node** lets you assign another shader. **Camera** shows the active lens while Venus stays selected.
3. Drag the green **Move** arrow up to lift Venus out of the sand. Press **E** and drag the green ring to turn her around world Y. For precise edits, type a coordinate in the inspector and press Return or Tab. The position fields show the object origin in world units. **Active** controls whether vxR loads the node.
4. Orbit and dolly to inspect your changes. **Set Camera** writes the viewport pose to the active camera. Its focus distance and lens settings remain unchanged. **Camera** goes back to the stored pose.
5. **Render Preview** renders the current document from its scene camera, including unsaved changes. **Save** writes to the open file atomically. If the file changed externally, use **Save a Copy** to preserve both versions.

| Control | Action |
| --- | --- |
| Click / drag away from a handle | Select a visible surface / orbit |
| ⌘ click in the viewport or scene list | Add or remove a geometry from the selection |
| Shift-click in the list | Select a range of geometries |
| ⌘A in the viewport | Select the editable geometries matching the scene filter |
| ⌘G | Name the current selection and add it to **Saved Groups** |
| Q | Select without showing handles |
| W | Move along world X, Y or Z. Drag the white center in the view plane. |
| E | Rotate around a world axis by dragging its ring |
| R | Scale along a local axis for one mesh or a world axis for a group. Drag the white center right or up to enlarge uniformly, left or down to shrink. |
| Shift while dragging a handle | Snap the change to 0.1 scene units, 15° or 0.1× |
| Esc during a drag | Cancel the edit |
| S | Toggle **Solo** to isolate the selection in OpenGL |
| Shift-drag away from a handle or right-drag | Pan |
| Scroll | Dolly toward or away from the pivot |
| Option-drag | Translate the selected object in the view plane |
| F / C | Frame the selection / return to the scene camera |
| P, then click | Focus the saved camera on a visible surface. Press Esc or P again to cancel. |
| ⌘I | Reference an ASCII PLY mesh at the camera focus point in its original units |
| ⌘D | Duplicate with a unique name at the same position. Move the copy to separate it. |
| ⇧⌘D | Create a linked mesh instance and switch to Move |
| ⌘Z / ⇧⌘Z | Undo / redo a scene edit |
| ⌘O / ⌘S / ⇧⌘S | Open / save / save a copy |
| ⌘R | Start or stop a preview |
| ⇧⌘R | Open Render Setup for a custom still or find a scene control |
| ⌘U | Inspect one or two existing vxR RGB64 masters |

## Transform handles

Use the toolbar or press **Q W E R** with the viewport or scene list focused. X is red, Y green and Z blue. Grab an axis by its label, line or tip. During a drag, the active handle turns yellow and the viewport displays the change. Release to commit one undoable edit. **Solo** follows geometry selected in the list and clears when you select a non-drawable node. The full scene stays active for **Render Preview** and saving.

Meshes, mesh instances and height fields support all three tools. Rotation and scale use the center of the local bounding box, including for the inspector buttons. A mesh with an offset origin can therefore change its position fields while turning in place. Press **F** if the pivot is outside the view. Editing a mesh instance changes only that instance.

Spheres and grid bounds use the center scale handle to edit radius and size respectively. Cylinders use X or Z for radius, Y for height and the center for both. These primitives support translation and scaling. Moving a grid does not move separate carving nodes. Use the inspector for planes.

### Editing several objects

Select Venus, then ⌘ click the stairs. The inspector shows the selection and its shared pivot. Click a member name to inspect just that object, or **−** to remove it from the selection. In the viewport, ⌘ click picks through the gizmo. Shift-click also toggles a surface away from the handles. **Frame** and **Solo** work on the entire selection.

Move, rotate and scale operate on all selected placements in one undo step. Each object contributes its transformed bounding-box center once to the shared pivot. Rotation turns the objects and their positions around this point. Scale changes their sizes and spacing. Groups containing a sphere, cylinder or grid use uniform scale. Those primitives move around the pivot during rotation and retain their fixed orientations. Planes, inactive geometry, missing meshes and hidden prototypes are excluded from group transforms.

### Saving and recalling groups

1. Select one or more objects. Press **⌘G** or click **＋ New** in **Saved Groups** below the scene list.
2. Enter a unique name, click **Create Group** and save the scene with **⌘S**.
3. Reopen the file and click the group name. Studio clears the scene filter and selects the available members. **W**, **E**, **R**, **Frame** and **Solo** now work on that selection.

Groups can overlap. Try [Copper Court](examples/Copper-Court.vx) with **Copper trio** for the original statue and both instances, or **Linked pair** for the instances alone. These are saved selections. Objects retain independent transforms, and clicking an individual object still selects it separately.

Use **•••** beside a group to rename it, replace its members with the current selection or delete the group. Changing the selection alone leaves membership intact. Deleting a group keeps all its objects. Deleting an object in Studio removes it from every group and drops any groups left empty. Undo restores those memberships together with the object.

Studio saves memberships by unique node name in versioned `// vxRStudio.group v1` comments below the two required scene header lines. The renderer ignores those comments. Reordering nodes is safe. External tools that strip comments or rename nodes can break groups. Studio skips unavailable or ambiguous members on recall and retains their references until you replace membership.

### Linked mesh instances

Select a mesh and click **＋ Instance**. The new object starts at the same position, so drag an arrow to separate it. The original mesh stays independent. Studio creates or reuses an invisible `vxGeometry` prototype, then adds a `vxInstance` referencing it. Creating both nodes takes one undo step. Repeat **＋ Instance** on a placement to reuse its prototype and any per-placement material overrides. New instances from a prototype start at identity. Emissive meshes must remain standalone.

**Show Prototype** on an inheriting placement opens the shared source. **Select Instances** on a prototype or placement selects all drawable placements that reference it. Each has its own transform. Editing the shared mesh or its default material affects inheriting placements.

**Save** stores transforms, prototype references and named groups in the open `.vx` or `.vxb` file. **Save a Copy** rebases relative asset paths and keeps the selection. After reopening a scene, click a saved group to recall it or use **Select Instances** for all current placements of a prototype.

## Scene nodes

Open **Scene → Node Editor…** (⌘N) to edit connections in the current document. Select a card to select the same node in the viewport and inspector. **Inspect** brings the main window forward. Type a name, type or conductor in the search field and press Return to cycle through matches. Use **Connected** to isolate a node, its inputs, their providers and its immediate consumers. A selected placement shows the material inherited through its prototype.

Choose **Shaders** in the node editor to see the shader library alongside the selected object and its prototype. Use **Show shader** and **Back to object** to follow the binding. **Edit material** opens the inspector. To change several objects, use **Assign…** in the main Shaders workspace. Studio validates every connection before changing any of them. For a selection that includes glass, **Assign…** lists compatible dielectrics. The six GGX presets can still be added to the library. A glass instance must inherit its material. Edit the prototype for that case.

- Drag an amber shader output to a shader input. Blue connects mesh prototypes to instance sources, purple connects images to dome image and lighting inputs, and green assigns a grid to a cut, fractal or geometry operation. An untargeted grid geometry can affect all grids.
- In **File → Open Copper Court**, drag `quartz` to the shader socket on `venus_instance`. Only that placement changes. Choose **Inherit shader** to remove the override. Undo and redo use the same history as the inspector. Save the scene to keep changed references.
- Drag cards to arrange them, drag the background to pan and scroll to zoom. **F** reveals the selected card, **0** fits all visible cards and **Arrange** resets the layout. Card positions are temporary. The graph edits existing scene references. Use the inspector for individual parameters.

## Particle and crowd labs

See the [instance research plan](INSTANCE_RESEARCH.md) for training, held-out measurements, solver limits and next experiments.

Start Crowd Lab with **Bottleneck**, **Crossing**, **Wide door** or **Light flow**. Type values into the numeric controls to repeat a setup exactly. Follow an agent by ID while comparing the two policies. **Bake A** and **Bake B** place static instances at the chosen tick. The same distinction applies to **Bake instances** in Particle Lab.

Open **Scene → Particle Lab** (⌘P) or **Scene → Crowd Lab** (⇧⌘P). Each lab previews five seconds at 120 simulation ticks per second. Play, pause, scrub or step one tick at a time. **Reset** returns to tick zero and keeps the parameters. **Next** changes the seed. Scrubbing leaves the scene untouched.

| Experiment | What to try | What it models |
| --- | --- | --- |
| Particle Lab | Set **Burst**, count 12 and seed 271828. Step between ticks 240 and 600 with default gravity and restitution. | Spheres under constant gravity bounce on a frictionless plane at y = 0. Mint indicates zero vertical velocity after settling. They can slide and pass through one another. |
| Crowd Lab | Keep count, radius, speed, seed and tick fixed. Compare a narrow and a wide doorway. Toggle **Velocity** and **Agent IDs**. | Discs steer towards goals on a flat floor. The counter includes an agent once its whole disc is past the wall. White lines show velocity scaled by 0.3 seconds. This is a controlled navigation test with a single opening. |

### Compare a neural yield with the original steering

1. In **Crowd Lab** choose **Bottleneck** and **With history**. This loads 64 agents, seed 271828, width 0.90, radius 0.14 and speed 1.40. A uses the original rules. B can ease off before contact. Both start from the same positions and use the same collision solver. Amber discs approach the door, coral discs brake voluntarily and mint discs have cleared the wall.
2. Choose **Find yield**. It searches from the start for the first step with at least 10% braking and less than 1% forced loss. At tick 29, agent 4 requests 1.22 units/s in B and gets it. Step forward once to see the solver intervene. Click a disc in either lane to inspect that ID in both. Click empty space to clear the selection.
3. Make the window taller if the **100 ms loss** panel is hidden. The chart replays the current step and the next eleven on separate copies. Solid bars show how much requested forward progress the solver removed. Pale extensions show the additional loss relative to the original intended step, including voluntary braking. The amber line marks the 25% threshold used to label the **mean** over a training window. With no selection the panel averages all agents, including those already through. It omits incomplete windows.
4. Switch B to **No history**. This separately trained model still sees neighbors' velocities, but lacks the agent's prior losses and waits. At tick 29 its score falls below the braking threshold. Play to five seconds and widen the door to 3.40 to compare an uncongested run. The lane headers report crossings, cumulative solver correction and waiting time per agent, and the number braking now.

The network predicts a slowdown over the next 100 ms. A fixed response caps braking at 40%. The [research notes](INSTANCE_RESEARCH.md#neural-yielding-experiment) give the full results and commands for reproducing the report, CSV trace and weights. Training runs offline.

### Opposing traffic and local planning

In **Crowd Lab** (⇧⌘P), enable **Opposing**, click **Crossing**, select **Cooperate** under B and click **Find yield**. The preset uses 64 agents, seed 271828 and width 1.05. A always uses the original contact solver and rule steering. The two streams aim at opposite halves of the opening. The arrows count crossings in each direction. Blue agents approach from the right, amber from the left. Coral marks voluntary braking, mint marks clearance.

At tick 121 look for the link from 7 to 10. It shows the largest observed gain in a paired 0.75 s test. The label gives the actor's delay and the change in combined crossing times. Those times are capped at the observation horizon. The 100 ms chart uses a different measure, forward progress. Jump to tick 600 to compare complete five-second runs. The [study](INSTANCE_RESEARCH.md#does-yielding-help-another-agent) explains the controls and limitations.

Click an agent and choose **Agent view** to see trial B from its eye position, looking along its direction of travel. **Hear footsteps** plays a 350 ms stereo sample at the current tick. Here blue means oncoming traffic and amber means the same direction. These are diagnostic proxies and synthesized footfalls. The app uses no microphone or desktop capture.

For a slower local comparison, choose an oMLX mode and click **Plan**. The planner runs separately from playback. **Group** gives the model measured consequences of up to three verified alternatives. **Eyes + ears** asks the leading eligible actor about giving way using its view and two relative footstep levels. The model receives no forecast or audio recording in this mode. A 0.25 s decision interval limits requests to 18 in five seconds. Steps with no qualifying offer skip inference. The GUI retains one completed plan per mode for matching settings. **Replan** runs inference again. The application discards stale results if settings change.

**Local setup.** The standard build places `crowd_cooperate` next to `vxRStudio.app`. The two optional MLX model folders below are local assets excluded from Git. This Mac has both under `editor/build/omlx-models/`. A fresh build elsewhere needs the local model folders or an existing oMLX server on 127.0.0.1 port 8585. Studio never downloads weights.

| Mode | Folder from mlx-community | Tested revision |
| --- | --- | --- |
| Group | `Qwen2.5-0.5B-Instruct-4bit` | `a5339a4131f135d0fdc6a5c8b5bbed2753bbe0f3` |
| Eyes + ears | `SmolVLM-500M-Instruct-4bit` | `462811eef5e83cee4df69ef545b31cd6adf0cc50` |

When the folder is present the helper launches a private loopback server via `/Applications/oMLX.app/Contents/MacOS/omlx-cli`, with one request at a time, safe memory guard and cache disabled. It stops the private server after planning. The helper refuses more than 750 MiB of safetensors in this folder. That disk-size check does not cap runtime memory. A separate existing server is left running. The motion and counterfactual calculations use binary64. The two local language models use quantized weights.

**Logs.** Both labs automatically write JSON Lines in `images/editor/simulations/`. **Log** reveals the session in Finder. Each file records recipe revisions, displayed ticks, measurements, selected agent transitions and cooperative choices between redraws. Planning produces a linked log with the options, measured outcomes, reason codes and action sequence. Visual plans also store the exact observation PNGs and synthesized WAVs. Logs contain structured decision evidence. A 64 MiB session log limit or a failed write stops playback and raises a visible warning. Keep log files with their observations. See [replay](INSTANCE_RESEARCH.md#evidence-and-replay) for offline playback from the CLI.

### The meeting

Try [the four-person meeting](meeting/README.md) outside Studio. The rules run needs Python 3.10 or newer. The optional language-model trial uses the local Rocket-Next checkout and the small Qwen weights above. Both produce a self-contained replay and per-turn logs. Neither opens a viewport or changes the scene.

```sh
python3 -B editor/meeting/run.py
editor/meeting/rocket.sh
editor/meeting/rocket.sh --discussion
```

Open `meeting.html` in the printed directory. In the first two modes, jump to **Missed line** and advance one step to see whether the chair asks for clarification. **Objection** appears when the first vote triggers a second round.

The [free-form discussion](meeting/README.md#free-form-discussion) gives all four people the same facts. They write their own remarks and vote privately. Compare the final vote with a replay that removes other people's words. The experiment keeps both the transcript and the exact evidence shown to each voter.

Run `editor/meeting/rocket.sh --beliefs` to give each seat [private, source-backed beliefs](meeting/README.md#private-beliefs). Select **Missed report** and **Relay** in the replay to follow one notice from Nico to Bea to Mara. The replay separates recommendations calculated from the records from the model's private ballots. Add `--likely-first` to repeat the meeting with the more probable description of each fact.

### Interaction Lab

Use the **Agents** workspace to open a section directly. **Room** controls the divider, **Agents** selects the behaviour being tested, **Timing** adjusts delays and speech lengths, and **Memory** manages a meeting series. The plan and selected turn stay visible. The inspected listener and the **Hear as** playback seat can differ.

Choose **Scene → Interaction Lab** (⇧⌘K) to inspect a recorded meeting without starting a language model or opening a second OpenGL view. Studio looks for completed version 1 private-belief logs in `images/editor/meeting`. Use **Open Log…** to choose a `beliefs.jsonl`. The [included example](examples/Meeting.v1.jsonl) keeps the opening state, eight speech requests and their matching turns, and the ballot summary from the default trial. It omits the inference diagnostics and separate control runs.

**Compare** reruns the eight turns from each person's initial sources. The four rows apply the divider to neither channel, sound alone, sight alone or both. The plan and **Evidence** follow the combined case. **Original** keeps the recorded observation, words and model ballot separate. Those words can contradict the evidence. Only an audible, explicitly shared card adds a source. Repeating it never counts twice. Final simulated venue recommendations use the private belief rule in [beliefs.py](meeting/beliefs.py), with the confidence threshold from the recording.

1. Select **Missed report** with **Original rules**, **On request**, the trolley enabled and no extra noise. Nico speaks on turn 4. At an open table, Mara sees him but misses his words at −7.30 dB, below the 6 dB threshold. On turn 5 she asks for a repeat. Bea can relay the drilling notice on turn 7 if she heard Mara and received the original. Click **Relay** to see Mara's confidence in a quiet Garden drop from 80% to 7.5%.
2. Try **Eye level** (142 cm), then raise the divider to 178 cm. At 50% visibility Mara still notices the missed turn. At 0% she makes no request, Bea holds the notice and Mara stays with the Garden. **Scheduled** restores the original relay rule, even without a request. Bea still has to hold the notice and listeners must hear her.
3. Turn off the trolley to remove 22 dB of masking on turn 4 only. With sound occlusion alone, the visible speaker prompts a request. With sight occlusion alone Mara hears Nico. Only the combination prevents both routes.
4. With the trolley on, set **Noise** to +9 dB. Pick Ivo on turn 3. Bea's sound check reaches him at 7.15 dB at the open table and 5.57 dB around the divider's narrow side. He later learns about drilling but lacks enough evidence for a quiet Atrium, so the rule returns Wait.

The room uses the recorded seat positions. **Raytrace Turn** renders the overview or a listener's view with the existing two-worker preview, pause and recovery. The listener camera is 1.42 m high and the listener's figure is omitted. **Edit Stage…** opens an editable snapshot with named groups. The OpenGL grid proxy shows the bounding cube until the renderer applies its cuts. Edited copies do not feed back into the trial.

**Model limits.** The plan traces 3,228 double-precision rays per projected head against the head spheres and the divider. At least half visible counts as noticing a speaker. This is an explicit behaviour assumption. Sight alone supplies no facts. The plan shows the horizontal centre line separately. The simulation uses geometric visibility and does not read rendered pixels.

Speech starts at the recorded open-table signal-to-noise ratio. All branches share any added noise. For blocked mouth-to-ear segments the sound estimate uses the shorter of a route over the top and one around the sides. For excess distance Δ in metres, the single-band approximation uses `N = 2 Δ × 2000 / 343` and subtracts `-10 log10(0.01 + 0.99 / (1 + 20 N))` dB. These parameters are assumptions. The model omits phase, reflections, frequency-dependent materials and speech recognition. Each branch logs the chosen path length and travel time at 343 m/s.

#### Play a voiced meeting

Choose **Scene → Interaction Lab → Replay missed notice… → Nico over Bea · 99500042** and click **Play Meeting**. The first play prepares the voices on a background queue. Subsequent plays reuse the fitted voices. **Pause** freezes all voices together, **Resume** continues from the same sample and **Stop** also cancels preparation. Changing the recording, simulation settings or listening perspective stops playback. Selecting a different turn or inspecting another listener keeps the audio running.

The plan highlights everyone speaking at the current audio position, including both voices during interruptions. The time display follows the audio cursor. The turn inspector, saved memory and raytrace snapshot keep their selected positions. Playing a meeting cannot add it to memory.

For an A/B test, select **Predict endings** and listen from 15.400 s. Nico talks across the end of Bea's warning. Switch to **Give floor back** and play again. Nico starts at the same instant, stops at 15.600 s, waits 925 ms and resumes at 16.525 s. At Mara's seat the model counts 1,105.716 ms of overlap in the first case and 200 ms in the second. Her simulated recommendation changes from Garden to Atrium. Speech reception still uses the existing timing and signal rules.

**Source stereo** plays the speakers before propagation, with captions. The voices use short scripted lines for the venue exercise. The recording has no word timings and its free-form remarks can disagree with the evidence cards. **Original** retains that transcript. The spoken cues follow the simulated actions, including asking for a repeat, withholding the notice and losing a turn.

Studio uses installed English macOS voices, preferring Samantha for Mara, Daniel for Ivo, Tessa for Bea and Rishi for Nico. It tries local alternatives if needed and reports an error if four distinct voices are unavailable. No language model or microphone is required.

[MeetingAudio.mm](MeetingAudio.mm) uses 24,000 stereo frames/s, exactly 200 per simulation tick and 125 clock units per frame. It [fits each utterance](SpeechFit.cpp) to its active speech budget using waveform similarity overlap-add, then splits it at the handback and resumes from the next source sample. Four-millisecond edge fades stay inside the intervals. Mixing uses double precision before conversion to a 16-bit listening WAV.

Studio writes `meeting.wav`, `voices.json` and `transport.jsonl` under `images/editor/interactions/voices/voices-<id>/`. The manifest records the text, voice identifiers, comparison log, sample ranges and source offsets. The transport log records preparation, playback, pause, resume, stop, cancellation and errors. The following commands generate the same comparison headlessly without opening an audio device. Each invocation writes a new directory under the chosen output path.

~~~sh
cmake --build editor/build -j 2 --target interaction_compare
for policy in anticipate repair
do
  editor/build/interaction_compare --voices --policy "$policy" --divider-cm 142 \
    --mara-ms 600 --bea-ms 250 --ivo-early-ms 500 --nico-early-ms 1000 \
    --request-ms 1200 --relay-ms 3000 --speech-seed 99500042 \
    --out "images/editor/interactions/voices/$policy"
done
~~~

#### Listening from a seat

Choose **Scene → Interaction Lab → Replay missed notice… → Mara · Divider A/B**. Press **Play Meeting** on **A · Divider 178 cm**, then switch to **B · Bypass divider** and play again. **From selected turn** starts 150 ms before Bea speaks on turn seven. Clear the checkbox to hear the full meeting. **Hear as** lets you choose Mara, Ivo, Bea or Nico independently of the turn inspector. The listening ring stays at that seat and speaker highlights follow arrivals. Seat playback omits the live captions.

Listen for “in the garden” as Nico starts talking at 15.400 s. Both versions replay the same performance of the combined sight and sound branch. B removes only the acoustic effect of the divider. The voices, interruptions, background noise and playback gain stay matched. Switching routes leaves decisions and memory alone. To compare decisions, use the independently simulated branches in the comparison log.

| Screen | Bea’s signal over competing sound at Mara during overlap | Fraction of Bea’s warning above threshold | Mara’s simulated choice |
| --- | ---: | ---: | --- |
| Open, either run | 3.54 dB | 63.1% | Garden |
| 142 cm, on request | 4.63 dB | 63.1% | Garden |
| 178 cm, scheduled | 14.81 dB | 100% | Atrium |

These are two separate pairs using **Predict endings** and seed 99500042. At 178 cm Mara can lose sight of Nico, so the preset schedules Bea’s relay in both branches. This keeps the interruption testable. The tall divider attenuates Nico by 13.64 dB at Mara while Bea has a direct path. The simulation requires at least 6 dB for 80% of a message. A human listener may still understand words below that threshold. The audio keeps masked words audible at their modeled levels.

[MeetingListener.mm](MeetingListener.mm) uses the logged speech levels, single-band divider loss and fractional propagation delays. Each listener faces the table centre. Stereo panning approximates direction. The listener’s own voice is centred at zero delay with a 60 dB reference. Room noise starts at 37 dB. With the trolley enabled, its local rolling sound raises Mara’s noise floor by 22 dB during Nico’s first report. These are relative simulation levels. Headphones are uncalibrated, and the model omits ear-specific filtering, frequency-dependent transmission and room reflections.

To save all four seats without playing audio, run the following from the repository root. Use a fresh output directory for each pair. Substitute `--listen Mara` for one seat.

~~~sh
root="images/editor/interactions/voices/hearing-$(date +%Y%m%d%H%M%S)"
compare_divider() {
  local cm="$1"
  shift
  editor/build/interaction_compare --listen all --divider-ab --policy anticipate \
    --mara-ms 600 --bea-ms 250 --ivo-early-ms 500 --nico-early-ms 1000 \
    --request-ms 1200 --relay-ms 3000 --speech-seed 99500042 \
    --divider-cm "$cm" "$@" --out "$root/$cm" &&
  python3 editor/compare_hearing.py "$root/$cm"
}
compare_divider 142
compare_divider 178 --scheduled
~~~

Each seat has `divider` and `bypass` directories with full WAVs, manifests and transport logs. The manifests link the performance ID to the simulation and record paths, levels, arrival samples and masking. [compare_hearing.py](compare_hearing.py) checks the pairing, copies the unmodified samples from turn seven onward into `<seat>-AB.wav` with a 750 ms gap, and writes `hearing.csv`. Pass `--turn 1` for the whole meeting.

#### Reaction times and interruptions

**Try overlap** sets the divider to 142 cm, restores the trolley and on-request policy, and selects Bea listening to Mara on turn 5. **Timing** compares the final recommendations against a control in the same room with both response delays at 250 ms and no early starts. **Reset timing** restores just those four values. **Compare** isolates the divider effects under the selected timing.

| Mara delay | Ivo early | Overlap at Bea | Mara's final rule choice |
|---:|---:|---:|---|
| 250 ms | 0 ms | 0 ms | Atrium |
| 600 ms | 0 ms | 0 ms | Atrium |
| 250 ms | 500 ms | 0 ms | Atrium |
| 600 ms | 500 ms | 306.88 ms | Garden |

Under the original rules at 600 / 500 ms, Bea misses Mara's request. Selecting **Scheduled** restores the relay. Try a different failure with **Reset timing** and **Nico early** at 1000 ms. Bea sends the notice, but 455.72 ms of her relay overlap Nico at Mara's seat. Even the scheduled relay fails to change Mara's mind.

The recordings contain no speech timestamps. [MeetingTimeline.cpp](MeetingTimeline.cpp) uses a synthetic 18.3 s script, independent of the words and inference durations. The first four reports last 2 s each with 0.5 s gaps. Mara starts after processing Nico's last sound plus her delay, and speaks for 1.2 s. Ivo takes the floor at 11.5 s and stops at 13 s. Bea waits for Ivo's last sound plus her delay and speaks for 2 s. Nico starts at 15.8 s and stops at 18.3 s. Advancing Ivo or Nico changes only the onset. They take priority in a tie. A response that has started continues during an interruption. A response that has yet to start when the next speaker begins loses its slot.

For each seat, intersect the half-open speech intervals after propagation. During overlap, the other voice's received power adds to background noise. Speaking masks the listener's own hearing. The listener must meet the recorded SNR cutoff for at least 80% of the message. This is an experimental rule, so a small timing change near the cutoff can change a decision. Only complete, understood messages deliver evidence. A relay still requires custody of the original source.

[SimulationClock.h](SimulationClock.h) defines 120 ticks/s for meetings, crowds and particles, with 3,000,000 integer time units/s. Acoustic arrivals round up to a sub-tick unit. Perceptions commit on the first tick at or after the last sound. Reactions round up to a tick after this delay. The logs distinguish simulation time from host time. `sampleAtTick:branch:` returns just the active speakers and private records at that tick, including after a rewind. The three labs share time coordinates and run independently.

Each new setup writes `images/editor/interactions/logs/comparison-<id>.json`. **Copy Log Path** retrieves it. Scrubbing reuses the comparison. The version 6 log holds the inputs, controls, four ordered event streams, listener intervals, evidence, rule decisions and observer estimates. Times and durations use the shared integer units unless explicitly labelled in ticks or milliseconds. **Log** shows the selected moment. Scene exports and previews include `interaction.json` and `comparison.json`. A stage shows the middle of simultaneous speech where available, otherwise the middle of the speech or the lost slot's deadline. `atStageTick` records knowledge at that instant separately from the turn result.

Run the identical experiment headlessly on macOS from the repository root. Pass a saved `beliefs.jsonl` as a positional argument to replace the bundled example.

~~~sh
cmake --build editor/build -j 2 --target interaction_compare
editor/build/interaction_compare --divider-cm 178
editor/build/interaction_compare --divider-cm 142
editor/build/interaction_compare --no-trolley
editor/build/interaction_compare --noise-db 9
editor/build/interaction_compare --scheduled
editor/build/interaction_compare --divider-cm 142 --mara-ms 600 --ivo-early-ms 500
editor/build/interaction_compare --divider-cm 142 --bea-ms 250 --nico-early-ms 1000
editor/build/interaction_compare --divider-cm 142 --timing-study
~~~

The study writes 13 comparison logs and a `timing.csv` with one row per setting and branch. Repeat with `--scheduled` or `--no-trolley` to isolate the two controls. Custom reaction delays accept 0–3000 ms and early starts accept 0–1000 ms. The UI offers 50 ms steps.

#### Learning when to yield or ask again

Choose **Try overlap** and switch from **Original rules** to **Both learned**. In **Agents**, compare the same room, starting evidence and planned interruptions. On turn 5 Ivo waits 325 ms. Bea now hears Mara ask for a repeat, so on turn 7 she passes along the drilling notice. Mara changes her recommendation from Garden to Atrium. **Timing** answers a different question by keeping the chosen policy fixed and changing the delays.

| Studio | CLI policy | Who can act |
|---|---|---|
| Original rules | `rules` | Mara requests a repeat after a visible miss. Ivo and Nico start as scheduled. |
| Learned yielding | `yield` | Ivo and Nico decide whether to wait. Mara keeps the original rule. |
| Learned requests | `repeat` | Mara decides whether to ask. Ivo and Nico start as scheduled. |
| Both learned | `learned` | Both decisions use the [trained networks](ConversationTraining.md). |
| Always respond | `reactive` | Wait on any current cue and ask after any detectable miss, subject to the same deadlines. |

Mara can detect a voice at 0 dB even when it falls below the 6 dB comprehension threshold in these recordings. Seeing at least half a head during speech also counts as a cue. The request network uses the cues and her own recent comprehension. A missed slot, direct understanding, no cue or a **Scheduled** relay suppresses a request. Only hearing the actual source can add evidence.

At their planned start, Ivo and Nico check local activity, elapsed time and an expected duration. A speaker who yields samples the cues each tick until quiet, then leaves one tick of space. Later slots move by the wait. At the default lengths the duration estimates match the scripted 1.2 and 2 s exactly. Even when Mara makes no request or Bea shares no evidence, their regular turns still contain speech unless they lose the floor. A delay can therefore protect an ordinary line without changing the final recommendation.

The models run locally with frozen weights trained on synthetic examples. The recording provides the starting evidence and signals. It never supplies training labels. Branch logs include `decisions` with local cues, history or elapsed time, controller, score when evaluated, action and wait. An event's `decisionIndex` points to its entry. `policyControl` reruns the original rules with the selected timings and both channels. `timingControl.both` uses the selected policy with default timing. The simulated interventions leave the recorded words and ballots intact.

~~~sh
cmake --build editor/build -j 2 --target interaction_compare train_conversation
editor/build/train_conversation --verify
editor/build/interaction_compare --policy learned --divider-cm 178 --no-trolley \
  --mara-ms 600 --ivo-early-ms 500 --nico-early-ms 1000
editor/build/interaction_compare --policy-study --divider-cm 142
editor/build/interaction_compare --policy-study --divider-cm 178 --no-trolley
~~~

Each policy study runs five policies over the same 13 timing cases. It writes 65 JSON logs, all four branches in `policies.csv` and combined-channel totals in `policy-summary.csv`. To inspect a single policy across timings, use `--timing-study --policy learned`.

**How often did Mara receive the drilling notice?** Each cell counts cases out of 13 with both channels affected. The default and likely-first recordings agreed case by case. They share inputs, so these are repeated checks of the same scenario.

| Divider and background | Rules | Yield only | Request only | Both learned | Always respond |
|---|---:|---:|---:|---:|---:|
| 142 cm, trolley | 6 | 12 | 6 | 12 | 12 |
| 178 cm, no trolley | 0 | 0 | 9 | 12 | 12 |
| 178 cm, trolley | 0 | 0 | 0 | 0 | 0 |
| 142 cm, no trolley | 13 | 13 | 13 | 13 | 13 |
| 142 cm, trolley and +13 dB | 0 | 0 | 0 | 0 | 0 |

At 178 cm without the trolley, Mara detects Nico at +1.06 dB with no view of him. In the custom run above, she asks, Ivo waits 325 ms and Nico waits 475 ms. Those 800 ms let the question and reply get through. At a 2,250 ms reaction delay she loses her slot before anyone can detect a response.

Always responding matched the learned notice counts. Both added 2.875 s across the 13 trials in each condition, even when Mara already knew the fact. Under +13 dB extra noise the learned policy skipped 12 requests that would have gone unheard. In a separate 142 cm trolley trial with only `--mara-ms 850`, it accepted 56.88 ms of harmless overlap and saved 75 ms. The [synthetic tests](ConversationTraining.md) also show a cost to selectivity. The request model missed some recoverable lines.

#### Predicting the end of a turn

Select **Try overlap** in Interaction Lab, set **Nico early** to 1000 ms and choose **Predict endings**. Change **Mara speaks** and **Bea speaks** independently. The **Agents** panel shows the same meeting under **Always yield**, the time difference, forecast scores, overlap at the relevant seats and whether Mara received the notice.

Mara's request and Bea's reply can now last 700–2100 ms and 1100–3000 ms respectively. The duration estimates stay at 1200 and 2000 ms. When a question outlasts an interruption, Bea waits for both voices before responding. Snapshots cover completed turns in script order. Perceptions retain their individual arrival times.

All three policies use the same learned repeat requests and eligibility checks.

* **Always yield** waits for both local cues to stop, then adds one tick of quiet.
* **Elapsed only** estimates whether the speaker will finish within 200 ms from channel availability, elapsed speech and the fixed duration estimate.
* **Predict endings** adds simulated pitch change, speaking rate and mouth movement. Only cues that have reached the incoming speaker are available. These are [synthetic observations](EndingTraining.md). The recordings contain neither measured prosody nor video.

The two predictors check every 50 ms while a local cue remains active. An early start requires at least 900 ms of observed speech, a previous score of at least 0.80 and a current score of at least 0.98. If the score falls, the agent keeps listening. These scores and thresholds are experimental. The simulator knows the planned duration to produce speech, but the predictors receive neither that duration nor the true end time.

~~~sh
cmake --build editor/build -j 2 --target train_ending interaction_compare
editor/build/train_ending --verify
editor/build/interaction_compare --divider-cm 142 --mara-ms 600 --ivo-early-ms 500 \
  --nico-early-ms 1000 --length-study
editor/build/interaction_compare --divider-cm 142 --mara-ms 600 --ivo-early-ms 500 \
  --nico-early-ms 1000 --policy anticipate --request-ms 1550 --relay-ms 2350 --speech-seed 47000000
~~~

The study crosses five lengths for each of the two turns and three performances per pair. The 75 cases share the room, timings and initial evidence. Each case runs all three policies with a matched seed. The CLI writes 225 comparison logs, `length.csv` and `length-summary.csv`. The CSVs cover both channels together. Time saved measures the last speech end against the matched always-yield run. A false early start means the current speaker was still active more than 200 ms later. An interrupted reception counts a listener who lost a line to overlap. These measures differ because the listener may still have heard enough to understand.

Comparison logs store the `speechSeed`, durations, `yieldControl` for these policies and each floor decision's `endingChecks`. The event stream links the forecast to its simulation time. Each check records inputs, score and action separately from the later `endedWithinHorizon` evaluation.

#### Recognizing an interruption and giving the floor back

In **Interaction Lab**, load the bundled example or the original private-belief meeting. Choose **Replay missed notice…** and select a performance. This sets **Give floor back**, restores the original timing, lengths, room and seed, and starts Ivo and Nico with neutral intentions. The **Agents** panel compares the result with **Predict endings**. Change just the interrupter’s private goal to see how long they keep talking after recognizing the same interruption.

Ivo can interrupt Mara's question. Nico can interrupt Bea's reply. After an anticipated start, the [continuation classifier](RepairTraining.md) checks the preceding voice at 100 ms and every 50 ms thereafter. It looks for renewed speech and mouth movement. During the agent's own speech, the voice cue needs at least 12 dB of signal over background noise. This higher detection threshold is a proxy for self-masking. The agent can detect activity without understanding the words.

**What is private?** Ivo and Nico each have a configurable priority. Neither sees the other's setting. The model receives local observations only. A score of at least 0.50 signals that the other voice may continue. The private priority sets how long this signal must stay strong before acting.

| Private goal | Additional confirmation | Effect |
|---|---:|---|
| Protect turn | 0 ms | Stop on the first strong indication. |
| Neutral | 50 ms | Wait one more check. |
| Press ahead | 500 ms | Keep speaking unless evidence persists for half a second. |

These priorities are assigned by the experimenter. They do not change the words, source confidence, repeat policy or venue preferences. The log reveals both priorities for analysis. Neither the sampled state nor the eye-level snapshot exposes them. Each listener estimates the incoming speaker's priority from locally visible or audible activity.

When an agent stops, the interrupted speaker keeps talking. The agent waits for local silence plus a quiet tick, then finishes the remaining speech. The first overlap still counts at every listener. The pause adds time to the meeting and shifts later slots. Each listener's clarity denominator counts speech only. The same 80% comprehension requirement and source ownership rules still apply.

~~~sh
cmake --build editor/build -j 2 --target interaction_compare train_repair
editor/build/train_repair --verify
python3 -B editor/replay_repairs.py --example --intent-study
python3 -B editor/replay_repairs.py --all --intent-study
python3 -B editor/replay_repairs.py --fresh
~~~

The first replay uses the four bundled settings. The second checks all 300 original controls against the local validation archive, including speech times, evidence, listener overlap and outcomes. Pass `--archive DIRECTORY` to locate its `paired.csv` and JSON logs. The archive is local and needs the referenced recording. The final run uses 300 separate seeds with the bundled example. Each command writes `replay.csv`, `summary.csv` and a full JSON log per trial in a new directory. Use `--out NEW_DIRECTORY` to choose it.

For a single trial use `interaction_compare --policy repair` with `--ivo-intent` and `--nico-intent`. Each takes `neutral`, `protect` or `press`. In version 6 logs, `anticipationControl` holds the matched result without giving back the floor. Each `repairs` entry records cue checks, scores, detection, action and timing. `floorReturned`, `speechResumed`, `gapArrival` and `resumeArrival` locate the interruption and its propagation. `spokenUnits` excludes the pause.

#### Inferring private priorities

Choose **Replay missed notice…** to open **Intent**. This panel shows the three observers' estimates after the exchange with the divider affecting both sight and sound. Turns 5–6 concern Ivo and turns 7–8 concern Nico. Change the incoming speaker's goal and compare the probabilities. Open **Agents** to check the assigned priority and the speaker's private detection history.

Each observer measures how long both speakers appeared active and who stopped first. The [model](IntentTraining.md) learned from simulated exchanges with equally likely goals. It reports **Uncertain** below 70% confidence or with fewer than 15 training examples for the observed behaviour. The estimates do not influence this meeting's decisions.

Each branch's `inferences` array records the cues, duration, support and probabilities. An `intentEstimate` event marks when that evidence became available. Eye-level snapshots include only the selected observer's estimates available by that tick. Missing or very brief overlaps produce no event.

Run `python3 -B editor/replay_repairs.py --intent-study` to check the four cases against the local archive. Add `--example` for the bundled settings. Read `observers.csv` for individual views and `confidence.csv` for [results by case](IntentTraining.md#four-missed-notices). Identical observations of one interruption count once.

#### Remembering other speakers

In **Give floor back**, use **Replay missed notice… → Remember this meeting**. Each seat keeps separate probabilities for the other incoming speakers. Only the combined divider branch counts. The **Intent** tab shows saved beliefs above the current single-meeting estimate. Choose an observer to see their last four estimates. **Prior only** means there was no usable new evidence. **Still talking** means the observer saw the first speaker finish before the incoming speaker stopped.

**Try next speech seed** previews a distinct performance. Adjust a priority or timing, then explicitly remember the result. Scrubbing, changing settings and replaying a seed never add evidence automatically. A speech seed counts at most once in a series, even if you change a goal. Use separate series for alternative versions of the same performance.

**Copy memory path** locates the saved JSON under `images/editor/interactions/memory/`. After restarting Studio, select the same recording and use **Open memory…**. **Start fresh memory** leaves previous files intact. Loading another recording detaches the current series. A file holds up to 1,024 meetings or 8 MiB. Reopening rebuilds probabilities from the logged observations and checks the stored results. The operator's comparison logs contain assigned priorities. Agent queries return only that observer's beliefs through the requested meeting.

The headless equivalent is `interaction_compare --policy repair --speech-seed 216000012 --memory series.json`. Run again with a different seed to extend the same file. Omit `--memory` for an independent trial. For the [paired tests and interpretation](IntentTraining.md#beliefs-across-meetings), run from the repository root with a fresh output directory.

~~~sh
cmake --build editor/build -j 2 --target interaction_compare check_intent_memory
out=$(mktemp -d)
python3 -B editor/replay_memory.py --out "$out/replays"
editor/build/check_intent_memory --log "$out/validation.jsonl"
~~~

### Place a snapshot

Open **Copper Court** and select `venus_proto` or one of its instances. Choose a small count and click **Bake instances** in Particle Lab or **Bake A** or **Bake B** in Crowd Lab. Each agent or particle becomes a static `vxInstance` of that prototype, uniformly scaled and translated so the lowest vertex follows the proxy's bottom. The new placements are selected together. Use **Undo** to remove the batch or **Save a Copy** to keep it. The labs use their own flat floor and test wall. They ignore the scene's sand and architecture. Baking keeps the original mesh orientation and prototype material. It omits the test wall, emitter, motion, simulation controls and any selected placement's local material override.

## Inspector

### Camera and surface focus

Choose **File → Open Sun Court** and press **C** to see the saved camera. With the viewport or scene list focused, press **P** or use **Camera → Pick Focus on Surface** in the sidebar. Click Venus, a step or the rippled sand. A hit updates only `focusDistance` in one undoable edit. A miss leaves the picker active. The selected object, camera pose and gain stay unchanged. You can also pick from an orbit view. Depth always refers to the saved camera. Use **Set Camera** first if you want to adopt the orbit view.

Studio identifies the placement with OpenGL, then tests its source geometry in double precision off the UI thread. It handles PLY meshes, linked instances, the actual height field, spheres, cylinders and visible plane patches. Cylinder bevels are approximated. Grid bounds cannot establish a surface. Thin, triplet, spherical and anamorphic lenses use axial depth. The legacy camera uses radial distance. The probe and split diopter have no focus picker. The viewport uses first-order framing. Judge depth of field, distortion and off-axis softness with **Render Preview**.

In [Gold in Sand](../scenes/brutalist/gold-focus.md), **Prescription scale** changes the dimensions of the built-in anamorphic glass. The sensor width and rear stop diameter stay independent. Studio computes both meridians of the saved lens. A change of focus can change the framing horizontally and vertically by different amounts.

The **Camera** tab follows the last active camera. Sun Court uses 1,000 mm per scene unit. Its iris starts at 3 mm with seven blades. Try a 5 mm stop with gain fixed to see the increased throughput. Zero blades make the opening circular. Use the numeric fields for exact values and **Node** for the lens file and advanced attributes.

### Materials and weathering

**Material** resolves a selected surface, a shader, or several placements sharing a shader. The link count includes active prototypes and inheriting instances. Editing the shader affects those links. Use **Make Local Copy** on eligible GGX placements to isolate changes. A single object's base RGB belongs to that object. Changing inherited RGB on an instance creates a placement override. Shader pigments remain shared. Swatches use the scene's linear RGB convention, with three values from 0 to 255 divided by 256 before lighting. A measured metal's reflected color comes from its conductor data.

Try **File → Open Sun Court — Formwork** for the panel joints, recessed ties, paired concrete maps and steel handrail. **File → Open Sun Court — Gold in Sand** adds weathering and two partly buried scans, [Juno](../scenes/garden/companion-credits.txt) and the [Colima dancing dogs](../scenes/garden/scan-credits.txt). Click a panel and try lowering **Albedo variation** or changing **Octaves** from 7 to 2. The shader sums rotated noise layers with twice the frequency and 0.65 times the weight per octave. Different pours use distinct seeds to vary stains across repeated geometry. Select one gold figure and make a local copy to change only its finish.

Both [Formwork](../scenes/brutalist/formwork.vx) and [Gold in Sand](../scenes/brutalist/relics.vx) retain the original camera, copper Venus, sand and HDR illumination. Run `python3 -B tools/brutalist_formwork.py` at the repository root to regenerate the two scenes and their small PLY assets. Use **Save a Copy** before editing either generated scene.

### Node fields

The scene list searches names and types, including inactive nodes. Text fields use scene syntax with quoted strings, space-separated numbers and bracketed 4 × 4 matrices. **＋ Attribute** accepts a line such as `roughnessVariation = 0.1`. The inspector checks value syntax and shape. Semantic constraints are still checked by vxR. Name and type are read-only. Removing or disabling a referenced node can leave unresolved references.

## Viewing and rendering

The **Solid** and **Wire** views draw triangle meshes, shared mesh instances, VXH1 height fields, spheres, cylinders and finite plane proxies. Grids appear as bounds. Volumes, voxel occupancy, engraving, individual lights, image textures and procedural material details remain editable through their nodes but are omitted from the viewport. Mesh preview supports ASCII triangles and quads, with limits of four million input vertices and four million triangles per PLY or four million samples per height field. Missing or unsupported mesh assets are counted in the status bar. Reload a scene to refresh externally modified assets.

The viewport uses approximate materials and a directional key that rotates with dome yaw. Spherical lenses use first-order framing. GPU preview buffers use floats. Document transforms and camera math use doubles. Editing one field preserves the other source text, including comments, inactive nodes, precision and line endings.

To see HDR illumination, bounce light and traced optics, build the main renderer at `build/vxR` using the [repository instructions](../README.md). The preview button runs a single-frame, single-settings scene at 640 × 360 (640 × 268 for a recognized Scope frame), 16 samples per pixel, seed 271828 and two workers. Each run writes a unique folder under `images/editor/` containing the scene snapshot, log, display PNG, float32 EXR and unfiltered float64 RGB NPY. **Reveal Files** opens that folder. Sun Court uses the local Kloofendal 8K EXR specified in its scene file. Sequence rendering stays in the main renderer.

### Render Setup

Choose **Render → Render Setup…** (⇧⌘R) or **Render setup…** in the Render workspace. The scene browser on the right lists categories found in the open document, including unsaved changes. Search within a category and double-click a row or press **Inspect Node**. The panel closes and Studio selects that node in the existing inspector. Inactive nodes are labeled. A category describes authored controls. It cannot tell you whether a given surface is in view or an estimator contributed light.

Try [Sun Court](../scenes/brutalist/court.vx). Look under **Camera & lenses** for the camera, **Dome & images** for daylight, **Texture maps** for the cement, **Sand & quartz** for the material and **Height fields** for the displaced floor. In [Garden](../scenes/garden_glass/quartz-triplet.vx), use **Glass engraving** to find the fracture clouds and their shader. Use **Render settings** for scene controls such as bounce depth. Field edits use the normal document undo and save commands.

On the left, choose the settings for **Render Still**. The settings override this render without rewriting the scene. The **Render Preview** shortcut uses a small frame matching the scene’s format. Frames matching the Scope aspect ratio use 640 × 268. Other sizes use the 16∶9 preview. A/B trials and sweeps still use 16∶9. Studio warns before a new still or comparison pin changes the authored aspect ratio. Changing the raster alone can stretch a fixed film gate. For a Scope scene, use a Scope still to preserve the framing. **Pin A** uses the selection in the main editor. **Sweep** opens the last sheet. Start a new sweep in the [A/B workspace](#roughness-sweeps).

| Control | Effect |
| --- | --- |
| Frame, samples, workers and seed | 16∶9 up to 3840 × 2160 or Scope up to 4096 × 1716, 1–4096 samples per pixel, 1–8 workers and a 32-bit unsigned seed. Two workers by default. |
| Adaptive sampling | Enables the renderer's adaptive pilot and uses the samples field as a cap. Enabling it raises a cap of 80 or less to 128. The starting tolerance is 0.085. |
| Path sampling RNG | Forces path-addressed streams. Leaving it off respects the scene clock. |
| Dome MIS | Samples the environment and the material. Heated air requires it. Turning it off disables glass splitting and caustic proposals. |
| Split glass paths and caustics | Splits eligible early glass branches. Choose off, sphere cone, or cone with manifold sampling. The manifold solver targets an HDR sun disk through eligible spheres. See [the optical assumptions](../README.md#sphere-manifold-sampling). |
| Denoising and light paths | Filter the PNG and EXR or leave them unfiltered. Optionally export seven RGB64 path layers and a reconstruction. The master always stays unfiltered. |
| Performance log | Adds a per-render `*.stats.json` with a renderer built with `VXR_PERF_STATS`. |

Each new preview folder includes `render.plist`. **Load Settings…** reuses those validated settings with the current scene. A paused job always uses its own settings and scene. Keep an eye on memory for 4K path separation. The nine RGB64 images alone occupy about 1.67 GiB on disk, before the checkpoint, guides and other formats. The panel estimates NPY storage only.

### RGB64 Inspector

After a still finishes, choose **Inspect RGB64**. The same button in the A/B workspace copies the current marks into a separate read-only view. **Render → Inspect RGB64…** (⌘U) also opens one or two existing vxR `.npy` masters. Use **Compare with…** for a B image in a different folder. Choose equal dimensions. Imported files have unverified settings and do not require a PNG, a trial or an open source scene.

1. Start with **Pair** or drag a **Wipe**. Scroll to zoom together, Option-drag to pan, hold Space to blink, and Shift-click for up to three patches. Marks in this window are temporary.
2. Use **Peak A** or **Peak B** to zoom to the brightest linear Y pixel in the selected layer. Reduce exposure to examine a bright reflection. The slider covers −24 through +12 EV in quarter stops. **Y**, **R**, **G** and **B** isolate a channel in grayscale. **Reset** returns to RGB at 0 EV.
3. Select a path in **Master** if available. Studio looks beside the two masters for matching diffuse, specular, transmission, engraving, subsurface, emission, volume and reconstructed NPY files. Only the active layer is needed. For the bunny, compare **Engraving** with **Transmission** at the same exposure. A black layer can be valid.

The inspector multiplies the stored linear values by `2^EV` before the renderer’s filmic curve and sRGB conversion. It rounds the display to eight bits like live preview. The exported PNG may include denoising and dithering. The inspector keeps all measurement data in binary64. Exposure and channel selection leave the cursor RGB, patch means, RMSE and signed linear ΔY unchanged. Full-frame RMSE describes the selected layer. In the signed view, blue means B is darker and amber means brighter. The scale saturates at ±0.05.

### Watch and stop a render

Rebuild both `build/vxR` and Studio when updating. **Render Preview** (⌘R) opens a live panel. In the A/B workspace, **Live render** follows the current stage. Once A finishes, **Inspect A** lets you zoom, pan and measure the baseline while rendering continues. Switch back to **Live render** to watch the next stage. The upper bar tracks one image and the lower bar tracks the whole experiment.

The renderer traces interleaved positions across the frame. The first view is coarse. Studio fills empty blocks from nearby samples for display. A 4K run uses a 960 × 540 thumbnail and averages finished pixels in linear light within each 4 × 4 block before display mapping. The preview refreshes about once a second. The final comparison uses the full-resolution PNGs and RGB64 masters.

**Mean** and **Peak** report the average and maximum scene-linear luminance Y of the completed full-resolution pixels, before denoising or display mapping. The weights are (0.2126, 0.7152, 0.0722). Adaptive sampling can finish a pixel below the cap. Unfinished pixels and display fill contribute nothing to the statistics. Use the values to judge exposure. A rare bright path can raise the peak late, and these numbers do not measure total emitted energy.

### Pause and resume

1. Click **Pause** in Render Preview or the A/B workspace. Wait for **Paused** and the **Resume** button. In A/B the message reads **Saved. Safe to quit and resume later.** You can now close Studio or restart the Mac.
2. With the window still open, click **Resume**. After reopening Studio, choose **Render → Paused A/B Trials**, select the scene and stage, then click **Resume**. For a standalone preview, select its entry in **Render → Resume Paused Preview** to resume immediately.
3. Keep the same checkout, renderer executable, assets and saved trial folder. Studio uses the frozen scene, including any unsaved edits it captured. Save your editable document separately if you want those edits back in the viewport.

You can also press **⌘Q → Pause and Quit** while Studio is rendering. Studio waits for the save, then checks for unsaved edits. **Keep Rendering** cancels the quit request.

**Stop Render** in the preview and **Stop** in A/B discard the active checkpoint. A stopped comparison stays **Incomplete** and starts from A if run again. Older stopped jobs and monitoring thumbnails alone have no resume point. **Trials** can also follow an active command-line comparison and send Pause or Stop to its owner. Closing an attached viewer leaves the job running.

The renderer releases its workers after pausing. It resumes from complete groups of pixels, including the binary64 film and any denoising guides. The last thumbnail may lag the saved pixel count. A group interrupted mid-write can be retraced. If you pause during export, filtering and export can run again.

A/B validates the saved recipe, snapshot files, renderer, recognized assets, checkpoint and completed outputs before continuing. It skips verified stages, keeps the original sampling and resolution, and adds the resumed process time to the stage total. Time spent paused is excluded. Allow about 754 MB of temporary checkpoint space for one active or paused Copper Court 4K stage, in addition to its outputs. Other scenes can differ. Studio retires the checkpoint after a successful stage.

For a standalone seeded still, combine `--live-view /path/to/new.vxlive` with `--checkpoint /path/to/frame.vxcheck`. Repeat the command with the same checkpoint and a fresh live-view path. A live-view checkpoint uses an interleaved layout. Keep live view enabled for every attempt. The separate monitoring file holds an 8-bit display thumbnail and binary64 luminance statistics.

### Automatic recovery

**Reopen Studio after a crash or restart.** Studio first checks for a running [Render Wrangler queue](#render-wrangler). Otherwise it looks for the most recent interrupted preview or standalone A/B trial from this checkout and continues it automatically. The A/B viewer shows **AUTO RESUME**. You can open Studio with a different scene. The recovered render uses its saved snapshot. Recovery does not launch Studio at login or restore unsaved edits to your document.

Studio respects **Pause** and **Stop**. Command-line trials require an explicit `--resume-ab`. To return to an older recoverable job, use **Render → Paused A/B Trials** or **Render → Resume Paused Preview**. A renderer failure while Studio remains open needs manual review. Check the render log before retrying.

Each job records its stage before launching vxR. A surviving renderer holds the same lock through exit, so even an immediate relaunch must wait before writing. Studio verifies completed stages, keeps their timings and restores the current image from the binary64 journal. Interrupted process time is estimated from the last log or checkpoint write. The monitor thumbnail is only a display aid. A crash during export may require repeating that export.

Live journals request a storage flush on the first append after two seconds or 8 MiB of new data, whichever comes first, and at completion. On macOS this uses `F_FULLFSYNC` with an `fsync` fallback on unsupported filesystems. After a power interruption, recent work may need retracing. A partial final record is discarded after earlier records pass validation. A damaged complete record or mismatched input blocks reuse. Keep the original renderer, assets and job directory. Actual power-loss durability depends on the filesystem and storage device.

## A/B workspace

### Try Copper Court

1. Build the renderer and Studio, then choose **File → Open Copper Court**. The [example](examples/Copper-Court.vx) uses the local Kloofendal sky, Garden 44i lens, Venus mesh and Sun Court assets.
2. Click **Linked pair** in Saved Groups, then **A/B · Pin A** (⌘B). Studio freezes the current scene, including unsaved edits. You can also select one geometry or several active objects sharing a GGX shader.
3. Leave **Local copy** selected. The two placements get their own copper shader in B. **Shared shader** shows all four affected nodes, including the original Venus and the invisible mesh prototype. Check the list before running.
4. Set B to **0.48** and write a prediction in the bottom left. A stays at **0.33**. Choose **Preview** (640 × 360) or **4K UHD** (3840 × 2160) and click **Run A/B**. Both sides use the full scene and its stored camera, even if Solo is on in OpenGL.
5. Once A appears, Shift-click the center statue's highlight, the original's cheek on the right and the sand. Shift-click an existing marker to remove it. Use **Clear marks** to start over.
6. Choose **Pair** to see both images together. The labels follow their images when you hold Space to swap sides. They show the rendered roughness even while you edit a new draft. Click the first patch reading to center the same highlight on both sides. **Signed Δ** shows linear luminance change from A to B. Blue means darker, gold means brighter and gray means zero. The color scale saturates at ±0.05. Hover to read the unclamped linear RGB values.
7. **Keep A** closes the trial without editing the scene. **Apply B** transfers the tested material edit to the matching open scene. Undo reverses it in one step. Use **Save** separately to write the scene. Changing the proposed roughness, scope or resolution disables Apply until the settings match the tested result again.

### Compare at 4K

Open a saved preview, select **4K UHD** and click **Run A/B**. Studio renders all stages at native resolution in a fresh folder. The preview remains available in **Trials**. The pin, assets, lens, seed, sample count and worker limit stay fixed. Four 4K RGB64 masters alone take about 796 MB, plus EXRs, PNGs and logs.

The resizable workspace shares the same camera crop across **Pair**, **Wipe**, **A**, **B** and **Signed Δ**. You can inspect A while the remaining images render. When B arrives, the viewer keeps your zoom and position.

| On the canvas | Action |
| --- | --- |
| Scroll or pinch | Zoom around the pointer in either pane |
| Drag in Pair, A, B or Signed Δ | Pan both images together |
| Drag in Wipe | Move the divider. Option-drag pans instead. |
| + or − | Double or halve the scale, up to 1600% |
| 0 or **Fit** | Fit the frame within the available space |
| 1 or **1:1** | Inspect one source pixel per AppKit point |
| Hold Space | Blink to the other image or swap the paired views temporarily |
| Shift-click | Mark or remove a measurement patch on both images |
| Click a patch reading | Jump to its position at 100% or the current magnification if higher |

A 9 × 9 preview patch becomes 54 × 54 at 4K. The marker at (276, 148) maps to (1659, 891) and covers columns 1632–1685 and rows 864–917 inclusive. Each axis spans exactly the original nine preview pixels at six times the resolution. A new sampling grid can still change the measured mean.

### Render Wrangler

1. In **A/B**, choose **4K UHD**, set the scope and roughness, then click **Add to Queue**. Wait for the queued number. Each click saves a separate copy of the scene, targets, settings, prediction and marks. Later edits leave those copies unchanged.
2. Change B and add another comparison. For example, try Copper Court's linked pair at **0.48** with **Local copy**, then **0.21** with **Shared shader**. These experiments change different objects. Keep scope fixed for a roughness-only study.
3. Open **Wrangler…** from either window or press **⌘J**. Check the order and click **Start Queue**. Studio runs one comparison at a time using two workers. The upper bar gives each comparison equal weight and the lower bar follows the active image. Closing Wrangler leaves the queue running in Studio.
4. Select a saved row and click **Review A/B** to compare at full resolution, even while a later job renders.

**Keep working while the queue renders**

- Choose **A/B workspace…** to return to your draft, or select geometry in the editor and press **⌘B** to pin a different scene or selection. **Add to Queue** saves the new comparison at the end. You can mix previews and 4K jobs. The overall progress bar adjusts to the longer list while the current image keeps rendering.
- To reuse any row, including a running one, select it and click **New variant…**. This opens a fresh draft with the original scene, selection, scope, resolution, roughness, prediction and marks. Change B and click **Add to Queue**. The original job keeps its place, settings and output folder. Studio still verifies the pinned renderer and assets when you add the copy.
- Drag a waiting row to the insertion line, use **Move up** or **Move down** (⌥↑ or ⌥↓), or click **Run next**. The **UP NEXT** comparison starts after all stages of the current comparison finish. The monitor stays on the current render as you select and move waiting rows. The new order is saved immediately and survives recovery.
- Finished rows and the current running, paused or failed comparison stay in place. Before starting a fresh queue you can move any waiting row, including the first one.

**Pause Queue** saves the current stage and holds the remaining jobs. Pause or finish before using **Clear finished**, **Remove** or a standalone render. Both list actions keep saved files on disk. **Pause and Quit** leaves the whole queue paused on reopening. Press **Resume Queue** to continue. **Stop…** discards the active stage's checkpoint and holds subsequent jobs. Remove the stopped row to continue.

**After a crash**, reopen Studio. Wrangler waits for the previous writer to exit, verifies completed comparisons, resumes the interrupted stage and continues through the waiting rows. A failed validation or render holds the queue for review. Restore the original inputs or outputs and use **Retry Queue**, or remove the affected entry. A queue that you haven't started waits for **Start Queue**.

Keep `images/editor/wrangler.json` and the corresponding folders under `images/editor/ab/` together. The list belongs to this checkout and uses the same serial scheduler as the [command-line queue](../README.md#render-queue). Studio uses its own A/B recipes and checkpoints. Command-line `.queue` files remain separate. The space estimate counts all RGB64 masters for unfinished comparisons. Budget extra space for EXRs, PNGs and the active pixel checkpoint. The two 4K examples above need about 1.39 GB for the masters alone.

### Roughness sweeps

1. Open [GGX conductors](../scenes/ggx_conductors.vx), select `ball8` (the right-hand copper sphere), press **⌘B** and choose **Shared shader** and **4K UHD**. Check the affected objects. The baseline roughness is 0.238.
2. Choose **Sweep…**, set **From** to 0.1, **To** to 0.7 and **Values** to 7. **Add Sweep** queues the seven equally spaced values including both endpoints. The supported range is 0 to 1 with 2–15 values in increasing order. Use **Start Queue** if Wrangler is idle.
3. In Wrangler select any sweep row and click **Contact sheet**. **Render → Sweep Contact Sheet** (⇧⌘J) opens the latest sweep. The menu lists archived sweeps. Each finished tile appears after its pin, controls, output hashes and linear files pass verification. Reordering pending jobs preserves the sheet order. Removing an unfinished row leaves a gap.
4. Scroll over a tile to zoom the set around the pointer. Drag to pan. Click to pin a pixel across all tiles. **Patch** averages a 54 × 54 region at 4K or 9 × 9 in preview, clipped at the edges. **1:1** centers on the probe at one image pixel per view point. **Fit** restores the full composition. Double-click a B tile to review the original pair.
5. Once every variant verifies, **Save sheet** exports the current crop as a 3840 × 2160 display PNG and writes full-precision linear measurements to `measurements.csv`. **Show files** reveals the export in `images/editor/sweeps/<sweep ID>/<export ID>/`. Row IDs locate the raw `A.npy` and `B.npy` in `images/editor/ab/<trial ID>/`. Keep the sweep manifest, queue and trial folders together.

The outlined region uses top-left pixel coordinates. **ΔY** compares local linear luminance against A. **RMSE** measures full-frame RGB64 difference from A, independent of zoom. The sheet uses display PNGs for viewing and the raw NPY files for measurements. The 4K sheet size describes the whole export. The individual 4K frames remain in their trial folders.

### What runs and what is saved

Studio runs one vxR process at a time with two workers, BVH acceleration, 16 samples per pixel and seed 271828. A fresh comparison renders A twice. Local mode also renders a copied shader at A's original roughness. Both controls must match A's raw RGB64 pixels bit for bit before B renders. Shared mode skips the copy control. Times include startup, loading and export.

Sweeps can reuse matching controls from a saved queue comparison. Studio checks the pin, source, selection, scope, renderer, assets and settings, copies the controls into the new trial and verifies the copies before B. Reused legs have zero process seconds and `results.json` records `controlsFrom`. Older pins without traversal overrides are treated as using defaults.

Each run has its own folder under `images/editor/ab/`. **Files** reveals the recipe. **Render → Reopen Last A/B Trial** (⇧⌘B) recalls the last completed comparison you viewed. **Trials** lists recent runs, including command-line renders. Select a running trial to follow its progress. Closing an attached viewer leaves the external process running. Choose **Open Trial…** to browse for another `trial.json`. Opening a trial leaves the current scene in place. To apply a result, open the same source with the same edits as the pin. Asset files stay at their original locations.

| File | Contents |
| --- | --- |
| `trial.json`, `pinned.vx` | Original scene path, exact pinned text, selected names, prediction, roughness, scope, preview options and SHA-256 fingerprints of the pin, renderer and recognized assets |
| `A.vx`, `Binding.vx` (local only), `B.vx` | Renderable snapshots with relative asset paths adjusted for the trial folder. Repeat reuses A. |
| Per-render PNG, EXR, NPY and log | Display preview, float32 export, unfiltered binary64 master and renderer log |
| `*.vxlive`, `runner.lock`, optional `stop.request` | Latest monitoring snapshot for each stage, runner activity lock and any cancellation request |
| `*.vxcheck`, `paused.json`, optional `pause.request` | Full-precision progress, running or paused state, completed file fingerprints and any pending pause request |
| `results.json` | Completed output fingerprints and elapsed process times |
| `marks.json` | Zero-based coordinates from the top left, dimensions, patch size, means clipped at frame edges, signed changes, full-image linear RGB RMSE and largest absolute channel change |

Patch luminance uses weights (0.2126, 0.7152, 0.0722). Pixel and patch measurements use the NPY files. A nonzero RMSE between two materials measures the size of the change. Deciding which material looks more convincing still requires looking at the images.

### Replay a trial

To **continue a paused trial in its original folder**, use Studio or the following command. The saved trial already specifies the resolution.

~~~sh
editor/build/vxRStudio.app/Contents/MacOS/vxRStudio --resume-ab /path/to/trial.json
~~~

To **repeat the experiment from A in a new folder**, run this from the repository root using the path revealed by **Files**.

~~~sh
editor/build/vxRStudio.app/Contents/MacOS/vxRStudio --replay-ab /path/to/trial.json
~~~

Replay checks the pinned scenes, renderer, render settings and recognized assets. It writes to a fresh folder. For a completed trial it also validates the saved outputs and checks the new A and B NPY files byte for byte against the originals. A stopped trial restarts from A. Pin a new trial after changing the renderer or assets.

Append `--4k` to promote a preview. The new controls run at 4K. Cross-resolution frame equality is skipped. Replaying a saved 4K trial uses its original 4K settings and restores the byte checks.

The first workspace varies base roughness. See the [Studio testing roadmap](../ROADMAP.md#vxr-studio-and-ab-testing) for additional parameters, sampling studies and optical tests.

## Tests

~~~sh
ctest --test-dir editor/build --output-on-failure
python3 -B tools/test_live_view.py build/vxR
python3 -B tools/test_live_checkpoint.py build/vxR
find scenes -name '*.vx' -print0 | xargs -0 editor/build/test_document
editor/build/vxRStudio.app/Contents/MacOS/vxRStudio scenes/brutalist/court.vx --smoke editor/build/check.png
~~~

The `wrangler` test checks serial dispatch and extending a run. The macOS `abqueue` test uses a disposable renderer and exits during a middle job and again while rechecking a completed job. It verifies live additions, independent variants, stale moves, dispatch order after a crash, pause, stop, ownership, changed files and recovery after publication. It also holds a new pin open until the final result reaches disk, both with and without a pause. The optional smoke test needs a desktop session and a fresh PNG and VX destination. It opens the scene, writes a translated test copy beside the requested PNG, checks that undo restores the input bytes, captures the OpenGL viewport and exits. The original scene is left alone.
