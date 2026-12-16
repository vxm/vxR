# vxM integration with Blender

**Status** — Initial Blender extension exists on the Blender branch. It renders an existing single-frame vxR scene with F12, supports a limited Blender camera, imports supported scene geometry as viewport references and exposes scene attributes through a general editor. Blender-authored geometry is not yet sent to vxR. Persistent scene reuse and the remaining milestones are planned.

The objective is to make Blender a useful interface for vxR, with access to vxR's existing features. Exact compatibility with every Blender object, shader graph or rendering feature is not a requirement.

Use **vxM** for the Blender engine label and keep **vxR** as the C++ executable and standalone renderer. Start on macOS with the locally installed Blender 5.4 Alpha. Record the exact Blender build in test results and verify a stable release before distributing the extension.

## First user workflow

1. Install the separate Blender extension and choose the vxR executable in Render Properties. The current build supplies a local default when available. Add a compatibility check.
2. Select **vxM** in Render Properties and choose a local `.vx` file. Resolve mesh and HDR paths relative to that file. Report missing assets before allocating a grid.
3. Render with the scene camera to establish a reference. Switch to **Active Blender Camera** to control framing, focus and animation. Show the active camera source in the panel.
4. Press F12. Show scene loading, grid construction, sampling and export separately. Escape cancels the current request.
5. Inspect the scene-linear Combined pass in Render Result and use it in the compositor. Save the raw RGB64 master independently when requested.
6. Choose whether to render the selected vxR scene geometry, Blender geometry, or both. Render Blender objects with their evaluated modifiers and transforms.
7. For animation, keyframe the camera and render the Blender timeline. A camera-only change keeps the grid resident once the persistent worker is implemented.

The first release targets existing scenes, one perspective camera and one view layer. Native mesh authoring, arbitrary shader graphs, interactive viewport rendering and advanced passes have separate milestones.

## Architecture

```text
Blender evaluated scene and timeline
    Python extension using bpy.types.RenderEngine
        control messages and shared-memory mesh buffers
            persistent, independent vxR child process
                C++ scene, grid, acceleration structures and render workers
        linear EXR result and optional raw RGB64 master
    Render Result and compositor
```

Blender owns the timeline, camera selection, UI and display transform. Its documented extension interface uses Python. The integration can use C++ for transfer and rendering, without requiring Blender headers in the standalone renderer. vxR currently builds an executable and does not expose a stable packaged C++ SDK. A reusable renderer interface is a later engineering task, rather than a prerequisite for the initial file-based bridge. vxR owns scene construction, sampling, light transport and accumulation. Keep the renderer executable independently usable. Keep Blender API calls on Blender-managed execution paths. The Python extension must never copy the dense voxel array.

| Proposed location | Responsibility |
| --- | --- |
| `blender/vxm/` | Extension manifest, registration, preferences, engine callbacks and panels |
| `blender/vxm/camera.py` | Convert the evaluated camera and film gate to a versioned camera description |
| `blender/vxm/session.py` | Start and stop the child process, track jobs, transfer results and handle cancellation |
| C++ render session extracted from [main.cpp](../source/main.cpp) | Share scene loading, camera overrides and frame execution between CLI and Blender |
| `blender/tests/` | Headless Blender scripts, small fixtures and standalone comparison tests |

## Scope and feature inventory

The target is an interface for the features vxR implements. Maintain a feature matrix with the renderer version, UI location, defaults, supported values and tests. Update it as renderer options change. Full compatibility with every Blender feature is outside this plan.

| Area | Controls and behavior to cover |
| --- | --- |
| Renderer | Executable discovery and override, resolution, samples, seed, workers, ray depth, GI multiplier, denoising, MIS, acceleration, progress, cancellation and errors. |
| Camera | Scene or Blender camera, transforms, focal length, sensor fit, aperture, focus, lens size, film shift, pixel aspect and pixel radius. Support animation and a dolly holding its focal subject. |
| Geometry | Analytic spheres, cylinders and planes, PLY meshes, smooth normals and bevels. Read evaluated Blender triangles and instances from memory. Choose scene geometry, Blender geometry or both. |
| Grids | Named grids, size, resolution, palette, studs, bevels, fills, cave bounds, floor, mouth, skylight, noise and voxelization. Support multiple densities and a single dense grid. Show memory estimates. |
| Fractals | Target grid, center, axis, roll, width, depth, iterations, bands, orbit relief, trap radius, terraces and depth-layer palettes. |
| Materials | Legacy parameters and GGX roughness, metallic and IOR. Include copper, bronze and gold profiles, procedural roughness, albedo and bump, and curvature variation. Document Blender material mappings. |
| Lighting | Existing light types, environment dome, HDR image, intensity, yaw, clamp, gain and gamma. Preserve natural HDR lighting and sun sampling. |
| Output | Render Result, compositor, linear EXR sequences and optional binary64 NPY master. Include naming, frame range, 60 fps playback, resume and denoising choices. |
| Scene editing | Browse, create, edit and remove supported nodes and attributes. Retain the general attribute editor. Show whether values come from the scene, Blender or overrides. |

The editor currently displays existing attributes and permits attributes to be added by name. Typed controls, node creation and complete feature coverage remain work items. The scene importer creates Blender references and does not send edits to vxR.

## Packaging and C++ interface

Keep the extension under `blender/` and keep standalone vxR buildable and testable without Blender, its headers or Python. The extension may use Blender's Python API for evaluated scene access and interface callbacks. Introduce a separate C++ bridge where profiling or a reusable interface justifies it. Document version compatibility and ownership before treating an interface as a supported SDK.

The first bridge invokes the vxR executable and reloads the scene per frame. The intended production path uses a persistent renderer process with a versioned control protocol and shared-memory mesh transfer. An in-process native library is an alternative to evaluate later, with explicit ABI, lifetime and crash-isolation tradeoffs.

## Working with animation and composition

Let Blender drive frame numbers and camera animation, including keyframed transforms and focus. Each frame request must contain its absolute evaluated state so out-of-order renders and resumes are reproducible. Reuse scene data and grids across camera-only changes. Rebuild affected data when geometry or material dependencies change. Show estimates for build time, frame time, memory and disk use for long jobs.

Write numbered scene-linear EXRs for composition. Define the relationship between Blender frame numbers, filenames and playback frame rate, including 180 frames at 60 fps. Keep the binary64 master separately when enabled. Explain the float32 EXR and Blender transfer boundary and possible flicker from independently denoised frames. Validate completed frames and resume only when their manifest matches the active scene and render settings.

## Delivery milestones

### 1. Prove the F12 path

**Current status** — The extension registers an engine, renders through the CLI and transfers an EXR into Render Result. Headless smoke tests exist. Full comparison, cancellation and failure coverage remain.

- Register a Python render engine and expose executable, scene, sample count, thread count, seed and denoising settings. Respect Blender's effective resolution after percentage scaling.
- Start with the existing CLI in a unique job directory. Pass arguments as an array. Use an absolute output path and read the linear EXR sidecar. The current still-image CLI expects a display filename. Direct EXR-only output currently belongs to dolly mode.
- Add a single-frame request that suppresses scene clock motion and legacy voxel simulation. Until it exists, reject multi-frame inputs in the still adapter.
- Load the result between `begin_result` and `end_result`. Check dimensions, orientation, alpha and finite values. Forward progress and cancellation through `update_progress` and `test_break`. Drain child output while rendering.
- Preserve the previous successful image on failure. Include the failing path, exit status and diagnostic log in the error report.

**Exit test** — Render a small asymmetric scene with a bundled light map at 320 × 180. Compare the unfiltered result with a seeded CLI render. Exercise a missing executable, missing HDR, cancellation and a successful retry. Verify a compositor output file in headless Blender.

### 2. Match the Blender camera

**Current status** — An active perspective camera can be used with zero lens shift and depth of field disabled. A smoke render exists. Projection and landmark comparisons remain.

- Read the evaluated camera at the requested frame, including constraints and parenting. Pass its pose and projection as an override without editing the source scene.
- Define an explicit basis conversion for Blender's Z-up world and local −Z viewing axis. Account for vxR's Y-up world, row-major transform, translation in the last row and historical camera yaw. See [camera conventions](../ROADMAP.md#scene-and-camera-transforms) and [Camera.cpp](../source/Camera.cpp).
- Derive film bounds from the evaluated projection. Include sensor fit, lens shift, aspect ratio and pixel aspect. Convert focus distance and aperture using a documented scene scale. Begin with a pinhole reference, then enable depth of field.
- Derive each pose from the timeline independently. Ignore `vxClock` dolly offsets when Blender drives the camera. Reject unsupported projection types with a clear message.

**Exit test** — Check center and corner rays, roll, portrait framing, shifted lenses and a tracked dolly. Project labeled landmarks within half a pixel of the Blender reference. Render frames out of order and verify the same seeded results as sequential rendering.

### 3. Reuse the scene across frames

The [reef dolly](../scenes/reef_dolly.vx) already reuses one scene within a CLI invocation. A separate F12 invocation per frame would lose that benefit. Extract the existing loop into a reusable C++ session before attempting the full 4K animation.

- Launch one local worker per active session. Start with versioned, newline-delimited JSON over stdin and stdout. Reserve stderr for diagnostics and files for large payloads.
- Exchange a protocol version and capabilities first. Support load, set camera, render, cancel and shutdown. Identify every response by request ID and scene revision. Discard stale results.
- Keep the control channel responsive during rendering. Check cancellation between work units, join workers before mutating scene state and release the session when the extension unloads or the file closes.
- Publish completed EXRs by atomic rename. Store a manifest with scene and asset fingerprints, renderer version, frame, camera, resolution, seed and sampling settings. Resume only matching, readable outputs. Preserve earlier frames if the worker exits.
- Report memory estimates before loading large grids. A 2048³ grid requires 8 GiB for cells alone. Avoid a second full allocation during scene replacement.

| Change | Work required |
| --- | --- |
| Camera, focus, samples or seed | Reset film and sampling state. Keep geometry and lighting caches. |
| Film dimensions | Replace image buffers and update camera projection. |
| HDR yaw | Rotate evaluation and sampling consistently. Reuse map-space distribution. |
| HDR image, intensity or clamp | Refresh dependent sky and sun data. |
| Shading-only parameters | Refresh material state and reset accumulation. |
| Voxel input, grid resolution or carving | Rebuild the affected grid and occupancy. Refresh bounds and acceleration as needed. |
| Unknown dependency | Reload the scene and record why. |

**Exit test** — Render ten camera poses with exactly one scene build. Repeat a pose after cancellation and worker restart. Compare against a fresh process, monitor peak memory and check that resident memory stabilizes. Test a changed HDR and a changed mesh for stale caches.

### 4. Read Blender geometry from memory

The importer currently creates editable Blender references from selected vxR PLY meshes, spheres and cylinders. Editing those objects does not change the rendered vxR scene. Grid interiors, carved volumes, fractal voxels, lights and full materials are not imported. Keep that distinction visible in the UI until geometry synchronization is available.

Expose a **Geometry source** choice for vxR scene objects, Blender objects or both. Apply it consistently to viewport and final rendering, and show which objects will be included. Select Blender objects explicitly or use a named collection. Respect visibility, evaluated modifiers, instances and frame changes. Preserve the chosen vxR scene for its camera, lights, shaders, grids and fractals as configured.

Use Blender's dependency graph to obtain evaluated meshes. Calculate loop triangles and copy coordinates, triangle indices, normals and material assignments into contiguous arrays using Blender's bulk-access facilities. Release evaluated temporary meshes after copying. Give every mesh and instance a stable session identity, transform and revision. Handle empty meshes, non-triangular polygons, modifier failures, non-finite coordinates and invalid indices.

Transfer arrays to the separate persistent vxR process using shared memory. Keep control messages on the versioned session protocol. Define element type, byte order, dimensions, strides, offsets, coordinate system and ownership in a versioned descriptor. Include limits and validate every range and index before use. Establish who creates, closes and unlinks each segment, and clean up after cancellation, errors, worker termination or Blender exit. Synchronize access so buffers remain valid until vxR acknowledges consumption. Shared memory eliminates intermediate PLY files and can avoid some copies, but evaluated Blender data still needs an explicit transfer. Measure copies and peak memory rather than assuming zero-copy behavior.

Convert Blender's Z-up coordinates to vxR's Y-up convention exactly once. Preserve object-space geometry and transforms where supported. If geometry is baked, do not apply transforms again. Use inverse-transpose normal transforms, correct winding for negative determinants and define behavior for singular transforms. Test instances and different modifier stacks. Offer triangle meshes and voxelization into an explicitly selected grid, with palette, bevel and other applicable vxR controls. Preserve fill, carving, triangle and fractal ordering.

Blender's mesh arrays may have lower precision than vxR's binary64 computations. Record the transferred source format and promote positions and transforms to binary64 before vxR geometry and lighting calculations. Promotion does not restore precision already absent from Blender data. Indices must accommodate large meshes without truncation. Keep fast math disabled, preserve deterministic seeded sampling and verify correct multithreaded operation.

**Exit tests** — Compare an asymmetric Blender mesh with a standalone vxR reference, including bounds, triangle counts and a rendered image. Test translation, rotation, nonuniform and negative scale, smooth normals, an evaluated modifier and repeated instances. Change a vertex and verify the next render changes. Change only the camera and verify that the mesh, grid and acceleration remain resident. Exercise cancellation, invalid shared-memory descriptors, worker death and repeated reloads without leaked segments. Compare one-worker and multi-worker RGB64 results with fixed seeds. Render a voxelized mesh in a mixed-density HDR-lit scene.

### 5. Expose vxR controls and shading

The current panel exposes render settings and a general editor for existing scene-node attributes. It can add an attribute by name. These edits apply to a temporary scene, and the original file stays unchanged. It does not yet offer typed controls for every feature or create new scene nodes.

Add organized, discoverable controls for the renderer's supported camera, grid, carving, fractal, material, light, HDR, image and geometry options. Preserve an advanced attribute editor for settings not yet modeled by dedicated controls. Load values from the selected scene, distinguish inherited values from overrides, validate types and ranges, and describe units and defaults. Show warnings for unsupported or ignored options. Do not imply that controls modify imported Blender objects unless synchronization is implemented.

Map a documented subset of Principled inputs to GGX. Expose measured conductor profiles, procedural roughness and albedo, micro-bump and curvature controls separately. Warn about unsupported nodes. Add environment textures, intensity and yaw before other lights.

**Exit test** — Exercise each exposed control against the generated request or temporary scene and verify representative changes in actual renders. Reproduce a mixed-density grid scene under HDR lighting with a mesh, a measured conductor and a colored fractal. Changing one material must leave unrelated grids intact.

### 6. Add compositing passes and interactive previews

Start with depth, normals, albedo and object IDs. Define units, coordinate space, filtering and background values for each pass. Add lighting components with a reconstruction test. Defer motion vectors and Cryptomatte until identity and temporal data are reliable.

For viewport rendering, add progressive updates, cancellation on navigation and a bounded preview memory budget. Keep preview accumulation separate from production frames. A recent camera change must never display an older request's tiles.

## Precision and release checks

Follow the [project precision policy](../README.md#color-and-lighting-precision). Keep light transport, compensated accumulation and the raw NPY master in binary64. Disable fast math. Use a separate copy for denoising and float32 EXR interchange. Apply the display transform once in Blender. Document the scene-linear primaries and verify them with neutral and saturated patches before claiming color parity.

| Check | Acceptance criterion |
| --- | --- |
| Reproducibility | On the same build, compare raw RGB64 bytes for one and multiple workers with identical seeds, inputs and sample order. Check expected primary-ray counts. |
| Color | Compare Blender's linear Combined pass with decoded EXR values before display transforms. Check highlights above 1, channel order and vertical orientation. |
| Recovery | Interrupt an export, restart and regenerate the missing frame. Reject mismatched manifests and partial files. |
| Animation | Inspect consecutive frames for jitter, denoiser flicker, clipping and lost focus. Confirm that the timeline alone drives motion. |
| Regression | Run the existing vxR test suite and headless Blender tests. Record Blender version, scene build count, frame times and peak resident memory. |

## Production rehearsal

Use a small redistributable fixture for routine tests. The [full Reef scene](../scenes/reef.vx) requires an external Kloofendal EXR. Use a separate output directory so tests cannot overwrite an existing sequence.

1. Render the opening, midpoint and closing poses at 960 × 540.
2. Render ten consecutive frames and inspect playback at 60 fps.
3. Render one 3840 × 2160 frame at 160 samples per pixel. Measure time, memory and output size.
4. Estimate the 180-frame run from measured warm frames and available disk space. Confirm that Blender frames 1–180 map to EXRs 0000–0179 and a three-second clip.

**Next implementation task** — Add explicit geometry-source selection and a small end-to-end test that renders an evaluated Blender triangle mesh. Design and test the shared-memory contract alongside the persistent worker, then connect it to voxelization and incremental updates.
