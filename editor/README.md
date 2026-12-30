# vxR Studio

A macOS OpenGL editor for existing vxR ASCII scenes. The app has its own CMake project and links AppKit, OpenGL and QuartzCore. The renderer has no editor dependency. **Render Preview** runs an already built copy of vxR as a separate process.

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

## First edit

1. Choose **Save a Copy** to open a working copy. The editor rewrites relative mesh, height, density, image, lens and texture references when changing folders. Assets stay in place.
2. Click Venus in the viewport. Change her shader using the menu in the inspector or click **Edit Shader** to change the material shared by objects that reference it.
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
| ⌘I | Reference an ASCII PLY mesh at the camera focus point in its original units |
| ⌘D | Duplicate with a unique name at the same position. Move the copy to separate it. |
| ⇧⌘D | Create a linked mesh instance and switch to Move |
| ⌘Z / ⇧⌘Z | Undo / redo a scene edit |
| ⌘O / ⌘S / ⇧⌘S | Open / save / save a copy |
| ⌘R | Start or stop a preview |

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

**Save** stores transforms, prototype references and named groups in the regular `.vx` file. **Save a Copy** rebases relative asset paths and keeps the selection. After reopening a scene, click a saved group to recall it or use **Select Instances** for all current placements of a prototype.

## Inspector

The scene list searches names and types, including inactive nodes. Text fields use scene syntax with quoted strings, space-separated numbers and bracketed 4 × 4 matrices. **＋ Attribute** accepts a line such as `roughnessVariation = 0.1`. The inspector checks value syntax and shape. Semantic constraints are still checked by vxR. Name and type are read-only. Removing or disabling a referenced node can leave unresolved references.

## Viewing and rendering

The **Solid** and **Wire** views draw triangle meshes, shared mesh instances, VXH1 height fields, spheres, cylinders and finite plane proxies. Grids appear as bounds. Volumes, voxel occupancy, engraving, individual lights, image textures and procedural material details remain editable through their nodes but are omitted from the viewport. Mesh preview supports ASCII triangles and quads, with limits of four million input vertices and four million triangles per PLY or four million samples per height field. Missing or unsupported mesh assets are counted in the status bar. Reload a scene to refresh externally modified assets.

The viewport uses approximate materials and a directional key that rotates with dome yaw. Spherical lenses use first-order framing. GPU preview buffers use floats. Document transforms and camera math use doubles. Editing one field preserves the other source text, including comments, inactive nodes, precision and line endings.

To see HDR illumination, bounce light and traced optics, build the main renderer at `build/vxR` using the [repository instructions](../README.md). The preview button runs a single-frame, single-settings scene at 640 × 360, 16 samples per pixel, seed 271828 and two workers. Each run writes a unique folder under `images/editor/` containing the scene snapshot, log, display PNG, float32 EXR and unfiltered float64 RGB NPY. **Reveal Files** opens that folder. Sun Court uses the local Kloofendal 8K EXR specified in its scene file. Sequence rendering stays in the main renderer.

### Watch and stop a render

Rebuild both `build/vxR` and Studio when updating. **Render Preview** (⌘R) opens a live panel. In the A/B workspace, **Live render** follows the current stage. Once A finishes, **Inspect A** lets you zoom, pan and measure the baseline while rendering continues. Switch back to **Live render** to watch the next stage. The upper bar tracks one image and the lower bar tracks the whole experiment.

The renderer traces interleaved positions across the frame. The first view is coarse. Studio fills empty blocks from nearby samples for display. A 4K run uses a 960 × 540 thumbnail and averages finished pixels in linear light within each 4 × 4 block before display mapping. The preview refreshes about once a second. The final comparison uses the full-resolution PNGs and RGB64 masters.

**Mean** and **Peak** report the average and maximum scene-linear luminance Y of the completed full-resolution pixels, before denoising or display mapping. The weights are (0.2126, 0.7152, 0.0722). Each finished pixel has its full sample budget. Unfinished pixels and display fill contribute nothing to the statistics. Use the values to judge exposure. A rare bright path can raise the peak late, and these numbers do not measure total emitted energy.

### Pause and resume

1. Click **Pause** in Render Preview or the A/B workspace. Wait for **Paused** and the **Resume** button. In A/B the message reads **Saved. Safe to quit and resume later.** You can now close Studio or restart the Mac.
2. With the window still open, click **Resume**. After reopening Studio, choose **File → Paused A/B Trials**, select the scene and stage, then click **Resume**. For a standalone preview, select its entry in **File → Resume Paused Preview** to resume immediately.
3. Keep the same checkout, renderer executable, assets and saved trial folder. Studio uses the frozen scene, including any unsaved edits it captured. Save your editable document separately if you want those edits back in the viewport.

You can also press **⌘Q → Pause and Quit** while Studio is rendering. Studio waits for the save, then checks for unsaved edits. **Keep Rendering** cancels the quit request.

**Stop Render** in the preview and **Stop** in A/B discard the active checkpoint. A stopped comparison stays **Incomplete** and starts from A if run again. Older stopped jobs and monitoring thumbnails alone have no resume point. **Trials** can also follow an active command-line comparison and send Pause or Stop to its owner. Closing an attached viewer leaves the job running.

The renderer releases its workers after pausing. It resumes from complete groups of pixels, including the binary64 film and any denoising guides. The last thumbnail may lag the saved pixel count. A group interrupted mid-write can be retraced. If you pause during export, filtering and export can run again.

A/B validates the saved recipe, snapshot files, renderer, recognized assets, checkpoint and completed outputs before continuing. It skips verified stages, keeps the original sampling and resolution, and adds the resumed process time to the stage total. Time spent paused is excluded. Allow about 754 MB of temporary checkpoint space for one active or paused Copper Court 4K stage, in addition to its outputs. Other scenes can differ. Studio retires the checkpoint after a successful stage.

For a standalone seeded still, combine `--live-view /path/to/new.vxlive` with `--checkpoint /path/to/frame.vxcheck`. Repeat the command with the same checkpoint and a fresh live-view path. A live-view checkpoint uses an interleaved layout. Keep live view enabled for every attempt. The separate monitoring file holds an 8-bit display thumbnail and binary64 luminance statistics.

### Automatic recovery

**Reopen Studio after a crash or restart.** Studio first checks for a running [Render Wrangler queue](#render-wrangler). Otherwise it looks for the most recent interrupted preview or standalone A/B trial from this checkout and continues it automatically. The A/B viewer shows **AUTO RESUME**. You can open Studio with a different scene. The recovered render uses its saved snapshot. Recovery does not launch Studio at login or restore unsaved edits to your document.

Studio respects **Pause** and **Stop**. Command-line trials require an explicit `--resume-ab`. To return to an older recoverable job, use **File → Paused A/B Trials** or **File → Resume Paused Preview**. A renderer failure while Studio remains open needs manual review. Check the render log before retrying.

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

### What runs and what is saved

Studio runs one vxR process at a time with two workers, BVH acceleration, 16 samples per pixel and seed 271828. First it renders A twice. Local mode also renders a copied shader at A's original roughness. Both controls must match A's raw RGB64 pixels bit for bit before B renders. Shared mode skips the copy control. Times include startup, loading and export.

Each run has its own folder under `images/editor/ab/`. **Files** reveals the recipe. **File → Reopen Last A/B Trial** (⇧⌘B) recalls the last completed comparison you viewed. **Trials** lists recent runs, including command-line renders. Select a running trial to follow its progress. Closing an attached viewer leaves the external process running. Choose **Open Trial…** to browse for another `trial.json`. Opening a trial leaves the current scene in place. To apply a result, open the same source with the same edits as the pin. Asset files stay at their original locations.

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
