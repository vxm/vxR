# vxR

vxR is an offline CPU ray tracer written in C++17. A scene is a text file containing camera, light, shader, primitive and render settings nodes. The renderer writes a linear RGB master with 64 bits per channel, a linear OpenEXR and a display image.

Two accelerators sit on top of each other. The scene accelerator visits whole objects: `broadphase` (the default, a flat list) or `bvh` (a bounding-volume hierarchy). Each triangle mesh then has its own accelerator, chosen with `VXR_MESH`: `bvh` (the default closest-hit triangle tree), `csr` (the cell grid), or `ref` (the older grid walk). A uniform voxel grid is also a geometry of its own, and a mesh can be voxelized into one.

An example render with depth of field: [sample image](https://drive.google.com/file/d/1jfJt2YT7y5JY8lYSBpWuf-h_S-4QZdX-/view?usp=sharing). Next realism work is listed in the [render quality roadmap](ROADMAP.md).

## What it renders

- **[Volumetric fog](#volumetric-fog).** Bounded homogeneous and discrete-density media with RGB absorption and single or multiple scattering from the HDR environment.
- **Voxel grid.** A uniform grid of active voxels. Resolution and size come from the scene. Without a `fill` attribute the grid builds a ground and a random sprinkle below `y = -0.57`. `fill = "sphere"` builds a ball of voxels around the grid center instead.
- **Primitives.** Spheres, finite cylinders with both end caps, and planes. A ray starting inside a sphere or cylinder can hit the exit surface.
- **Environment dome.** `imageNode` supplies the visible background. `lightImageNode` supplies the illumination. `intensity` scales the light only. `lightClamp` caps the brightest channel of a sky sample while preserving its hue. A value of `0` disables the clamp. For a compact sun disk, the clamp applies to the integrated light of the disk.
- **Dome sampling.** Multiple importance sampling (MIS) combines a material sample, a shadow ray toward a detected sun disk, and a sky shadow ray. With an EXR light map, brighter patches of sky receive more samples. The renderer builds a table of at most 1024 × 512 cells and reads colors at full resolution. An 8-bit image or a map with no positive luminance uses uniform hemisphere sampling.
- **Meshes.** ASCII PLY files, either as triangle meshes or voxelized into a grid (`vxGridGeometry`). The per-mesh triangle BVH (default) is written beside the PLY as `<file>.<16 hex>.mbvh`. The hex is a hash of the transform. The cache is reused when the file size, modification time, transform, and builder version still match. `VXR_MESH=csr` and `VXR_MESH=ref` skip that tree.
- **Camera.** A perspective camera with focal length, film apertures, focus distance, and lens size for thin-lens depth of field. The node's 4x4 is Maya-style camera-to-world (translation in the last row); rays are built in camera space and then transformed. Optional `glow` and `glowSpread` trace a second ray from the same point on the lens, scattered by `glowSpread` radians, and add `glow` times its radiance. The color is still the double-precision sample, so a bright source blooms and a dim surface does not. The display image is the first time that energy is folded into 8 bits.
- **Lights.** [Emitting meshes](#incandescent-garden), area, point, sphere, sun, directional, ambient, and image-based lights, with shadow rays. A dome or an emitting mesh can light the scene on its own.
- **Shading.** [GGX materials](#ggx-materials) support dielectrics, [translucent wax](#subsurface-scattering) and metals, with [measured conductor Fresnel](#measured-conductors), [procedural roughness](#procedural-roughness), [micro-bump mapping](#procedural-micro-bump-mapping), [albedo variation](#procedural-albedo-variation) and [curvature-aware wear](#curvature-aware-material-variation). Existing shaders keep their diffuse, glossy reflection, refraction, subsurface and GI coefficients. Ray depth and samples per pixel come from the render settings.
- **Output.** Each render writes three files with a common stem. The default display path is `images/<scene>/<scene>.jpg` in the main checkout, shared by all worktrees. vxR adds a suffix such as `.0002` to avoid overwriting an existing render. Relative `--out` paths start under that `images/` folder. Absolute paths are used as given.

## Color and lighting precision

Keep scene values, lighting, shading and linear RGB samples in IEEE 754 binary64 (64 bits per channel). Keep fast math disabled. Compensated sums retain small light contributions alongside bright ones. The HDR sun detector examines every texel and weights it by its solid angle. EXR input is decoded as 32-bit floats and widened before lighting calculations. This preserves the precision available in the source.

**Decimal scene colors.** A `.vx` geometry `color` is a linear RGB triple in units of 1/256. Decimal fractions and scientific notation are accepted. For example, the Sun Court gallery's `color = 102 102 98` is exactly (0.3984375, 0.3984375, 0.3828125). The three integers are deliberate choices. A computed pigment can retain finer differences with `color = 115.32600173414563 84.036001263641 55.42800083346534`. Write the shortest decimal that recovers each double, or use 17 significant digits. To author a normalized linear pigment, multiply by 256 before writing and respect the field's range. Keep radiometric quantities such as `emission` in their own linear units.

The [Sun Court generator](tools/brutalist_grit.py) now preserves fractional clast tints and exports round-trip transforms. Earlier files retain their original palette. The [parser test](tools/test_quartz.cpp) checks the two doubles immediately adjacent to the gallery's red value. Blender's viewport importer uses the same divisor as vxR, although the viewport itself can have lower precision.

Use multithreading and SIMD where they preserve the calculation. Workers claim contiguous ranges of pixels. One worker evaluates every sample of a pixel in sequence, so a change in scheduling cannot reorder its sum. SIMD can process independent channels or rays in parallel. Preserve the order of operations within each channel and the compensation terms in light sums.

To check an optimization, render the same scene with a fixed `--seed` using one worker and several workers. Compare the `.npy` files byte for byte on the same build and check the primary ray count with `--stats`. For fixed sampling it must equal width × height × samples per pixel. Adaptive runs compare the ray counter to the sum of pixel budgets, including pilot rays. The `-at` suite covers narrow frames, partial work ranges and repeated renders.

| File | Contents |
| --- | --- |
| `.npy` | Full-precision master. Linear, unfiltered RGB stored as a row-major NumPy `float64` array of shape `(height, width, 3)`. Allow 24 bytes per pixel plus a small header. Use this file for numerical comparisons. |
| `.exr` | Linear 32-bit float RGB for image editors and compositors. |
| `.jpg` or `.png` | 8-bit display image with a filmic shoulder, sRGB encoding and dithering. |

Intel Open Image Denoise processes a separate 32-bit copy for the EXR and display image. It uses first-hit surface color and world normals, prefiltering those guides when the lens or pixel radius introduces jitter. `--no-denoise` skips this step. Neither setting changes the master.

## Build

Requires CMake 3.16 or newer, a C++17 compiler, zlib, and Intel Open Image Denoise. On macOS, install the denoiser with `brew install open-image-denoise`. TinyEXR is included in the repository.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

All renderer builds disable fast math and floating-point contraction (`-fno-fast-math -ffp-contract=off` on Clang and GCC, `/fp:strict` on MSVC). The build rejects fast math and requires binary64 scalars. On macOS, separate sine and cosine calls avoid a rounding difference when Clang combines them. Release builds on Clang and GCC use `-O3` and `-march=native`, adding SSE2 and SSSE3 on x86_64. Link-time optimization is enabled when supported.

## Usage

```
./build/vxR -r -scene scenes/demo.vx
```

| Argument | Effect |
| --- | --- |
| `-r -scene <file.vx>` | Render the scene. `-r` must come first. |
| `--queue <file> [options]` | Run a [render queue](#render-queue) in order. |
| `--accel <name>` | Scene accelerator: `broadphase` (default) or `bvh`. |
| `--seed <n>` | Same image for any thread count. Each pixel is seeded from `n` and its index. |
| `--threads <n>` | Maximum render workers in Debug and Release. The default is `min(cores, 6)`. Workers are capped at the hardware thread count and the number of pixels. |
| `--res <W>x<H>` | Override the scene resolution. |
| `--samples <n>` | Override `pixelSamples`. |
| `--start-frame <n>` | Begin at an absolute dolly frame. The original clock still controls camera speed and focus. |
| `--frame-count <n>` | Render this many dolly frames. By default the render continues to the clock's exclusive end. |
| `--adaptive <tolerance>` | Enable [adaptive sampling](#adaptive-sampling) with a target in (0, 1]. |
| `--no-mis` | Sample the dome through the BRDF alone for GGX. Legacy shaders use the original GI ray and direct sun term. Skips the HDR sampling table. |
| `--no-denoise` | Skip filtering the EXR and display image. The `.npy` master is always unfiltered. |
| `--light-paths` | [Separate and reconstruct camera-side light paths](#garden-light-paths). Stills also save seven raw RGB64 layers and their reconstruction. |
| `--detail X,Y,W,H,N` | Use a higher fixed sample count N in a rectangular pixel window. X and Y are the zero-based left and top edges. |
| `--out <file.jpg>` or `--out <file.png>` | Display path. The `.npy` and `.exr` files use the same stem. Absolute paths are kept. A relative path is written under the main checkout's `images/`. With no `--out`, the file is `images/<scene>/<scene>.jpg`. |
| `--stats` | Print ray counts, timings, and sanity checks. |
| `--stats-out <file>` | Write those counters as JSON. Implies `--stats`. |
| `--quiet` | Skip the per-ray debug print. |
| `-at`, `-allTests` | Run the accelerator, intersection, grid, transform, shader, dome sampling, and math tests. |
| `-help`, `--help` | Print the short help text. |

`VXR_MESH` selects the per-mesh accelerator from `bvh` (default), `csr`, or `ref`. For voxel grids, `VXR_GRID=ref` walks every cell along the ray. The default skips empty regions using the occupancy hierarchy. `VXR_AT_SKIP_SCENES=1` skips scene files inside `-at`. `VXR_AT_SKIP_GRIDS=1` skips the voxel-grid traversal comparisons. `VXR_AT_RAYS=N` caps the rays those tests cast.

`scenes/demo.vx` is the fuller example. `scenes/single.vx` is a smaller one. `scenes/cam_identity.vx`, `cam_orbit.vx`, `cam_roll.vx`, `cam_translated.vx`, and `obj_*.vx` are cheap 320x180 checks of camera and object 4x4s. `scenes/juan_kloofendal.vx` lights a mesh from an OpenEXR sky, with `intensity` and `lightClamp` on the dome. `scenes/bg_kloofendal.vx`, `scenes/bg_dof.vx`, `scenes/bg_panther.vx`, and `scenes/bg_statue.vx` are smaller setups of the same kind. The Kloofendal scenes point at a local `.exr` outside this repository; change `imagePath` before rendering them. Other paths inside a scene, including PLY and image files, are resolved relative to the scene file.

For a 4K showcase, see [The Lunar Court](scenes/lunar_court/README.md). It combines a smooth porcelain rabbit, a voxelized copper casting and a carved jade sphere under natural HDR light. The scene notes cover the external panorama, preview settings and all twelve grids.

## Adaptive sampling

Fixed sampling remains the default. Try `--samples 192 --adaptive 0.085`. The sample count is a hard per-pixel cap including the pilot. Smaller tolerances ask for more precision. At caps of 80 or less vxR uses the original fixed sampler.

At each pixel, 32 pilot paths estimate variance in each linear RGB channel with Welford's algorithm. The pixel gets the full budget when any pilot channel peaks above both 1 and six times its absolute mean plus a 0.02 floor (that is, `peak > 6 × (abs(mean) + 0.02)`). A pilot ray that sees a refractive legacy shader, a legacy reflection with radius at most 0.05, or GGX base roughness at most 0.25 also reserves the full budget. These first-hit checks protect narrow highlights even if the pilot misses the light source. They are conservative heuristics. Rare indirect paths can still escape detection.

Each pilot sample keeps weight `1 / cap`, independent of what it sees. For the remaining weight, vxR averages at least 48 fresh paths. If the cap is C and k fresh paths are taken, the estimated variance of the weighted mean is `variance × (32 + (C − 32)² / k) / C²`. The largest per-channel requirement for a standard error of `tolerance × (abs(mean) + 0.02)` determines k, subject to the cap. RGB, alpha and denoising guides use the same weights. No highlights are clipped. Full-budget pixels follow the fixed sampler exactly.

### Comparing sampling methods

Run from the checkout root with the Garden Court assets available. The [highlight queue](queues/highlights.queue) writes a new adaptive image and a fixed control. Render a higher-sample reference with another seed for comparison.

```sh
./build/vxR -r -scene scenes/garden_depth.vx --res 3840x2160 --threads 16 --accel bvh --quiet --seed 839123 --samples 384 --out adaptive/reference.png --stats-out images/adaptive/reference.json
./build/vxR --queue queues/highlights.queue --res 3840x2160 --threads 16 --accel bvh --quiet --seed 271828 --samples 192
```

For the three-way comparison, use a binary built from commit `e6984cf` to render the prior sampler with `-r -scene scenes/garden_depth.vx --res 3840x2160 --threads 16 --accel bvh --quiet --seed 271828 --samples 192 --adaptive 0.085 --out adaptive/previous.png --stats-out images/adaptive/previous.json`. Run `python3 tools/compare_sampling.py --highlights` with NumPy and Pillow. The [viewer](scenes/garden/sampling.html) compares the PNGs interactively. The original [two-job queue](queues/adaptive.queue) and the script without flags still support a two-way comparison.

The script measures unfiltered binary64 errors separately from denoised display errors. The reference still contains noise. A few rare paths can dominate RMSE, so also check mean absolute error, high percentiles and the fraction of squared error in the three largest pixels. JSON stats report `highlight_guard_pixels` for pixels flagged by either risk test, including those that variance alone would have sent to the cap.

One Garden Court run at 3840×2160, 16 workers and a 192-ray cap produced the following results against the independent 384-sample reference. Times include loading, denoising and writing files. The original adaptive run overlapped compilation and tests briefly. Times vary with system load.

| Method | Time | Mean primary samples | Linear RGB RMSE | Linear RGB MAE | Pixels with any absolute channel error above 10 | Display PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Fixed | 32m51s | 192.00 | 0.39439 | 0.03184 | 196 | 38.45 dB |
| Original adaptive | 29m48s | 116.71 | 0.48315 | 0.03534 | 253 | 38.00 dB |
| Adaptive with highlight detection | 30m15s | 137.03 | 0.39674 | 0.03358 | 208 | 38.28 dB |

Three pixels contributed about 72% of the revised sampler's squared error. Treat this as a single-scene comparison and use independent seeds before drawing conclusions about other shots.

### Indirect glass paths

Use `--split-glass` with default MIS to trace both reflection and refraction at legacy shaders with both coefficients positive. Each branch is weighted by dielectric Fresnel from the ray's current index and the shader `ior`. The first three surface vertices qualify, allowing a bounce before glass entry and exit. Later vertices retain stochastic choices. GGX, subsurface interfaces and `--no-mis` stay unchanged. Paths still have to find the glass. Focused caustics from small sources remain difficult.

Repeat the [highlight queue](queues/highlights.queue) control and independent reference above, then run

```sh
./build/vxR -r -scene scenes/garden_depth.vx --res 3840x2160 --threads 16 --accel bvh --quiet --seed 271828 --samples 192 --split-glass --out adaptive/split.png --stats-out images/adaptive/split.json
python3 tools/compare_sampling.py --indirect
```

One 4K run compared with the independent 384-sample image gave these results. The control was reused. The split render overlapped two small scene previews and tests, so timing is approximate.

| 192 samples | Total | Linear RGB64 MAE | Glass MAE | Base MAE | Linear RMSE | Pixels above 10 absolute channel error | PNG PSNR |
|---|---:|---:|---:|---:|---:|---:|---:|
| Control | 32m51s | .031842 | .019231 | .020113 | .39439 | 196 | 38.45 dB |
| Split | 39m00s | .031704 | .013847 | .019408 | .33948 | 242 | 38.47 dB |

The sphere crop includes its lower rim. The base crop measures all illumination there, including reflections. Three pixels account for over 68% of squared error in both runs. The noisy reference and a single seed pair limit conclusions about rare events.

### Caustic sampling

With MIS enabled, `--caustics` adds one direction at eligible GGX receivers with at least three bounces left. It selects the largest apparent legacy refractive sphere within eight radii whose cone reaches above the tangent plane. The sampler draws uniformly in that solid angle. When the sphere is the first hit, the BRDF and cone proposals share a balance denominator. Blocked cone samples contribute zero and leave ordinary BRDF paths to blockers at full weight. Use `--split-glass` as well to trace both branches at early interfaces.

This targets paths that reach glass. It does not solve for the direction that refracts to the sun, sample glass meshes or change how the dome is evaluated. Targeting may waste work on occluded spheres or very glossy receivers.

```sh
./build/vxR --queue queues/caustics.queue --res 3840x2160 --threads 16 --accel bvh --quiet
python3 tools/compare_sampling.py --caustics
```

[Compare Garden Relief](scenes/garden/sampling.html#caustics) at 192 samples against a separate 384-sample reference. The original split-glass render was reused. All three used 16 workers. Error is measured on scene-linear RGB64 before denoising, except PNG PSNR.

| Method | Total | Frame RMSE | Base MAE | Base RMSE | Pixels above 10 absolute channel error | PNG PSNR |
|---|---:|---:|---:|---:|---:|---:|
| Split glass | 38m32s | .19919 | .02018 | .37739 | 217 | 38.56 dB |
| Split glass + cone | 49m08s | .18975 | .02060 | .52323 | 179 | 38.60 dB |

The base window includes all light paths in x=[2570,3000), y=[1700,1810). With this seed pair the extra cost did not improve that region. The reference is noisy and rare peaks strongly influence RMSE. Targeting remains off by default.

### Sphere manifold sampling

`--manifold` includes `--caustics` and adds a proposal connecting a GGX receiver to the detected HDR sun disk through two smooth refractions on a glass sphere. Use it with `--split-glass`. The solver assumes air outside a sphere of index 1.5. Rotational symmetry reduces Snell's constraints to one signed angular equation. The sampler brackets the fold, picks uniformly among up to three solutions and applies the solid-angle Jacobian and root probability to the MIS density. Actual scene traversal evaluates visibility and radiance. No sun or no eligible sphere leaves the cone estimator unchanged. Arbitrary meshes, multiple glass objects along the solved chain and reflective chains remain open.

The [caustics queue](queues/caustics.queue) includes the manifold job. Run `python3 tools/compare_sampling.py --manifold` to measure it against the same independent 384-sample reference. [Compare the images](scenes/garden/sampling.html#manifold).

| Garden Relief, 192 samples | Total | Raw frame RMSE | Raw base MAE | Pixels above 10 absolute channel error | PNG PSNR |
|---|---:|---:|---:|---:|---:|
| Cone | 49m08s | .18975 | .02060 | 179 | 38.60 dB |
| Cone and manifold | 54m34s | .17957 | .02078 | 185 | 38.52 dB |

The earlier cone and reference renders were reused. Preview renders and tests briefly overlapped the manifold run. One seed pair and a noisy reference give weak evidence for rare paths. Keep this optional until a diffuse receiver study demonstrates a repeatable improvement.

## Garden Harvest

[Harvest](scenes/garden_harvest.vx) adds a folded bronze sprig, four lapis stones and a lobed ceramic pomegranate to Garden Relief. The [rough version](scenes/garden_harvest_rough.vx) changes only the bisque material. Regenerate the pair with `python3 -B scenes/garden/harvest.py`.

On an opaque GGX shader, `diffuseSigma` is the RMS slope angle in radians from 0 to π/2. Zero retains Lambert. Positive values use the qualitative Oren–Nayar model for the diffuse component, independent of microfacet roughness. This approximation omits diffuse interreflection. Cosine sampling, specular response, pure metals and subsurface transport are unchanged.

```sh
./build/vxR --queue queues/harvest.queue --quiet --threads 16 --accel bvh --res 3840x2160
python3 tools/compare_harvest.py
```

[Compare the 4K renders](scenes/garden/sampling.html#harvest). At 192 samples the mean linear luminance in a central 120×120 patch of clay fell from .15683 to .13137 at sigma .58. This describes an appearance change, not a reference error. The runs took 35m29s and 46m44s with identical ray counts. Six interleaved 640×360 runs at 32 samples reversed the timing order. Median render time was 18.14 seconds for Lambert and 16.12 seconds for Oren–Nayar. No consistent shader timing penalty was established.

## Volumetric fog

Add an axis-aligned `vxVolume` to an existing scene. Coordinates and distances use the same world units as the camera and geometry. The following example puts light mist behind the foreground in Garden Harvest.

```
node
{
name = "garden_mist"
type = "vxVolume"
active = "true"
    boundsMin = -4.2 -0.7 -0.3
    boundsMax = 4.2 4.1 3.9
    absorption = 0.002 0.002 0.002
    scattering = 0.090 0.090 0.090
    anisotropy = 0.55
    density = 1
    resolution = 42 56 16
    densityFile = "garden/fog_density.txt"
}
```

- Omit both `resolution` and `densityFile` for homogeneous fog. Omit `scattering` and `anisotropy` for absorption alone. A density multiplier of zero gives clear air. The default multiplier is one.
- Supply nonnegative linear RGB coefficients per world unit at unit density. These are binary64 numbers, independent of the 0–255 surface pigment convention. Anisotropy is the Henyey–Greenstein mean cosine in the open interval (−1, 1). Zero scatters equally in all directions. Positive values favor forward scattering.
- The optional density file is relative to the scene. Supply exactly X × Y × Z whitespace-separated nonnegative finite values, X varying fastest, then Y, then Z. The first cell touches `boundsMin`. Each cell has constant density. A dense field uses eight bytes per value. It is loaded once before rendering and shared read-only across workers.
- Extinction is absorption plus scattering. Camera, reflection, refraction, indirect and shadow segments accumulate transmittance through each intersected box. Each covered cell contributes its actual traversed length times its density to a compensated sum. The renderer applies Beer–Lambert attenuation per channel. Solid voxel palettes and the density field are independent.
- The single-scattering estimator samples a distance by inverting optical depth along the clipped segment. It integrates direct dome illumination with a phase sample and a detected sun-disk sample, including shadow visibility and attenuation toward the sky. The surface and sky beyond the segment keep their transmitted contributions. Overlapping boxes add extinction. They continue through overlapping geometry, so place them according to the intended medium boundaries.
- Set `scatterOrders = 8` on a scattering volume to include up to eight scattering events. Accepted integers are 1 (default) through 16. The first sampled medium sets the limit for that chain. Each phase direction gathers direct sky and may continue to another event before the nearest surface. Continuations use Russian roulette with inverse probability weighting. The order limit truncates long paths and can underestimate brightness in thick fog.
- This approximation suits thin atmospheric layers. Explicit lamps receive attenuation but do not illuminate the fog directly. A directionless legacy ambient term stays local. There is no sparse density hierarchy, emission or refraction of volume shadow rays through glass.

### Garden Harvest atmosphere study

Run from the checkout root with the original Garden Harvest assets and Pretoria Gardens HDR available. Use the Oren–Nayar Harvest run above for clear air. The fog generator writes both density files and four atmospheric variants. The second generator builds the [terrain and weathered limewash study](scenes/garden_fog_tide.vx) on the ground mist scene.

```sh
python3 -B scenes/garden/fog.py
python3 -B scenes/garden/tide.py
./build/vxR --queue queues/fog.queue --res 3840x2160 --threads 16 --accel bvh --quiet
./build/vxR --queue queues/atmosphere.queue --res 3840x2160 --threads 16 --accel bvh --quiet
python3 tools/compare_fog.py
python3 tools/test_fog.py
```

The comparison and test scripts use NumPy. Use a fresh output directory or move earlier renders aside before repeating these jobs since vxR protects existing images. Compare [uniform and discrete absorption](scenes/garden/sampling.html#density) or [clear air and the low bank](scenes/garden/sampling.html#fog). The first pair uses identical RGB coefficients and equal integrated density along the line from (0.55, 1.66, −10.45) toward (1.8, 1.66, 4.5). The optical check ignores geometry on that line. The two mist images are lighting studies with different coefficients. All measurements use the unfiltered linear RGB64 NPY files.

Measured at 3840 × 2160, 192 samples per pixel, seed 271828, split glass, BVH and 16 workers. Percentages are changes in mean linear luminance relative to clear air. The clear frame was reused from the rough diffuse study. Background workloads varied between runs, so the timings are indicative only.

| Garden Harvest | Elapsed | Whole frame | Wall region | Bunny region |
| --- | ---: | ---: | ---: | ---: |
| Clear air | 46m 44s | baseline | baseline | baseline |
| Uniform absorption | 46m 54s | −13.13% | −23.30% | −0.06% |
| Grid absorption | 37m 42s | −10.14% | −10.26% | −0.03% |
| Distant mist | 1h 08m 08s | −8.89% | −3.72% | −0.31% |
| Low mist | 1h 00m 41s | −5.12% | +1.58% | −1.24% |

[Compare the terrain](scenes/garden/sampling.html#tide). Six existing tiles use upward Mandelbrot extrusion, three scales of erosion and two side cuts each. The wall uses a lighter blue, patchy pigment, varied roughness and micro-bump. This variant is excluded from the controlled fog comparison.

[Garden Antiquities](scenes/garden_antiquities.vx) replaces the generated foreground pieces with three [credited museum scans](scenes/garden/scan-credits.txt). The scene uses the same low mist, weathered wall and carved terraces. Regenerate the placement with `python3 -B scenes/garden/antiquities.py`, then render [the queue](queues/antiquities.queue) with the same 4K options. [Compare the sculptures](scenes/garden/sampling.html#scans).

The stats counters `volume_segments`, `volume_cells` and `volume_scatter` count clipped integration passes, cell visits and scattering samples. Inverting depth makes an additional integration pass. Complete renders with a fixed seed and worker count are reproducible. Scattering consumes additional random draws, so its individual paths differ from the absorption controls.

### Garden Antiquities multiple scattering

Use the same options for both queues. The second scene only adds `scatterOrders = 8`. [Compare the frames](scenes/garden/sampling.html#multiple) or inspect the raw linear RGB64 arrays in `images/adaptive/{antiquities,multiple}.npy`.

```sh
./build/vxR --queue queues/antiquities.queue --res 3840x2160 --threads 16 --accel bvh --quiet
./build/vxR --queue queues/multiple.queue --res 3840x2160 --threads 16 --accel bvh --quiet
```

## Render queue

From the checkout root, run the [two-job preview](queues/preview.queue) with one command.

```sh
./build/vxR --queue queues/preview.queue --res 640x360 --samples 2 --threads 8 --seed 42 --quiet
```

The queue is a plain text file. Put the scene path first on each line, followed by any job-specific render options. Leave out `-r -scene`.

```text
# Both jobs use the same camera resolution and seed.
scenes/ab_spheres.vx --out queue/spheres.png
scenes/ab_grid.vx --out queue/grid.png --samples 4
```

- Command-line options supply defaults. Here the first job uses two samples and the second uses four. Set `--out` and `--stats-out` individually and use distinct filenames for each job.
- Scene paths start at the working directory. Relative display outputs go under the main checkout's `images/` directory. Double-quote paths containing spaces. Empty lines and lines starting with `#` are ignored. The queue runs no shell commands.
- vxR reads the entire job list into memory once. It checks the options and scene file readability before starting. Each job loads its own scene and assets when its turn arrives. One job runs at a time, using the normal render workers. Editing the file affects the next invocation.
- Progress appears as `[queue 1/2]`. A bad queue returns exit code 2. A render failure stops the batch with exit code 1 and reports the failed line. Completed files remain on disk. Use [queue resume](#resuming-a-render-queue) to continue.

For the [Garden Court lighting study](queues/garden.queue), first check the local PLY and HDRI paths in the four scenes. This example needs the Pretoria EXR in `~/Documents/HDRI/` and the three converted EXRs under `images/garden/sky/`. The queue expects those files to exist already.

```sh
./build/vxR --queue queues/garden.queue --res 3840x2160 --samples 192 --threads 16 --seed 271828 --accel bvh --quiet
```

Run `python3 tools/test_queue.py` to compare queued and standalone linear RGB masters and check failure handling.

### Resuming a render queue

Every queue run automatically writes checkpoints beside the queue file. For example, `queues/garden.queue` uses `queues/garden.queue.state/`. Keep that directory and the rendered files. To continue after Ctrl+C or a reboot, repeat the original command with `--resume` from the same working directory.

```sh
./build/vxR --queue queues/garden.queue --res 3840x2160 --samples 192 --threads 16 --seed 271828 --accel bvh --quiet --resume
```

- Jobs run in list order. Keep their positions stable or append new jobs. A normal run without `--resume` renders again and updates the checkpoints.
- vxR publishes a completion record by renaming a temporary file after writing all requested outputs. It checks the job position, scene path and contents, external density and height file contents, render options, and the paths, sizes and modification times of the output files. This includes the NPY, EXR, display image and any requested stats file. Changing the worker count alone is fine.
- An interrupted still restarts from sample one unless its job uses [a still checkpoint](#resuming-an-interrupted-still). Dolly frames have individual checkpoints. Refusing to overwrite an existing EXR leaves its checkpoint intact. Other animations replay the whole job because simulation state depends on previous frames. Multi-frame clocks with an explicit display output write numbered frames and sidecars, for example `shot.0000.png`, `shot.0000.exr` and `shot.0000.npy`. Give each explicitly named output one active render settings node.
- Queue-level `--resume` requires checkpoints. It cannot infer completion from older stills. For existing dolly EXRs without checkpoints, the separate per-line `--resume` option trusts nonempty frames as described in [camera dolly and EXR sequences](#camera-dolly-and-exr-sequences). Use a fresh output folder for a changed shot. vxR protects existing dolly EXRs from replacement.
- The queue directory must be writable. Run one instance per queue and give each job its own output paths. The queue checks PLY contents for prototypes and textured jobs. Start a fresh run after changing other external meshes, HDRIs or the renderer itself.

### Resuming an interrupted still

Add `--checkpoint FILE` to a single seeded still or an individual queue line. Give each job its own file. The path is relative to the working directory. Run the same command again to recover completed pixels automatically. For a queue, add `--resume` to the queue command to skip completed jobs too.

~~~sh
./build/vxR -r -scene scenes/fog_area.vx --res 3840x2160 --samples 192 --seed 42 \
    --threads 2 --out mist.png --checkpoint images/mist.vxcp
~~~

Keep a copy of the executable during long runs. Recovery checks the binary, scene, linked assets including the HDR sky and lens file, sampling, transport, filters and statistics mode. Worker count and export names can change. Use a fresh checkpoint path when changing the image. A completed journal remains available for re-export. It stores binary64 pixels, guides, optional light paths and sample counters in checksummed spans of 64 pixels. At 4K allow about 0.31 GB for unfiltered RGB with alpha, or 2.30 GB with guides and separated paths. Each span is flushed to the operating system. A partial trailing write is discarded on recovery. A damaged complete record stops recovery. This protects completed spans across a process interruption. It cannot guarantee persistence during a power failure.

Statistics include the restored sampling time and counters. `config.restored_pixels` and `config.restored_render_seconds` identify the recovered portion. The option requires one active settings node, one still frame and deterministic sampling. It excludes dollies, temporal filtering and path diagnostics. Run `python3 -B tools/test_still_checkpoint.py build/vxR` to exercise interruption and recovery with a different worker count.

## Scene file

A `.vx` file is an ASCII list of `node` blocks. Each node has a `name`, a `type`, an `active` flag, and type-specific attributes. Inactive nodes are ignored. Several `vxRenderSettings` nodes can sit in one file; only the active ones are rendered.

Common types:

| Type | Role |
| --- | --- |
| `vxClock` | Frame range (`start`, `end`, `step`). |
| `vxRenderSettings` | Resolution, `pixelSamples`, `rayDepth`, `giMultiplier`. |
| `vxCamera` | Transform, focus, lens, and apertures. |
| `vxShader` | Select GGX with `brdf = "ggx"` or use the legacy diffuse, reflection, refraction, subsurface and GI coefficients. |
| `vxVolume` | [Homogeneous or gridded participating medium](#volumetric-fog) with world bounds, RGB coefficients and optional density file. |
| `vxGrid` | Voxel resolution, size, and shader. Optional `fill`: `sphere` is a ball, `cave` fills the grid and clears `roomMin`..`roomMax`, a capsule of `mouthRadius` out through `mouth`, and a vertical shaft of `skylightRadius`. Optional `noiseScale`, `noiseCarve`, and `noiseAdd` eat holes out of the solid and grow lumps onto it. |
| `vxFractal` | [Mandelbrot sections](#tidal-fold) in a named grid. |
| `vxGridGeometry` | PLY surface voxelized into a [named grid](#smooth-mesh-normals-and-physical-bevels) or all grids. |
| `vxGridCut` | [Ellipsoidal cut](#carving-the-voxel-tiger) into a named grid after voxelization and filling. |
| `vxGeometry` | PLY triangle mesh with optional [smooth shading](#smooth-mesh-normals-and-physical-bevels) and [emission](#incandescent-garden). |
| `vxHeightField` | [Displaced terrain](#height-fields-and-sun-court) from a rectangular map of signed heights. |
| `vxFractureCloud` | [Laser microfractures](#glass-microfractures) imported from a PLY point set. |
| `vxInstance` | A placement of a shared [mesh prototype](#geometry-instancing) with its own transform, color and shader. |
| `vxSphere`, `vxCylinder`, `vxPlane` | Analytic primitives. A sphere with `shadowTransmit = 1` lets shadow rays pass, so a glass host can light what sits inside it. |
| `vxDome` | Optional `yaw` in degrees rotates the background, sampled sky and sun together about +Y. `imageNode` is the background, `lightImageNode` is the light. Optional `intensity` and `lightClamp`. A compact bright disk in the light image casts shadows. |
| `vxAreaLight`, `vxPointLight`, `vxSphereLight`, `vxSunLight`, `vxDirectLight`, `vxAmbientLight`, `vxIBLight` | Lights. |
| `vxImage` | Image for a dome or an image-based light. `.exr` is read as linear HDR. JPEG, PNG, and the other formats stb_image supports are read as 8-bit. `gamma` and `gain` are applied when the image is sampled; use `gamma = 1.0` for an EXR sky. |

## Height fields and Sun Court

In [Sun Court](scenes/brutalist/court.vx), a 30 × 50 metre sand bed buries the lower half of the Garden Venus and spills across the first steps. A single Kloofendal HDR panorama supplies both the sun and the sky. Light reaches the interior through the open bays and roof slots. The [Garden 44i](data/lenses/garden-44i.lens) camera uses 1,000 mm per scene unit, a 3 mm curved seven-blade iris between the second and third elements, and focus at the depth of the face.

The [queue](queues/brutalist.queue) uses 640 × 360 and 64 samples per pixel. Supply `../../HDRI/kloofendal_48d_partly_cloudy_puresky_8k.exr` relative to the checkout root, or edit the image path. The remaining assets are in the repository. Run from the checkout root.

```sh
./build/vxR --queue queues/brutalist.queue --resume --threads 2 --accel bvh --seed 271828 --rng path --quiet
python3 -B tools/test_height_field.py
```

Open the [comparison slider](scenes/brutalist/compare.html) after rendering. The four matched views use the same lens, camera position, exposure, seed and sky. `direct` samples the visible HDRI at the first surface, `court` allows up to ten more surface interactions and `neutral` keeps that depth while replacing both sand pigments with greys of matching linear luminance. The quartz mixture stays the same. `gusts` changes only the foreground terrain relative to `court`. Use the unfiltered RGB64 NPY arrays in `images/brutalist/` for measurements. The other three views vary the camera and sky orientation.

```text
node
{
name = "sand"
type = "vxHeightField"
active = "true"
    filePath = "drifts.vxh"
    size = 30 50
    heightScale = 1
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 0 0 15 1]
    shader = "quartz"
    color = 161 98 33
}
```

The file starts with an ASCII line `VXH1 columns rows\n` followed immediately by one finite little-endian binary64 value per sample. Use at least two rows and two columns. A row runs from −X to +X, successive rows from −Z to +Z. `size` gives the width and length between the outer samples, centred on the local origin. The optional `heightScale` multiplies the signed Y values before the object transform and defaults to 1. UVs cover the unit square.

The loader builds two triangles per cell using the shorter local diagonal. Camera rays, shadows and indirect paths intersect the same one-sided surface facing local +Y. Shading normals use the height gradient in physical units. The map defines neither a bottom nor overhangs. Memory scales with the sample count.

To regenerate the maps, cast concrete texture, meshes and seven scenes, run `python3 -B tools/brutalist.py` with NumPy. This overwrites the generated assets in `scenes/brutalist/`. The generator shapes banks and ripples and relaxes steep slopes toward a 33° target. The wind patterns are procedural. The [quartz shader](#dry-quartz-and-a-physical-triplet) handles individual grain appearance.

### Weathered Sun Court in 4K

[Weathered Gusts](scenes/brutalist/weathered.vx) keeps the [Gusts](scenes/brutalist/gusts.vx) camera, copper Venus, exposure and Kloofendal sky. The scene defaults to 3840 × 2160, 256 fixed samples per pixel, depth 10 and two workers. Run it separately from the preview queue.

```sh
mkdir -p images/brutalist
./build/vxR -r -scene scenes/brutalist/weathered.vx --accel bvh --seed 271828 --rng path --quiet \
  --out brutalist/weathered-4k.png --stats-out images/brutalist/weathered-4k.json \
  --checkpoint images/brutalist/weathered-4k.vxcp
```

Use the [same executable](#resuming-an-interrupted-still) to resume. The EXR and PNG use the display denoiser. The NPY keeps unfiltered binary64 samples averaged per pixel. For a quick preview use a different output name, omit the checkpoint and add `--res 640x360 --samples 32`.

The chipped stair noses and pier corners are geometry. Concrete staining and aggregate use paired albedo and roughness maps. The sand bed has 31.25 mm sample spacing, with smaller irregularities supplied by the shader. The [generator](tools/brutalist_weather.py) rebuilds this variant from the original Gusts scene and geometry routines. Run `python3 -B tools/brutalist_weather.py` with NumPy only when regenerating the included assets.

For a separate [contact study](tools/brutalist_contact.py), keep the same sky, camera and copper shader. Replace painted tie marks on the main wall and beams with tapered recesses and let three small sand deposits overlap the main bed on steps 4, 5 and 7. The generator writes a separate scene under `images/brutalist/contact/` and leaves the 4K scene and checkpoint unchanged.

```sh
python3 -B tools/brutalist_contact.py
./build/vxR -r -scene images/brutalist/contact/settled.vx --res 640x360 --samples 32 \
  --accel bvh --seed 271828 --rng path --threads 1 --quiet --out brutalist/contact/settled.png
```

### Aging the copper Venus

[Aged Venus](scenes/brutalist/aged.vx) changes a single line in Weathered Gusts. Set `copperPatina = 0.625` on the GGX copper shader. The same generator also writes [a lighter finish](scenes/brutalist/age-54.vx) and [a heavier finish](scenes/brutalist/age-77.vx). Use a separate checkpoint for each scene.

```sh
mkdir -p images/brutalist
./build/vxR -r -scene scenes/brutalist/aged.vx --accel bvh --seed 271828 --rng path --quiet \
  --out brutalist/aged-4k.png --stats-out images/brutalist/aged-4k.json \
  --checkpoint images/brutalist/aged-4k.vxcp
```

Once both renders finish, use the [4K slider](scenes/brutalist/compare.html#copper) for the whole scene or [inspect Venus](scenes/brutalist/compare.html#detail) in matching 864 × 1080 crops. The viewer displays the PNGs and links to each full scene-linear EXR and unfiltered RGB64 array.

`copperPatina` ranges from 0 (default, unchanged) to 1 (strong weathering). Positive values require `conductor = "copper"` and a positive `albedoScale`. The scale, `albedoSeed` and `albedoOctaves` set the local pattern, with streaks along material Y. Use `curvatureStrength` on a mesh to favour buildup in recesses and retain highlights on protruding edges.

Exposed metal retains measured copper Fresnel. As coverage increases, dark oxide and then blue-green verdigris replace part of the metallic area with a rougher dielectric. These pigments use approximate linear RGB values and share one effective GGX roughness with the metal. The control describes an appearance and has no calibration in years.

#### Measured mineral patina

[Measured Venus](scenes/brutalist/measured.vx) adds `patinaSpectrum = "usgs"` to the aged copper shader. The amount stays at 0.625. Omit the spectrum to reproduce the original finish. Both variants use the same copper Fresnel, spatial pattern, surface normals, roughness field, camera and HDR dome.

```sh
mkdir -p images/brutalist
./build/vxR -r -scene scenes/brutalist/measured.vx --accel bvh --seed 271828 --rng path --quiet \
  --out brutalist/measured-4k.png --stats-out images/brutalist/measured-4k.json \
  --checkpoint images/brutalist/measured-4k.vxcp
```

After rendering both aged versions, compare the [full frames](scenes/brutalist/compare.html#measured) or [matching detail crops](scenes/brutalist/compare.html#minerals). The [USGS spectra](data/spectra/README.md#copper-mineral-deposits) give the dark and green deposits their absolute reflectance. The shader treats this as a diffuse return on the converted area. It omits the original pigment brightness modulation and dielectric gloss on that area, so the comparison includes a change in angular response as well as colour. The measured samples represent minerals. The spatial coverage and scattering model are assumptions. The engine integrates the spectra under D65 once and continues tracing in RGB under the selected scene lighting.

#### Sun Court under a concrete roof

[Roof](scenes/brutalist/roof.vx) adds one mesh above Measured Venus. Slabs sit on the existing beams at 10.72 m. The openings admit sunlight onto the stair, a pier and the sand in front of Venus. A deep edge shades the foreground. The [direct control](scenes/brutalist/roof-direct.vx) changes only `rayDepth` from 10 to 0. Use the same HDRI and fixed exposure. The [generator](tools/brutalist_roof.py) rebuilds both scenes and their mesh from `measured.vx`.

```sh
mkdir -p images/brutalist
for name in roof-direct roof
do
  ./build/vxR -r -scene "scenes/brutalist/$name.vx" --accel bvh --seed 271828 --rng path --quiet \
    --out "brutalist/$name-4k.png" --stats-out "images/brutalist/$name-4k.json" \
    --checkpoint "images/brutalist/$name-4k.vxcp"
done
```

Use the slider to compare [open and covered](scenes/brutalist/compare.html#roof), [direct and total light](scenes/brutalist/compare.html#bounce) or [the face and drapery](scenes/brutalist/compare.html#shade). Once all four frames are available, run `python3 -B tools/compare_sun_court.py --save-indirect` with NumPy and Pillow. This subtracts the unfiltered depth-zero RGB64 array from depth ten before display conversion and writes `roof-indirect-4k.npy` and `roof-indirect-4k.png`. The PNG keeps the original exposure and will show sample noise.

Depth zero retains direct sunlight, sky and their specular highlights. The difference includes diffuse and glossy reflections from all surfaces with up to ten additional hits. It cannot separate the contributions of individual objects. Keep both roof runs on identical assets and path-addressed sampling.

#### Ten versus twenty bounces

Use [roof-20.vx](scenes/brutalist/roof-20.vx) and [roof.vx](scenes/brutalist/roof.vx) for a paired depth test. They differ only in `rayDepth`. For timing, run both sequentially with the same executable, no restored pixels and a similar machine load. The following commands keep the earlier `roof-4k` outputs intact.

```sh
mkdir -p images/brutalist
for depth in 20 10
do
  scene=roof
  if [ "$depth" = 20 ]; then scene=roof-20; fi
  out="roof-$depth-4k"
  ./build/vxR -r -scene "scenes/brutalist/$scene.vx" --seed 271828 --rng path --accel bvh --quiet \
    --out "brutalist/$out.png" --stats-out "images/brutalist/$out.json" \
    --checkpoint "images/brutalist/$out.vxcp"
done
python3 -B tools/compare_sun_court.py --depths
```

Compare the [whole frame](scenes/brutalist/compare.html#depth) or [Venus](scenes/brutalist/compare.html#depth-face) at fixed exposure. The script uses NumPy and Pillow. It subtracts the two unfiltered binary64 frames before averaging each region. Gain is relative to depth ten. The separate display comparison counts pixels where any denoised 8-bit PNG channel changed.

#### Fallen Venus

The camera moves closer to the [fallen sculpture](scenes/brutalist/fallen.vx) and focuses near the cheek. The roof, Kloofendal sky, lens prescription, exposure and aged copper with USGS mineral colours carry over from Roof. One drift buries the plinth and a lower bank supports the head. The [control](scenes/brutalist/fallen-bare.vx) keeps both dunes and removes only the loose sand on the copper.

```sh
mkdir -p images/brutalist
for name in fallen fallen-bare
do
  ./build/vxR -r -scene "scenes/brutalist/$name.vx" --threads 3 --accel bvh --seed 271828 --rng path --quiet \
    --out "brutalist/$name-4k.png" --stats-out "images/brutalist/$name-4k.json" \
    --checkpoint "images/brutalist/$name-4k.vxcp"
done
```

Use the [4K slider](scenes/brutalist/compare.html#fallen) to inspect the hip folds and shoulder. The [generator](tools/brutalist_fallen.py) projects the topmost triangles of the [Venus scan](scenes/garden/venus-credit.txt) onto an 8 mm grid. It varies the supply of sand with local shelter and seeded noise, then drains exposed slopes against eight neighbours using a 31° limit. It builds a separate mesh with the same quartz shader as the bed. The deposits can occlude light and reflect it onto the metal.

This static model omits wind transport, sand beneath overhangs and individual grain collisions. Sand that falls off the scan is discarded. To rebuild the supplied scenes and assets, run `python3 -B tools/brutalist_fallen.py` with NumPy. Run `python3 -B tools/test_brutalist_fallen.py` to check projection, pose and drainage without a render.

#### Buried stones and quartz

[Fallen Grit](scenes/brutalist/fallen-grit.vx) starts with [Fallen Venus](scenes/brutalist/fallen.vx), including the sand on the sculpture. It retains the pose, dune shapes, copper patina, optics, exposure and single Kloofendal HDRI. The two changes are the debris on the floor and the finer sand margins on Venus.

The [generator](tools/brutalist_grit.py) favours troughs for the gravel and leaves most crests clear. Each placement samples both triangulated height fields at each transformed vertex. It places 31–74% of the stone's local height range below the bed. Six rounded stone meshes and four angular quartz meshes share geometry across instances. Quartz uses a pale, opaque GGX dielectric with IOR 1.54 and flat facets. It approximates milky chips without tracing refraction across intersecting sand and crystal surfaces.

On Venus, the generator samples the scan every 4 mm, erodes thin layers at several scales and drains the remaining loose material against the same 31° slope limit. Separate 1.6–3.8 mm grains sit on the exposed copper around these patches. Their support points are jittered before projecting onto the scan. This is a static placement model.

The assets are included. Run `python3 -B tools/brutalist_grit.py` with NumPy to regenerate them. Run `python3 -B tools/test_brutalist_grit.py` for geometry checks without starting vxR.

For a matched comparison, use the Fallen Venus settings above with `name=fallen-grit` and keep the original `fallen-4k` files as the control. Once both frames exist, the viewer compares the [whole image](scenes/brutalist/compare.html#grit), [hair and dune](scenes/brutalist/compare.html#grains) and [folds](scenes/brutalist/compare.html#folds). The pair shows both changes together.

#### Translucent quartz

[Fallen Quartz](scenes/brutalist/fallen-quartz.vx) shares all 9,939 placements with [Fallen Grit](scenes/brutalist/fallen-grit.vx). The 321 quartz pieces on the dunes and 1,493 quartz grains on the sculpture use a rough GGX boundary and a subsurface random walk. The chips and supporting sand have [measurement-based optical profiles](data/spectra/README.md#quartz-and-sand). The camera, HDR dome, copper, terrain meshes and other stones stay fixed. The generator writes both scenes together.

Both profiles use one world unit per metre. An explicit `ior` must agree with the RGB reference value 1.542. [Fallen Quartz](scenes/brutalist/fallen-quartz.vx) now sets `spectralTransport = 1` on its `vxCamera`. This replaces the reference index at every quartz boundary with the index at the sampled wavelength. Set it to 0 for the original three-band chip and grey substrate. The following settings select the physical materials in either mode.

- On the chip shader, `subsurfaceOptics = "veinQuartz"` requires `roughBoundary = 1`. The profile uses three bands of crystalline-quartz optical data and calculates scattering from a measured fraction and size of fluid inclusions. The angular distribution comes from a spherical water-inclusion model. Omit the legacy mean free path, anisotropy, density and absorption variations and vein colour. Instance tints no longer set the survival probability of this walk.
- On the supporting dry sand shader, `sandOptics = "quartzQS550"` requires `sandSurfaceTransport = 1`, a positive grain radius and a chip referencing the bed with `subsurfaceSandReturn = 1`. Omit `sandScatterDistance`. The profile replaces both the pigment-based absorption and internal scattering rate. Its single-wavelength fit applies equally to RGB, so the old ochre pigment no longer colours transmission. The nominal grain diameter and spacing are both 0.31 mm.
- Fallen Quartz also sets `sandStain = "limonite"` on the supporting sand. It requires `sandOptics = "quartzQS550"`. Remove just the `sandStain` line for the neutral quartz control. Other scenes keep their original behaviour.
- Optionally set `sandStainMap = "scree-stain.vxh"`, `sandStainOrigin = -7 -5` and `sandStainSize = 12 9` together on a stained bed. Map values are fractions of coated sites in [0, 1], using the same binary64 VXH1 layout as a height field. The first sample is at the minimum world X and Z. Columns increase along X and rows along Z. The renderer interpolates at each grain centre, then tests that site's stable hash. Every return to a grain sees the same coating. The bulk fraction applies outside the rectangle. There is no change to absorption data, coating thickness or random draws.

The [iron stain](data/spectra/README.md#iron-stained-sand) absorbs light along the path through thin coatings on about 42% of quartz grains. Clear cores and air gaps add no stain absorption. RGB mode integrates the accumulated filter under D65 at each exit. Spectral mode applies Beer–Lambert absorption on each coating segment at the path wavelength. The mineral spectrum, stained grain count and sand reflectance come from separate samples.

#### Wavelength-dependent transport

The camera draws one wavelength per sample on a 1 nm grid from 380 through 780 nm. The same selection drives the lens, quartz refraction, Fresnel reflection, internal absorption, scattering distance and direction, sand contacts, chip transfers and every return to air. The [mineral model](data/spectra/quartz-transport.md) includes dispersive quartz, wavelength-dependent Mie scattering in the chips and a fresh sand calibration at 550 nm. The internal sand scattering rate stays fixed across wavelengths. A scalar effective refractive index approximates randomly oriented crystals. Polarization and birefringent splitting remain open.

Each sample projects to linear sRGB with the CIE 1931 observer, D65 and inverse wavelength probability. The seven additive passes and the beauty use the same signed projection and compensated binary64 sums. Low sample counts can show colour noise or negative channels. The output remains RGB. Existing HDR skies and ordinary RGB materials supply a [reconstructed spectrum](data/spectra/quartz-transport.md#sampling-and-colour) for each combined path contribution. A three-channel source cannot identify a unique spectrum.

For partially buried `vxInstance` objects using `roughBoundary = 1`, `subsurfaceBed = "sand drifts"` names one or more opaque supports separated by spaces. Use active `vxHeightField` or non-prototype `vxGeometry` nodes. The rim grains use `"venus deposits"` for the copper and settled sand. Beneath a support's upper surface along world Y, a quartz face cannot sample direct light or the environment. Internal reflections can continue.

Fallen Quartz enables `subsurfaceSandReturn = 1` on the `milkyQuartz` shader. Set it to `0` (the default) to reproduce the absorbing contact with the same translucent chips. The switch requires `roughBoundary = 1`. Only a listed support with a dry GGX sand shader (`sandGrainSize > 0`, no subsurface medium) can return light. When several sand layers cover the same point, the nearest surface above it supplies the material. A point inside the copper or another non-sand support remains absorbing even if sand covers it.

For the earlier [contact controls](source/Subsurface.cpp), remove `sandStain` and both optical profiles, restore IOR 1.54 on both shaders and use `sandGrainSize = 0.0015`. On the chips restore `subsurfaceMeanFreePath = 0.0024`, `subsurfaceAnisotropy = 0.35`, `subsurfaceDensityVariation = 0.38`, `subsurfaceAbsorptionVariation = 0.18`, `subsurfaceScale = 0.28` and `subsurfaceSeed = 407`. In the table the first column belongs to the chip shader. The next three belong to the supporting sand shader. The two lengths use its material coordinates.

| `subsurfaceSandReturn` | `sandSurfaceTransport` | `sandGrainRadius` | `sandScatterDistance` | Buried transmission |
|---|---|---|---|---|
| 0 | 0 | unchanged | unchanged | Absorbed at the support |
| 1 | 0 | 0 | 0 | Local air gap with diffuse and glossy sand reflections at the same point |
| 1 | 0 | 0.00084 | 0.003 | Packed grains with return to the same chip only |
| 1 | 1 | 0.00084 | 0.003 | Earlier connected bed with transport between chips and across the exposed sand surface |

[The packing](source/SandPacking.cpp) generates only the grains along a path. Spherical grains meet at flat bisectors where their volumes would overlap. The remaining space holds air. A buried facet can therefore touch either mineral or air. The exterior index is chosen before the Fresnel test. Two contacting minerals with matching indices transmit straight through. At a pore, the path can refract, reflect or undergo total internal reflection. A return through a different facet resumes the walk just inside that facet.

The radius must be at most 70% of the spacing. The packing uses the shader's seeded sites without its surface coordinate warp. Without `sandOptics`, a positive scattering distance sets the mean free path for isotropic scattering **inside** each sand grain. Zero disables that scattering while retaining the optical interfaces for a positive radius. In this legacy mode the dry sand pigment at the grain centre approximates RGB transmission over one diameter.

`sandSurfaceTransport = 1` requires a positive grain radius. It takes effect on a sand bed referenced by at least one chip with `subsurfaceSandReturn = 1`. Participating chips on that bed must list the same set of supports. A shared BVH checks each flight against the nearest instanced triangle, including opaque gravel. On transmission into another participating chip in the same bed, the walk switches to that chip's material and geometry while retaining its accumulated weight and scattering depth.

At the exposed sand surface, paths can enter or leave through actual mesh triangles. An air pore passes the ray straight through. A mineral surface uses rough dielectric reflection and transmission. This replaces the opaque sand response there so the same energy cannot also contribute a diffuse surface reflection. With the switch off (the default), visible sand retains its original shader.

The bed follows the upper surface along world Y. Overlapping VXH height fields in one support set form a single packed medium when all have translation-only placement, the same tint and the same sand surface shader without albedo or roughness maps. The largest field supplies shared grain and bump coordinates. A buried triangle between two such fields no longer absorbs light. Copper, opaque gravel, open gaps and incompatible beds still block the walk. The model does not resolve cavities under overhangs or light escaping through open side walls.

The [standalone test](tools/test_quartz.cpp) checks the wavelength sampler and sensor, RGB controls, 600,000 spectral chip flights, coating thickness, whole-grain albedo, porosity, all 321 floor chips, a 50 µm gap and the path from the probe tip to a chip. It creates no images. The last four commands optionally reproduce the original two fits, the dispersive substrate fit and a 1.2 million path bed measurement.

```sh
cmake -S . -B build/quartz-check -DCMAKE_BUILD_TYPE=Release
cmake --build build/quartz-check --target vxr_quartz_test -j 3
./build/quartz-check/vxr_quartz_test
./build/quartz-check/vxr_quartz_test --fit-sand
./build/quartz-check/vxr_quartz_test --fit-stain
./build/quartz-check/vxr_quartz_test --fit-spectral-sand
./build/quartz-check/vxr_quartz_test --spectral-bed
```

In path sampling, walk index zero now belongs to the entry direction. Interior steps start at one so the first free flight uses fresh random draws. This changes seeded subsurface results. Use the same updated build for both sides of future comparisons. The [slider](scenes/brutalist/compare.html#quartz) expects `fallen-grit-4k` and `fallen-quartz-4k` files.

#### Heated air above the sand

[Sun Court Heat](scenes/brutalist/heat.vx) keeps the Fallen Venus camera, Kloofendal HDRI, materials and ten bounces. It enables sampled wavelengths and a stationary layer of warm dry air. For a matched control set only `surfaceC = 28`, equal to `ambientC`. For a lower-noise RGB test set `spectralTransport = 0` in **both** scenes. Air then uses a fixed 550 nm index. The original Fallen Venus scene uses RGB and straight rays.

The [field and path notes](docs/heated-air-field.md) explain the temperature assumptions and intersection tolerances. The `vxHeatedAir` node can also be copied into [Fallen Quartz](scenes/brutalist/fallen-quartz.vx). Leave dome MIS on. Only exterior paths bend. Geometry inside glass, quartz and the packed bed keeps its own transport. There is no thermal emission or animated turbulence.

The [numerical checks](tools/test_heated_air.cpp) need the scene meshes but no HDRI. They test ray bending, visibility, dispersion, optical length and the illumination falloff of the actual Sun Court lens without producing an image.

```sh
cmake -S . -B build/quartz-check -DCMAKE_BUILD_TYPE=Release
cmake --build build/quartz-check --target vxr_heat_test vxR -j 2
./build/quartz-check/vxr_heat_test
```

The [4K air comparison](scenes/brutalist/compare.html#heat) and [dune detail](scenes/brutalist/compare.html#heat-sand) use two samples per pixel at fixed exposure. These are quick visibility tests. The camera is well above the hot layer. Most primary paths cross it briefly. Differences also include noise from rays taking different subsequent paths, plus filtering in the PNG and EXR. The comparison script measures the unfiltered RGB64 arrays separately.

```sh
python3 -B tools/compare_sun_court.py --prepare-heat
for run in ambient heated
do
  src=cool10
  if [ "$run" = heated ]; then src=hot10; fi
  base="images/brutalist/heat/$run-4k"
  ./build/quartz-check/vxR -r -scene "images/brutalist/heat/$src.vx" --accel bvh --seed 271828 \
    --threads 2 --rng path --quiet --res 3840x2160 --samples 2 --out "brutalist/heat/$run-4k.png" \
    --stats-out "$base.json" --checkpoint "$base.vxcp"
done
python3 -B tools/compare_sun_court.py --heat
```

#### Sun Court with broken concrete

The [lower view](scenes/brutalist/compare.html#scree) combines heated air, the packed sand bed and translucent quartz with 142 pieces of fallen concrete. The [scene generator](tools/brutalist_scree.py) seats eight large fragments and trails of chips at varying depths in the displaced bed. Four [closed triangle meshes](tools/brutalist_rubble.py) share the worn wall material. One slab breaks across a form-tie hole. The camera, materials and geometry all change in this view. Use the original air pair to isolate temperature.

Run from the repository root after building the renderer. The generator writes the meshes and scene together. `bank` keeps the stairway in the picture. `crest` looks across the dune at grazing incidence. Omit `--rgb` for wavelength sampling. Keep the original `scree-4k` files for comparison.

```sh
mkdir -p images/brutalist/heat
python3 -B tools/brutalist_scree.py --out images/brutalist/heat --view bank --rgb
python3 -B tools/brutalist_scree.py --out build/sun-court --view crest
./build/quartz-check/vxr_heat_test --crest build/sun-court/scree-crest.vx
./build/quartz-check/vxR -r -scene images/brutalist/heat/scree-bank-rgb.vx --accel bvh --seed 271828 \
  --threads 4 --rng path --quiet --res 3840x2160 --samples 2 --out brutalist/heat/scree-test.png \
  --stats-out images/brutalist/heat/scree-test.json --checkpoint images/brutalist/heat/scree-test.vxcp
```

The first run had 58 pixels above 100 in raw linear Y. Together they accounted for 24.94% of summed Y. This diagnostic threshold is in scene units. Nothing was clipped in the raw array. Avoid judging exposure or convergence from the two-sample mean. The [probe study](docs/specialty-lenses.md#a-sunlit-quartz-grain-on-venus) shows a much smaller portion of this scene with wavelength sampling.

Open the [4K comparison](scenes/brutalist/compare.html#paths) and drag across the dune below Venus. The menu also offers a [matched two-sample test](scenes/brutalist/compare.html#path-control) and a [crop around the brightest pixel](scenes/brutalist/compare.html#path-sand). The [58-pixel investigation](docs/scree-paths.md) includes the path replay commands, raw RGB64 inspector and independent checks at 2,048 samples per selected pixel. Rendered images and the generated inspector stay local under `images/brutalist/heat/`.

For the foreground, compare [the sand junction at six samples on both sides](scenes/brutalist/compare.html#bed-line) and [the full image at six and twelve samples](scenes/brutalist/compare.html#bed). The [sand study](docs/sand-bed.md) separates the change in geometry handling from rare sunlight in the shade. Run `python3 -B tools/compare_sand_bed.py` with the three matching frames to build the offline RGB64 inspector. It opens at pixel (1648, 1550).

### Photographing Fallen Venus

The [contact sheet](scenes/brutalist/drift.html) follows the same light around the fallen copper figure. The Garden 44i records the wide views. The longer Court 178i uses a 24 mm internal stop and several film widths. The camera traces each view through its own pupil. These are separate framings with physical focus settings. Each picture links to its scene, preview, denoised EXR and unfiltered RGB64 array.

The [drift generator](tools/brutalist_drift.py) reads the earlier bank composition and checks the placement and pigment of each retained stone against its original seed stream. It preserves the source scene. The new version uses fractional tints and a binary64 map of limonite coverage over a 12 × 9 m patch. The distribution follows shallow troughs and the shelter of protruding rubble. It models a possible mineral mixture, without measured local concentrations or a wind simulation.

Thin [deposits](tools/brutalist_caps.py) settle on five shallow slab tops. Their boundaries extend into the supporting concrete. These small patches use the dry quartz surface shader, like the deposits on Venus. The underlying dunes use the packed grain solver.

```sh
python3 -B tools/brutalist_drift.py
./build/vxR --queue queues/brutalist-drift.queue --resume --threads 2 --accel bvh --seed 271828 --rng path --quiet
```

The [queue](queues/brutalist-drift.queue) renders six 512 × 288 studies and then the 3840 × 2160 view from the foot of the statue. The four-sample previews are for composition. The eight-sample 4K photograph also has a resumable checkpoint. The generator writes additional camera trials alongside the selected scenes under `images/brutalist/heat/`.

With the generated scenes in place, run the [six remaining views in 4K](queues/brutalist-drift-4k.queue). The Wrangler starts with the [Venus close-up](scenes/brutalist/drift.html#brow) at 32 samples per pixel, then renders the other five at 16 each. Each job uses eight render threads and runs on its own.

```sh
./build/vxR --queue queues/brutalist-drift-4k.queue --resume
```

Repeat that command with the same build and unchanged inputs to resume. Each view has a separate checkpoint. The `scree-drift-<view>-4k` files preserve the original previews and the finished `glimpse` photograph. Reload the contact sheet to see completed views in 4K alongside any remaining previews.

## Glass microfractures

`vxFractureCloud` reads the vertices of an ASCII PLY. Faces, when present, supply a shading normal for each kept point. Each kept point becomes a bounding sphere of `radius`. `minDistance` drops points that would sit closer than that spacing, so the laser dots stay separate. When `hostRadius` is set, the importer centers the cloud on `hostCenter` and scales it to `hostFill` of that radius, then discards any sphere that would poke out of the host.

With `microfracture = 1`, each bound encloses twelve finite disks with deterministic orientations. A ray can miss all of them. Disk intersections use their own normals. The PLY normals do not shade a fictitious solid surface. The ray carries the host index and the fracture shader sets the gap index (`ior = 1` by default). Use a real closed host with `--split-glass`. Changing `hostRadius` on the cloud only changes the fit.

For each polarization the two parallel gap interfaces return `2F/(1+F)` after summing incoherent internal reflections. The remaining energy travels forward in the host. At total internal reflection all energy reflects. Traced rays can reach other cracks, area emitters, nearby geometry and the HDR sky through the glass. Use visible emitters for glints. Ideal point lights have no area for a mirror ray to intersect. Straight shadow rays still skip the cloud and any host marked `shadowTransmit = 1`.

Compare the [daylight sphere](scenes/glass_fracture_test.vx) with the [studio study](scenes/glass_studio.vx) or the [Garden glass scene](scenes/garden_glass.vx). The studio uses larger sites, a dark backdrop and two side panels. The [three-panel portrait](scenes/glass_luminous.vx) increases the population from 7,032 to 8,226 sites and the bound radius from 0.0035 to 0.0043. These close-ups require the local rabbit scan and Pretoria panorama. Keep denoising off when checking individual facets.

~~~sh
./build/vxR -r -scene scenes/glass_studio.vx --accel bvh --seed 271828 --split-glass --start-frame 88 --frame-count 1 --res 3840x2160 --samples 96 --threads 16 --no-denoise --out garden_glass/studioAfter96.png
python3 -B tools/test_fractures.py
~~~

### Layered engraving in a polished sphere

On a `vxSphere`, `glassAbsorption = 0.065 0.019 0.012` enables polished dielectric transport. These are illustrative linear RGB absorption coefficients in inverse scene units. Use `0 0 0` for clear glass without bulk loss. Omit the attribute to retain the legacy material. The new boundary takes the non-GGX shader's refractive indices and replaces its color and lobe controls with Snell refraction, unpolarized dielectric Fresnel and total internal reflection. Camera-path transmission carries the squared incident-to-transmitted index ratio, which cancels across a complete traversal. Each interior segment of length `d` contributes `exp(-glassAbsorption * d)`, including segments between cracks. A reflection outside the glass sees no bulk tint.

Leave `shadowTransmit` off. Straight shadow rays stop at the boundary. Indirect paths from the receiver can reach the panels through the sphere, concentrating light onto the base. With `--split-glass` the first three path levels can trace both branches. Later events sample one branch with its Fresnel probability. Keep the camera in air. The renderer tracks a single current dielectric. Nested or overlapping solids, a camera inside glass and refracted direct lighting from point sources are unsupported.

The same `glassAbsorption` attribute works on `vxGeometry` solids. Supply a closed, outward-wound PLY with nondegenerate triangles. The importer checks positive signed volume and opposite edge pairs, including across coincident seams. It does not check for self-intersections. Refraction uses geometric facet normals even when the PLY contains vertex normals. Omit `smoothAngle`, `shadowTransmit` and emission. For instanced glass, put the dielectric shader and absorption on the prototype. Each placement inherits both. Path lengths are measured in world space, so scaling up a placement increases absorption.

The [laser site planner](tools/engrave_glass.py) projects the closed bunny triangles from six axial views and one oblique view. It keeps the visible surface samples, gives more weight to the presentation side, snaps depth to focus planes and enforces minimum spacing within each plane. The plane separation equals the minimum pitch. The engraved oval sits one pitch below the body cutoff. Its dots and double rim lie in a single plane. Both clouds rotate together after planning. No opaque surface or light source is added inside the glass.

The default pitch is 0.0042 scene units. Each bunny cluster fits inside a radius of 0.47 pitch and each ground cluster inside 0.40 pitch. This is a rendering approximation of [multi-view engraving](https://3dcrystal.com/blog/post/how-360-point-cloud-engraving-works-in-subsurface-laser-engraving) with [separation between damage sites](https://patents.google.com/patent/EP3119728A1/en). The parameters are artistic choices. The planner does not calculate a machine's focal compensation or pulse energy.

From the checkout root with NumPy and the Pretoria panorama available, generate the files and render the comparisons. The first render keeps the old vertex cloud and lighting. The [queue](queues/engraving.queue) renders the new engraving in the same light at 128 samples and depth 16, then a warm and cool panel study at 256 samples and depth 32. The original plate uses `scenes/glass_luminous.vx` with the same frame, seed and 128-sample settings.

~~~sh
python3 -B tools/engrave_glass.py
python3 -B tools/test_engrave_glass.py
./build/vxR -r -scene images/garden_glass/engraved-glass.vx --accel bvh --seed 271828 --split-glass --start-frame 88 --frame-count 1 --res 3840x2160 --samples 128 --threads 16 --no-denoise --out garden_glass/glassTransmission128.png --stats-out images/garden_glass/glassTransmission128.json
./build/vxR --queue queues/engraving.queue --res 3840x2160 --threads 16 --accel bvh
~~~

### Daylight Garden engraving

Six [saved Garden scenes](scenes/garden_glass/) can be rendered directly with `-scene`. The four engraving comparisons are `court-control.vx`, `court-selective.vx`, `lens-control.vx` and `lens-selective.vx`. The mineral studies are [Quartz](scenes/garden_glass/quartz.vx) and [Quartz with the tiger closer to the camera](scenes/garden_glass/quartz-forward-1.05.vx). The engraving clouds, raven seat and gemstone meshes are included. Supply `dancing_faun_low.ply`, `lucyTop_2.ply`, `raven_skull.ply` and `tiger_snake.ply` in `geometry/`, and `../../HDRI/pretoria_gardens_4k.exr` relative to the checkout root. The generators below write separate working copies in `images/garden_glass/` for the render queue.

The [Garden generator](tools/garden_crystal.py) keeps the original Garden Silk sphere at (−1.30, 0.1435, −1.66), radius 0.6525. The wax bunny stays on its pedestal. A slim basalt backplate behind the sphere reduces the bright background visible through the engraving. The only light is `pretoria_gardens_4k.exr` at yaw 132°, gain 0.78, without light clamping. Three extra sprays of leaves cast real shadows. This scene omits the ground mist.

The [comparison viewer](scenes/garden/engraving.html#garden) offers the wide shot at 192 samples per pixel and a [longer lens](scenes/garden/engraving.html#detail) from the same position at 256 samples. Both use depth 16 and seed 271828. Only the wide pair uses display denoising. Each view links the PNG, linear float32 EXR and unprocessed float64 NPY. The renders are local files.

The baseline and selective versions share 20,439 sites in the same order, preserving their microfacet orientations. The selective pass clears 78 sites in the recesses and adds 1,555 around the lids and muzzle. The masks are specific to the fitted bunny scan. Candidates come from the surface and two shallow layers along inward normals. Spacing is enforced across all passes. Both engravings have the same 4,383-site planar oval. The separate studio generator accepts `--face-pair` for a single surface pass.

The blue stone stands use varying GGX roughness and albedo. A carved jade figure uses heterogeneous subsurface scattering. Six amethyst points and the amber pebble use closed refractive meshes with RGB absorption. These are illustrative material settings without measured gemstone spectra or dispersion.

Run from the repository root with NumPy, the [Garden meshes](#carving-the-voxel-tiger), [rabbit scan](scenes/lunar_court/rabbit_closed.ply) and Pretoria panorama installed. The first command prepares Garden Silk and its support geometry. Skip it if those files already exist.

~~~sh
python3 -B tools/garden_tiger.py
python3 -B tools/garden_crystal.py
python3 -B tools/test_engrave_glass.py
python3 -B tools/test_fractures.py
./build/vxR --queue queues/garden_crystal.queue --res 3840x2160 --threads 16 --accel bvh
~~~

### Rose quartz and amber

The [second Garden](tools/garden_quartz.py) reads the selective wide scene, scales the carved tiger and the raven together and places six copies of one closed amber mesh on the floor. Prepare the Daylight Garden first. This variation writes a separate scene and image.

~~~sh
python3 -B tools/garden_quartz.py
./build/vxR -r -scene images/garden_glass/quartz.vx --res 3840x2160 --samples 192 --threads 16 --accel bvh --split-glass --seed 271828 --out garden_glass/quartz-4k.png --stats-out images/garden_glass/quartz-4k.json
~~~

For the closer tiger placement, run `python3 -B tools/garden_quartz.py --tiger-forward 1.05`. This writes `images/garden_glass/quartz-forward-1.05.vx`. It translates the tiger grid, cuts, raven and pedestal along negative Z while preserving the camera and all other placements. Use `quartz-forward-1.05` in place of `quartz` in the render command above to keep both versions.

`subsurfaceVeinColor` supplies the single-scattering albedo at a vein centre, using the scene's 0–255 RGB convention. Set a positive `subsurfaceMeanFreePath` and `subsurfaceVeinWidth`. The renderer interpolates the pigment at each accepted scattering event using the same field that modulates density and absorption. With `subsurfaceDensityVariation = 0.85`, extinction at the vein centre is 15% of the surrounding value, so light travels farther between collisions. The pink inclusions are an artistic approximation of quartz in blue stone.

### Garden light paths

[Compare the crystal at 4K](scenes/garden/paths.html). The [Open Garden](scenes/garden_glass/quartz-forward-1.05.vx) keeps a single carved 224³ tiger grid and its inset raven. The remaining platforms, screen grids and foreground urn are gone. A solid onyx support carries the rear sculpture. The lowered fence ends behind the bronze head. The [generator](tools/garden_open.py) keeps the same layout across the quartz, sand and physical camera views.

The viewer reads local outputs from `images/garden_paths/open/`. Earlier studies have a different composition and live outside this folder. The [queue](queues/garden_paths.queue) runs the two 192-sample controls and the 512-sample view with 4,096 samples in a 672 × 672 crystal window. All three share a camera, sky, exposure and seed. The unfiltered 2,048-sample reference uses a separate seed. Keep the same executable to resume a partial frame.

~~~sh
mkdir -p images/garden_paths/open
./build/vxR --queue queues/garden_paths.queue --res 3840x2160 --seed 271828 --threads 2 --accel bvh --split-glass --resume
./build/vxR -r -scene scenes/garden_glass/quartz-forward-1.05.vx --res 3840x2160 --samples 2048 --seed 314159 --threads 2 --accel bvh --split-glass --no-denoise --out garden_paths/open/reference-2048-4k.png --stats-out images/garden_paths/open/reference-2048-4k.json --checkpoint images/garden_paths/open/reference-2048-4k.vxcp
python3 -B tools/compare_light_paths.py --hero images/garden_paths/open/garden-crystal-4k
~~~

For a still named `shot.png`, `shot.npy` remains the original unfiltered estimator. Each `shot.<layer>.npy` stores one additive contribution to it. Each file is scene-linear RGB64, about 190 MiB at 4K. A sample can contribute to multiple layers. The split uses the evaluated terms of the BRDF with their existing mixture weights, even when only one lobe supplied the ray. Secondary lighting stays with the event that the camera sees.

| Layer | Contribution |
| --- | --- |
| diffuse | Surface diffuse response, including indirect illumination |
| specular | Glossy and mirror response, including the outer reflection on glass |
| transmission | Light carried through a dielectric, with its Fresnel, index and absorption factors |
| engraving | During the first polished-solid traversal, light returned by a reflection at a microscopic gap. A ray passing straight through the gap can still contribute to transmission. |
| subsurface | Light returning through the body of a scattering material |
| emission | Direct views of lights, luminous surfaces and the visible sky |
| volume | Camera-segment in-scattering. Extinction stays on the light it attenuates. |

With `--no-denoise`, `shot.reconstructed.npy` is the compensated sum of the raw layers. With filtering, that file contains the recombined result used for the EXR and display. OIDN filters separate float32 copies of active layers with shared first-hit guides. Direct emission stays raw. For specular, transmission and engraving, a relative standard error estimate across whole camera samples blends well-supported detail back in. The blend reaches half at 8% for reflection and transmission and 18% for engraving, starting at eight samples. This is a reconstruction heuristic, especially with adaptive sampling. Accumulation, layer storage and the final sum use binary64. The filter can suppress isolated glints. Keep the raw files for measurements. EXR-only dollies still write only EXRs.

The detail window receives exactly N samples per pixel, including when the rest of the image uses adaptive sampling. N must exceed the base budget and the window must fit inside the frame. The original raster coordinates and pixel seeds are preserved. Leave space around the subject for the spatial filter. The queue tracks both options and checks the layer files on resume.

Run `python3 -B tools/test_light_paths.py build/vxR` for small synthetic controls. The 4K comparison script requires NumPy and a C++17 compiler. It verifies the two matched masters, saves a separate `.raw-sum.npy` for each set of layers, checks the EXR luminance against the export arrays and measures linear luminance errors against the raw reference. The reference contains sampling noise. The final crystal window has twice its sample count.

### Dry quartz and a physical triplet

[Compare the Garden studies](scenes/garden/paths.html). Switch from **Separated** to **Sand · thin lens** for the material change, then from **Sand · thin lens** to **Sand · triplet** for the optics. The [queue](queues/garden_sand.queue) runs the sand scenes sequentially. CPU denoising uses the render thread budget too.

~~~sh
python3 -B tools/garden_optics.py
./build/vxR --queue queues/garden_sand.queue --resume --res 3840x2160 --samples 192 --seed 271828 --threads 2 --accel bvh --split-glass --light-paths
~~~

The [sand sculpture](scenes/garden_glass/quartz-sand.vx) uses a dielectric GGX material. Positive `sandGrainSize` sets the spacing of cells in object coordinates. `sandQuartzFraction` controls the fraction of pale, angular grains, `sandRelief` controls normal tilt and seam contrast, and `sandSeed` fixes the packing. Both fractions range from 0 to 1. The Garden uses 0.00041, 0.42, 0.43 and 319 respectively. Its mesh transform scales the spacing by about 12.47.

One 3D field drives pigment, facet orientation and GGX roughness. The quartz glints use dielectric Fresnel and real illumination. The dry body uses rough diffuse shading. This surface approximation leaves the silhouette unchanged and omits refraction between individual grains. The colours and grain distribution are artistic choices.

The [triplet scene](scenes/garden_glass/quartz-triplet.vx) selects `lensModel = "triplet"` on the camera. The [prescription](source/TripletLens.cpp) is a prototype with three spherical elements in air and a rear stop. Its effective focal length is 44.56 mm. The existing aperture angles set the gate proportions. The sensor width and prescription replace the usual `focalLength` and `lensSize` controls.

| Camera field | Garden setting | Meaning |
| --- | ---: | --- |
| `lensMmPerUnit` | 85 | Millimetres per scene unit, including focus distance from the rear vertex |
| `sensorWidthMM` | 46.22 | Physical gate width chosen to match the original central framing |
| `stopDiameterMM` | 3 | Diameter of the circle through the aperture vertices |
| `apertureBlades` | 7 | 3–64 blades, or 0 for a circular stop |
| `bladeCurvature` | 0 | Circumradius divided by blade arc radius. 0 gives straight edges, 1 a circular opening. |
| `bladeRotation` | 12 | Rotation in degrees |
| `sensorGain` | 423.35 | Fixed gain chosen for approximately unit on-axis response at the Garden focus |

Focus moves the film plane using the paraxial matrix. Individual samples follow Snell refraction and Fresnel transmission through six spherical faces. The sensor integrates projected solid angle with a cosine-to-the-fourth factor. A ray stopped by the barrel or total internal reflection contributes zero and stays in the sample count. Stats report `lens_blocked`. At fixed gain, halving the diameter quarters the on-axis pupil weight. The common RGB path omits dispersion, diffraction, coatings and ghost reflections. UV footprints use a paraxial approximation. Temporal reprojection currently needs an undistorted camera.

The [camera study generator](tools/garden_optics.py) writes two variants beside the local renders. The smaller stop in the viewer keeps the seven blades straight and multiplies gain by (3/2)². The close portrait moves the camera and uses seven curved blades. Its 4.3 mm aperture and focus are chosen to show the grain texture across the rabbit's face. Treat this view as a separate composition.

~~~sh
python3 -B tools/garden_optics.py
./build/vxR -r -scene images/garden_paths/triplet-2mm.vx --res 3840x2160 --samples 192 --seed 271828 --threads 2 --accel bvh --split-glass --light-paths --out garden_paths/triplet-2mm-4k.png --stats-out images/garden_paths/triplet-2mm-4k.json
./build/vxR -r -scene images/garden_paths/triplet-2mm-box.vx --res 3840x2160 --samples 192 --seed 271828 --threads 1 --accel bvh --split-glass --light-paths --out garden_paths/triplet-2mm-box-4k.png --stats-out images/garden_paths/triplet-2mm-box-4k.json
./build/vxR -r -scene images/garden_paths/portrait-quartz.vx --res 3840x2160 --samples 192 --seed 271828 --threads 2 --accel bvh --split-glass --light-paths --out garden_paths/quartz-portrait-4k.png --stats-out images/garden_paths/quartz-portrait-4k.json
~~~

### Specialty compound lenses

Three [original optical designs](data/lenses/README.md) trace rays through spherical, planar and cylindrical glass surfaces. They use the physical camera's `lensMmPerUnit`, `focusDistance`, blade settings, gate width, stop diameter and fixed gain. Omit `lensFile`, `stopZMM` and `pupilSampling`. These designs have a rear stop. Set `spectralTransport = 0` for a 587.5618 nm lens control and RGB scene paths. The default for these three cameras is 1. Older cameras keep their RGB default and older prescription files retain their fixed glass indices.

| `lensModel` | Default gate / stop | Default gain | Optical behavior |
|---|---|---:|---|
| `"anamorphic"` | 24 / 3 mm | 545 | Movable cylindrical doublets. The captured image stays squeezed. The central Garden measurement suggests about 1.37× horizontal expansion for viewing. |
| `"splitDiopter"` | 24 / 3 mm | 423 | Set the far focus normally. `splitPower` sets 0 < power ≤ 10 dioptres, default 1. `splitOffsetMM` moves the edge within ±13 mm and `splitRotation` rotates its normal in degrees. |
| `"probe"` | 6 / 1.4 mm | 4500 | A 215.17 mm relay and macro objective. The chip study uses 242 mm from the rear stop, leaving 26.83 mm in front of the lens. |

For these models `lensGhosts = 1` samples direct and two-reflection paths, including the additional distances through glass. It defaults to 0. Surfaces are uncoated. Higher orders, diffraction and sensor reflections remain outside the model. No streaks or extra glow are painted onto the image.

The [non-image lens tests and scene generator](docs/specialty-lenses.md) use the Garden's rabbit and tiger opening, then two chips in Fallen Quartz. From the repository root, the following commands check focus, defocus, field transmission, dispersion and ghost energy. The last command also writes three complete camera variants to a fresh directory with a two-worker limit. It does not start the renderer.

```sh
cmake -S . -B build/quartz-check -DCMAKE_BUILD_TYPE=Release
cmake --build build/quartz-check --target vxr_specialty_test -j 2
./build/quartz-check/vxr_specialty_test --write-scenes build/lens-studies
```

### Spherical lens files

Set `lensModel = "spherical"` and `lensFile = "objective.lens"` on a camera to trace a user-supplied prescription. The path is relative to the scene. The [original triplet](data/lenses/triplet.lens) is equivalent to `lensModel = "triplet"`. [Garden 44](data/lenses/garden-44.lens) adds a fourth element to reduce the spread of off-axis rays. Both are original designs with constant RGB indices. Neither is a measured commercial lens.

The file lists one surface per line in order from film to subject. Blank lines and comments starting with `#` are allowed. Four space-separated numbers describe each surface.

| Column | Meaning |
| --- | --- |
| Vertex Z | Absolute position along the optical axis in millimetres, starting at or beyond the rear stop at zero |
| Signed radius | Millimetres, positive for a centre toward the subject, negative toward the sensor, zero for a plane |
| Refractive index | Medium immediately after the surface, starting in air and returning to 1 at the end |
| Clear diameter | Full usable diameter of the surface in millimetres |

Vertices must advance and adjacent surfaces must stay apart over their common aperture. A curved face must have an absolute radius larger than its clear semidiameter. Keep the first surface ahead of the stop, allowing contact at the vertex. The renderer checks focus and rejects rays that miss an opening or undergo total internal reflection. A queued render depends on the contents of its lens file.

Compare each four-element view in the [viewer](scenes/garden/paths.html) with its matching triplet. The straight-bladed 3 mm pair uses legacy pixel sampling. The 2 mm pair use the [box filter](#pixel-sampling). Each comparison holds the 7-blade rear stop, focus, camera pose, light, materials and 192-sample budget fixed. The four-element camera uses a 46.2261 mm gate to match paraxial framing. The gain compensates for the difference in sensor distance and normal-incidence transmission. That transmission falls from 68.94% to 56.91% with the additional interfaces and higher indices. Compare off-axis falloff at matched central exposure. The model omits coatings.

~~~sh
python3 -B tools/garden_optics.py
./build/vxR --queue queues/garden_optics.queue --res 3840x2160 --samples 192 --seed 271828 --threads 1 --accel bvh --split-glass --light-paths --resume
python3 -B tools/test_lens.py
~~~

The [focus test](tools/test_lens.py) images five luminous disks at the Garden focus distance. Both lenses use the same 3 mm aperture and full-pixel sampling. The 0.34 mm disks are finite, so their size and pixel integration both contribute to the measured spread. `images/optics/focus.json` records centroid, luminance sum, RMS radius and diameter enclosing 80% of the light. Recheck the original raw files with `--measure-only`.

### Internal iris

`stopZMM` on a physical camera moves the iris into an air gap measured from the rear sampling plane. The default zero preserves the original rear stop. A positive position must clear the full extent of the adjacent spherical faces. Garden 44 has room at 5.54 mm, between the second and third elements. The zero-thickness blades clip the actual refracted ray at this plane. Diameter, rotation, blade count and curvature still describe the physical opening.

`pupilSampling = "guided"` combines a disk estimated from first-order optics with an unrestricted sample of the projected rear surface. Both densities enter the weight where the disks overlap. A missed opening contributes zero. `pupilSampling = "full"` selects the slower uniform control for internal stops. Refocusing updates the disk position and radius. Neither proposal changes the physical stop.

The [iris queue](queues/garden_iris.queue) compares seven curved blades at 3 mm with full-pixel integration. Gain changes from 449.5444 to 420.9494 to match predicted axial exposure as the pupil magnification changes. Use the same gain in both cameras to study the physical exposure change.

[Garden 44i](data/lenses/garden-44i.lens) is a second four-element prescription designed for this internal iris. Its effective focal length is 44.568 mm. The eight spherical radii and axial distances were fitted to reduce ray spread across the field while keeping the original glass indices. This version uses a 46.2193 mm gate and gain 523.5717. Compare it with the original internal-stop view to see the effect of the new surfaces. The final pair in the queue closes Garden 44i to 2 mm. Focus moves from 10.1884 to 8.55 units with the gate and camera fixed. The gain compensates for the change of film distance, so a small change in framing from focus breathing remains visible. The [target test](tools/test_lens.py) records the spot radii and centroid positions for all three cameras in `images/optics/iris/iris.json`.

~~~sh
python3 -B tools/garden_optics.py
./build/vxR --queue queues/garden_iris.queue --res 3840x2160 --samples 192 --seed 271828 --threads 2 --accel bvh --split-glass --light-paths --resume
python3 -B tools/test_lens.py --iris --out images/optics/iris
~~~

### Aperture calibration

Each curved blade follows a circular arc between consecutive vertices. Samples stretch radially from a uniform polygon onto this opening. Their area weights include the square of the local stretch. Rounding the blades increases the opening at fixed vertex diameter. Keep the gain constant to measure that difference.

Run `python3 -B tools/test_bokeh.py` for two sequential, unfiltered 4K exposures using two workers. Five identical luminous disks, 6.12 mm across, sit 1,700 mm from the rear vertex. Focus is at 221 mm. The five-blade stop has a 5.6 mm vertex diameter. The second exposure increases blade curvature from 0 to 0.8. These finite disks give slightly broader highlights than point sources.

The [test](tools/test_bokeh.py) takes 2,048 samples per pixel across the strip containing the lights and four elsewhere. It checks for spill beyond that strip and measures integrated linear luminance, centroid and the diameter containing 80% of the light in the raw RGB64 frames. `images/optics/bokeh.json` records the results. Use `--measure-only` to check existing renders. The area ratio is a geometric control. Angle-dependent transmission and aberrations can also change the energy recorded on the sensor.

### Spotlight units and colour

`vxSpotLight` uses inner and outer **half-angles** in degrees (defaults 20° and 35°). Both spots on axis and `vxPointLight` use `intensity / distance²` on surfaces and in fog. The penumbra interpolates smoothly between cone cosines. Widening the cone at constant axial intensity increases total output. A spot is a point source, so use a finite area light for visible reflections and soft source shadows.

`vxDirectLight` has no distance falloff. A rectangular `vxAreaLight` contributes according to its projected solid angle, including the distance term once. For these four sources a Lambert surface multiplies incident energy by albedo and the receiving cosine divided by π. GGX uses its own projected BRDF. Older scenes may need retuning, especially distant point and spot sources and legacy diffuse materials. These corrections leave the HDR dome unchanged. The older sphere and analytic sun samplers still use separate approximations.

Optional `temperature` integrates a tungsten-weighted Planck spectrum in the visible range, then normalizes the resulting linear RGB luminance. An explicit `color` multiplies that tint. Use white for the unmodified temperature colour. Intensity is a separate relative control. Cool settings are colour approximations, without a calibrated daylight spectrum or a physically specified lamp.

## Incandescent Garden

The [night study](tools/garden_incandescent.py) keeps the 30,000-stone Garden camera and geometry. The porcelain rabbit is the only source. The generator removes the sky, dome and fog, writes a dark control in `off.vx` and a diffuse emitter in `uniform.vx`, then adds a thin absorbing skin for `bunny.vx`. These shots need the same local PLY files as the stress study below. They need no HDR panorama.

```
python3 -B tools/garden_incandescent.py
./build/vxR -r -scene images/incandescent/bunny.vx --res 3840x2160 --samples 192 --threads 16 --accel bvh --split-glass --seed 271828 --quiet --out incandescent/bunny-4k.png --stats-out images/incandescent/bunny-4k.json
python3 -B tools/check_mesh_emission.py --exe ./build/vxR
```

Open [Bunny light](scenes/garden/instances.html?study=night) in the local Garden viewer after rendering the night study and the [daylight stress study](#geometry-instancing). The camera and object placements match. The daylight shot uses wax, fog and the Pretoria sky. For a strict check of the light source, render `images/incandescent/off.vx` instead. Its raw RGB channels should all be zero.

On a standalone `vxGeometry`, add these optional fields to the mesh node.

```
    emission = 14.5 8 3.9
    emissionOpticalDepth = 1.5 2.05 2.65
```

`emission` is outgoing linear RGB radiance at normal incidence, independent of the reflective surface color. Values can exceed one. The transformed triangle winding defines the emitting side. A zero or omitted optical depth gives constant radiance over the front hemisphere. For each positive channel depth τ, a thin, locally planar absorbing layer with matched refractive index multiplies radiance by exp(−τ(1/μ − 1)), where μ is the cosine with the outward shading normal. This models a warm glow in RGB. Temperature, heat transport and a blackbody spectrum are outside the model.

GGX uses multiple importance sampling between material directions and uniform points over the combined world area of all emitting triangles. The shadow ray must reach the sampled triangle first. Only the emitted term competes with the area sample. Reflected light keeps its full path weight. `--no-mis` uses material directions alone. Legacy reflection, refraction and GI see emission on a hit. Mesh sources do not yet illuminate fog directly or support instancing.

### A luminous interior

For a soft, glowing solid, use the following fields on a closed, outward-wound `vxGeometry`. Leave out `emissionOpticalDepth` to keep the silhouette luminous.

~~~
    emission = 0.93 0.15 0.018
    interiorEmission = 6.5 4.4 2.58
    emissionMeanFreePath = 0.28
    emissionCurvatureScale = 0.14
~~~

`emission` supplies a constant radiance floor. For an interior chord of length d, the additional radiance is `interiorEmission × (1 − exp(−d / emissionMeanFreePath))`. The length is in world units. A diffuse outer layer redistributes the incident light over the outward hemisphere. At load time the renderer integrates 128 deterministic cosine-weighted directions per triangle, then averages by area at shared vertices. The optional positive `emissionCurvatureScale` varies transmission over ridges and hollows. Camera rays, reflected and refracted rays and direct light samples all interpolate the same field. This approximation assumes homogeneous emission and absorption inside the solid. It omits internal scattering and heat diffusion.

The generator [repairs three overlapping underside caps](tools/bunny_cap.py) in a separate copy of the bunny. It keeps the source scan intact. Use `soft-off.vx` for the dark control with the same repaired geometry.

On `vxRenderSettings`, `meshLightSamples = 4` draws one light sample in each of four equal-area strata per GGX hit. The default is one. Increasing this count helps resolve soft shadows. Increasing `rayDepth` allows longer chains of reflections and transmissions. The small upright image of the bunny in the crystal takes four interfaces, including two internal reflections. The study keeps the Garden's existing fixed-coefficient glass and uses the same seed and sample budget at every depth.

~~~sh
python3 -B tools/garden_incandescent.py
for shot in bunny-soft bunny-depth8 bunny-depth12
do
    ./build/vxR -r -scene "images/incandescent/$shot.vx" --res 3840x2160 --samples 192 --threads 16 --accel bvh --split-glass --seed 271828 --quiet --out "incandescent/$shot-4k.png" --stats-out "images/incandescent/$shot-4k.json"
done
python3 -B tools/compare_incandescent.py images/incandescent/bunny-{soft,depth8,depth12}-4k.npy
~~~

The [porcelain comparison](scenes/garden/instances.html?study=porcelain) changes the emitting material. The [bounce comparison](scenes/garden/instances.html?study=depth) keeps it fixed. The NumPy tool checks the renderer statistics and reports linear luminance in fixed image windows before denoising and display conversion. Choose the first argument as the reference. The PNG is for display, the EXR holds linear 32-bit channels and the unfiltered NPY holds binary64 RGB.

For a separate lighting experiment, compare `card.vx` with `bunny-depth8.vx`. A matte white panel outside the left edge of the frame reflects the rabbit's light into the foreground. It has no emission. To try these studies quickly, use `--res 640x360 --samples 48` and distinct output names.

### Directional emission

To redistribute a fixed amount of emitted light, add one angular setting to a mesh with `emission`. These two settings preserve the cosine-weighted hemispherical average of each RGB channel at each point. Radiance along a particular ray can change. A camera, a reflected ray and a point receiving light from the mesh all use the same directional law. The geometric triangle normal still controls visibility and the area-to-solid-angle conversion.

* `emissionFacing = 0.86 0.77 0.99` gives the [yellow-edge study](scenes/garden/instances.html?study=facing). For a flat face the gain is `1 + strength × (2μ² − 1)`, where μ is the nonnegative cosine between the outward shading normal and the outgoing ray. The three strengths range from zero to one. Blue falls off fastest here. On smooth meshes the renderer subtracts the correct projected mean of μ², `(1 + ns·ng)² / 8`, before scaling the contrast.
* `emissionLayer = 3200 2200 0.8` models a hot interior seen through a cooler, emitting and absorbing skin. The inputs are core temperature in kelvin, skin temperature in kelvin and grey optical depth along the normal. Both temperatures must project into positive linear RGB, the core must be at least as hot as the skin and depth must be positive. Equal temperatures leave emission unchanged.

The [layer calculation](source/ThermalLayer.cpp) integrates [Planck radiance](https://www.pbr-book.org/4ed/Radiometry%2C_Spectra%2C_and_Color/Light_Emission) against the [CIE 1931 observer](data/spectra/README.md) at 1 nm intervals from 380 to 780 nm, without D65 illumination. For each wavelength, the [constant-source solution](https://nexsci.caltech.edu/workshop/2023/molliere_radiative_transfer_corrected.pdf#page=12) is `Bskin + (Bcore − Bskin) × exp(−τ / μ)`. This assumes a locally flat, non-scattering layer and ignores refraction at its boundary. As μ approaches zero, the skin retains its own glow. The renderer normalizes the resulting angular shape in linear RGB, accounting for the difference between shading and face normals. Temperatures control the angular color change. The scene's existing RGB emission sets the overall power, so this is a relative model without an absolute calibration in watts.

Use only one of `emissionFacing`, `emissionLayer` and `emissionOpticalDepth` at a time. The older optical-depth option absorbs light without re-emission or normalization.

~~~sh
python3 -B tools/garden_incandescent.py
for shot in bunny-facing bunny-thermal
do
    ./build/vxR -r -scene "images/incandescent/$shot.vx" --res 3840x2160 --samples 192 --threads 16 --accel bvh --split-glass --seed 271828 --quiet --out "incandescent/$shot-4k.png" --stats-out "images/incandescent/$shot-4k.json"
done
python3 -B tools/compare_incandescent.py images/incandescent/bunny-{depth8,facing,thermal}-4k.npy
~~~

The [warm-edge comparison](scenes/garden/instances.html?study=thermal) keeps the camera, scene, depth, sample budget and mesh power fixed.

## Geometry instancing

Use one `vxGeometry` with `prototype = 1` for each source shape and one `vxInstance` for each placement. The prototype stays invisible. Its PLY data, normals, UVs and triangle acceleration structure are loaded once. Use `--accel bvh` for large populations so each ray tests only nearby candidates.

```
node
{
name = "riverStone"
type = "vxGeometry"
    prototype = 1
    filePath = "pebble0.ply"
    smoothAngle = 65
    shader = "flint"
    color = 82 71 61
}

node
{
name = "riverStone01"
type = "vxInstance"
    source = "riverStone"
    transform = [0.03 0 0 0 0 0.03 0 0 0 0 0.03 0 0.6 -0.7 -2.55 1]
    color = 74 65 51
}
```

Leave the prototype transform at identity or omit it. Placements require an invertible affine matrix in the usual row-major convention with translation in the last row. Each placement inherits the source color and shader unless overridden. Smooth shading is set on the source. A mapped material needs UVs in the PLY, including when assigned only to a placement. Procedural patterns stay in local coordinates. Curvature uses the source field with the placement's length scale. For nonuniform scaling this is an approximation using the cube root of the absolute linear determinant.

The [pebble generator](tools/instance_garden.py) creates four irregular stone meshes, two finishes and a deterministic patch of stones. Their footprints avoid each other and the brass inlay. The standalone scene needs only Python's standard library to generate. Run from the checkout root.

```sh
python3 -B tools/instance_garden.py --count 1000
./build/vxR -r -scene images/instances/pebbles.vx --accel bvh --seed 271828 --out instances/stones.png
python3 -B tools/test_instances.py
```

The regression test requires NumPy. For a larger population use `--count 10000 --fixture-only`. When the [painted Garden](#texture-filtering) already exists, the default invocation also writes `images/filter/garden_pebbles.vx` and `images/filter/garden_pebbles_detail.vx`. These are separate stills with the original HDR lighting. The dolly scene stays unchanged.

For the full Garden with 6,000 darker pebbles, use `--clusters`. It leaves the floor in front of the dancing dogs open and fits the stones around the brass rings. Three lamps share the [museum scan](scenes/garden/scan-credits.txt) with separate colors and rotations. The red lamp is 25% larger and sits between the raised rings. This version writes separate files and preserves the 1,000-stone study.

One 54³ grid replaces the three front-left tiles. The rotated tiger scan activates only surface voxels, leaving room for light and shadow below overhangs. The generator also writes `images/filter/garden_pebbles_clusters_open.vx` with the same stones and lamps and an empty space where the tiger sits. Both shots use the original camera and HDR sky.

```sh
python3 -B tools/instance_garden.py --clusters
./build/vxR -r -scene images/filter/garden_pebbles_clusters.vx --res 3840x2160 --samples 192 --threads 16 --accel bvh --split-glass --seed 271828 --quiet --out instances/garden-tiger-4k.png --stats-out images/instances/garden-tiger-4k.json
```

The stress study keeps the 6,000 placements and the three lamps. It adds 24,000 smaller stones, including 4,800 beside a 16% larger tiger on an 84³ grid. To measure the cost of the extra instances separately, the last command renders just the pebbles with a fixed camera and reports median timings and peak memory for both counts.

```sh
python3 -B tools/instance_garden.py --stress
./build/vxR -r -scene images/filter/garden_pebbles_stress.vx --res 3840x2160 --samples 192 --threads 16 --accel bvh --split-glass --seed 271828 --quiet --out instances/garden-stress-4k.png --stats-out images/instances/garden-stress-4k.json
python3 -B tools/benchmark_instances.py --stress
```

Open the [Garden comparison](scenes/garden/instances.html) locally to compare the included previews. After rendering both shots, reload it for the full 4K images and links to the PNG, EXR and unfiltered RGB64 files. Drag the slider across the full scene or inspect the tiger, gravel and lamps at 3× magnification.

The [seven saved scenes and their inputs](scenes/garden/instances/) include the [54³ tiger](scenes/garden/instances/garden_pebbles_clusters.vx) and [84³ stress study](scenes/garden/instances/garden_pebbles_stress.vx). Use either file directly with `-scene` to skip scene generation. Supply `geometry/tiger_snake.ply` and `geometry/dancing_faun_low.ply` locally. The HDR path defaults to `../../HDRI/pretoria_gardens_4k.exr` relative to the checkout root. Adjust `imagePath` in the scene if needed.

### Carving the voxel tiger

[Generate four paired views](tools/garden_tiger.py) of the 84³ tiger with the same sky and stone layout. The original has a hollow shell. Five cuts reveal an ochre core in `stripes`. The other two keep the hollow interior, open a window and skylight, and seat a gold raven or an ivory winged figure on the remaining voxel floor. They also require local `geometry/raven_skull.ply` and `geometry/lucyTop_2.ply`. Append `_garden` to a scene stem for the wide camera.

```
python3 -B tools/garden_tiger.py
for shot in original stripes raven lucy
do
    ./build/vxR -r -scene "images/tiger/$shot.vx" --res 960x540 --samples 12 --seed 271828 --accel bvh --split-glass --out "tiger/$shot.png"
done
python3 -B tools/measure_grid_shadows.py --build build images/tiger/*_garden.vx
```

Use the [local viewer](scenes/garden/instances.html?study=raven) for the four close-ups. The diagnostic uses a current Unix Makefiles build. At each visible, sun-facing grid pixel, it traces a ray toward the center of the HDR sun and counts first hits on a different cell of the same grid. This geometric check excludes blockers from other objects and does not measure indirect light.

Set `interiorPalette = 4` on a `vxGrid` to fill its sealed voids after mesh voxelization and before fractal operations. The palette index can be 0–24. Empty space reachable from any outer face through face-adjacent empty cells stays empty. Omit the field to preserve a hollow shell.

```
node
{
name = "flank"
type = "vxGridCut"
active = "true"
    grid = "tiger_blocks"
    center = 1.918 -0.167 -2.890
    radii = 0.035 0.126 0.076
    roll = -25
}
```

Each cut clears voxel centers inside or on an ellipsoid in world units. The three radii are positive semiaxes. Optional `roll` rotates the ellipsoid from +X toward +Y in degrees about its Z axis. Cuts run after fractals and column filling, before `grounded = 1` removes disconnected solids.

### Celadon blocks and the gold raven

The same generator also makes `raven-84`, `raven-128`, `raven-168` and `raven-224`. These seat the sculpture deeper inside the tiger, on a level patch of the same grid. A smaller opening in the roof admits direct sun. All four keep the tiger's physical size and set the bevel radius to 16.5% of one cell.

Use these optional fields on a `vxGrid` to vary its finish.

~~~
    blockVariation = 0.16
    circlePattern = "rings"
    circleStrength = 0.70
~~~

Both strengths range from 0 to 1 and default to zero. The local cell coordinates determine a shared brightness change and a smaller hue shift. The tint follows a block and its stud across frames, with no extra voxel storage or random path samples. The pattern repeats in each face's local coordinates. Choose `"rings"` for the [original 2015 concentric design](https://github.com/vxm/vxR/commit/36b0e15835e60240ac8fe21d27a40f874ad2110a) in the block's own pigment, `"disk"` for a solid circle or `"rim"` for a bordered dot (default). The pattern changes albedo. Actual contact shadows still come from the geometry.

~~~sh
python3 -B tools/garden_tiger.py
for shot in raven raven-224 raven-rings raven-glaze
do
    name=$shot
    if [ "$shot" = raven ]; then name=raven-original; fi
    ./build/vxR -r -scene "images/tiger/$shot.vx" --res 3840x2160 --samples 128 --threads 16 --accel bvh --split-glass --seed 271828 --quiet --out "tiger/$name-4k.png" --stats-out "images/tiger/$name-4k.json"
done
~~~

Compare the [recess and resolution](scenes/garden/instances.html?study=recess) or just the [paint on the 224³ grid](scenes/garden/instances.html?study=circles). The [stronger glaze](scenes/garden/instances.html?study=glaze) uses full circle strength and 0.25 block variation. Use `raven-variation` for tint alone, or `raven-disk` and `raven-rim` to try the other patterns.

For the [256-sample 4K master](scenes/garden/instances.html?study=master), keep the original ring strength and double the sampling budget.

~~~sh
./build/vxR -r -scene images/tiger/raven-rings.vx --res 3840x2160 --samples 256 --threads 12 --accel bvh --split-glass --seed 271828 --quiet --out tiger/raven-rings-256-4k.png --stats-out images/tiger/raven-rings-256-4k.json
~~~

The [honey glaze study](scenes/garden/instances.html?study=amphora) replaces the stepped relief on the left with a [scanned Greek vase](scenes/garden/companion-credits.txt). It keeps the tiger, raven, stones, camera and sky of `raven-rings`. Use `raven-amphora_garden.vx` for the wide view.

~~~sh
./build/vxR -r -scene images/tiger/raven-amphora.vx --res 3840x2160 --samples 128 --threads 12 --accel bvh --split-glass --seed 271828 --quiet --out tiger/raven-amphora-4k.png --stats-out images/tiger/raven-amphora-4k.json
~~~

### Ground mist in the Garden

All three wide views use the honey-glazed vase, 224³ painted tiger, gold raven and original Pretoria sky. [Compare the framing](scenes/garden/instances.html?study=framing) with a fog bank 0.34 scene units high at 5.8 times its original density. The centered camera aims at the clock and shortens the focal length from 2.96 to 2.85.

[Compare the mist](scenes/garden/instances.html?study=mist) with that centered camera held fixed. Three winding banks of denser mist reach at most 0.135 units above the floor in `garden-silk`. Open patches reveal stones and brass inlay. All three views trace up to eight scattering orders.

~~~sh
python3 -B tools/garden_tiger.py
for shot in garden-ground garden-centered garden-silk
do
    ./build/vxR -r -scene "images/tiger/$shot.vx" --res 3840x2160 --samples 192 --threads 12 --accel bvh --split-glass --seed 271828 --quiet --out "tiger/$shot-4k.png" --stats-out "images/tiger/$shot-4k.json"
done
~~~

The generator writes `garden-wisps.txt` beside the scenes, with 128 × 32 × 120 binary64 density values in decimal form, X varying fastest.

## Daylight Court

[Garden relief](scenes/garden_relief.vx) retains the Garden Depth camera, lighting and object transforms. It adds a fluted copper bud vase, carved marble cup and ten 60³ or 72³ floor grids. Regenerate with `python3 -B scenes/garden/relief.py`. On a `vxGrid`, optional `fillColumns = 1` extends occupied voxels downward after mesh and fractal placement, carrying the nearest occupied palette above into each gap. Use this for solid reliefs where no overhangs are needed.

The [4K sculpture gallery](scenes/lunar_court/README.md#daylight-court) combines a wax rabbit, measured metals, glass, smooth meshes and mixed voxel densities under a single natural HDR sky. See the scene notes for local asset requirements.

## Tidal Fold

[Tidal Fold](scenes/reef.vx) uses one 2048³ grid. The renderer carves a floor, voxelizes three folded triangle sheets and grows a spiral from 38 overlapping Mandelbrot sections. The voxel array takes 8 GiB, plus 16 MiB and 32 KiB for occupancy. Allow additional memory for the two HDR image roles, sampling tables, meshes and film. Set the `vxImage` path to your local copy of `kloofendal_48d_partly_cloudy_puresky_8k.exr`. Paths are relative to the scene.

```sh
./build/vxR -r -scene scenes/reef.vx --accel bvh --seed 271828 --threads 16 --res 960x540 --samples 16 --out study.png
./build/vxR -r -scene scenes/reef.vx --accel bvh --seed 271828 --threads 16 --out reef.png
```

The preview reduces the film only. To reduce the grid to 1 GiB, change the grid resolution to 1024 and double its bevel radius. The full scene uses 160 samples per pixel at 3840 × 2160.

For a single section, add this node to a scene with a grid named `reef`. Use `fill = "mesh"` to start empty. Grid fill and noise run first, then triangle surfaces, then fractal sections. Surface voxelization and additive sections write only empty cells. Subtractive sections clear occupied cells. Within each stage, names sort lexicographically. The grid shares one shader. Set `palette` on the box, cave or sphere grid or on individual `vxGridGeometry` nodes to select a color from 0 to 24.

```
node
{
name = "section"
type = "vxFractal"
active = "true"
    grid = "reef"
    center = 0 0 0
    axis = "z"
    roll = 15
    width = 3.2
    depth = 1
    iterations = 128
    bands = 8
    orbitRelief = 0.65
    trapRadius = 0.07
    terraces = 12
    layerPalette = "10 21 7 19"
}
```

- `center` is the middle of the maximum extrusion in world space. The square of side `width` spans 3.2 complex units around −0.5 + 0i. `axis` selects X, Y or Z using lowercase letters. `roll` rotates the section about that axis in degrees. The back plane is half the depth along the positive axis. Default `growth = -1` extends toward the negative axis. Set `growth = 1` for positive extrusion from the opposite plane.
- Each sample iterates z² + c from zero until it escapes radius 2 or reaches `iterations`. With `bands = 0`, only points reaching the limit remain. A positive value below the iteration limit admits exterior points surviving at least that many steps. Longer survival builds taller shelves.
- `orbitRelief` (0 to 1) reserves a fraction of the depth for interior relief. Orbits approaching the circle of radius `trapRadius` (0 to 2) project farther. Positive `terraces` rounds height up to that many steps. Zero leaves only voxel quantization.
- `noiseRelief` from 0 to 1 erodes the height at three scales before terrace quantization. Set `operation = "subtract"` to cut cavities using the resulting shape. The default operation is `"add"`. Keep the cutting node names after the additive shapes in lexical order. With `grounded = 1` the target grid retains only cells connected by faces to its lowest Y layer. This runs after `fillColumns`, so omit column filling to preserve overhangs.
- `layerPalette` divides the maximum depth into equal bands from back to front. It overrides the interior `palette` (default 21) and exterior `rimPalette` (default 4). Clipping at the grid edge preserves layer positions.

### Pixel sampling

Set `pixelFilter = "box"` on `vxCamera` to sample uniformly across each complete sensor pixel. Each ray uses two independent offsets spanning one row and one column, scaled by the actual gate angles and resolution. This option works with the thin lens and triplet. It supersedes `pixelRadius`. Aperture sampling remains independent. The temporal pass uses the corresponding pixel centres for the cameras it supports.

Existing shots default to `pixelFilter = "legacy"`. Their jitter depends on the gate, aspect ratio, sample count and `pixelRadius`. For the 16:9 Garden with `pixelRadius = 1` and more than four samples, it covers about 71% of a pixel horizontally and 40% vertically, starting at the top left. Changing filters affects both alignment and coverage. Keep one setting across a sequence, including reprojection, and use a fresh output stem.

Run `python3 -B tools/test_sand_motion.py` to check fine highlights. The camera moves diagonally by a quarter pixel per axis between poses. Both filters use the same seed and 128 samples per pixel at 320 × 180. Each pose has a separate unfiltered 3840 × 2160 box reference with four samples per pixel and a different seed. Averaging 12 × 12 pixels gives 576 stratified reference samples per comparison pixel. The [test](tools/test_sand_motion.py) compares raw linear luminance and subtracts the reference frame change before measuring the remaining variation. The references still contain sampling noise. See `images/sand-motion/metrics.json` or use `--measure-only` to rescore the files.

### Camera dolly and EXR sequences

[The dolly shot](scenes/reef_dolly.vx) lasts three seconds when interpreted at 60 fps. Import `reef.0000.exr` through `reef.0179.exr` as linear RGB. Set the frame rate in the compositor. The recessed folds use red and the shared GGX surface is more reflective.

```sh
./build/vxR -r -scene scenes/reef_dolly.vx --accel bvh --threads 16 --seed 271828 --quiet --resume --out reef-dolly/frames/reef.exr
```

Add `dollyStart` and `dollyEnd` to a `vxClock` for a static scene with a moving camera. Offsets are world units along the initial viewing direction, positive toward the subject. The camera eases between the endpoints from `start` inclusive to `end` exclusive, preserving the focus point and focal length. The renderer loads the grid once and skips the legacy voxel simulation. Use one render settings node per shot.

For improved frame coherence, add `stableSamples = 1` to `vxClock` and use a fixed `--seed` (defaults to zero in this mode). Each pixel and sample index starts an independent repeatable random stream. A change in path length then cannot shift all subsequent samples for that pixel. This adds generator setup time and cannot eliminate visibility changes or independent denoising artifacts. The default is off. Use a fresh output folder when switching modes. The painted Garden generator writes a separate `stable_dolly.vx` for this purpose.

With a dolly, `--out shot.exr` writes numbered float32 EXRs only. Lighting and accumulation use binary64. The default denoiser uses float32 and operates independently on each frame. Use `--no-denoise` for raw linear EXRs. A JPEG or PNG output produces display proofs with NPY and EXR sidecars. For a short preview at the original speed, use a fresh output folder and `--frame-count 3 --res 960x540 --samples 20`.

EXRs are renamed from temporary files after encoding. Use `--resume` only with unchanged settings and inputs. It trusts existing nonempty frames and renders missing ones. Choose a new folder for a different shot or sample count.

### Temporal denoising

For a static scene with a camera dolly, filter an existing linear RGB EXR sequence in a separate pass. The original frames and lighting samples stay untouched. For example, after rendering the first five stable Garden frames into `images/garden-stable/`, run these commands from the checkout root.

```sh
./build/vxR --temporal images/filter/stable_dolly.vx images/garden-stable/garden.exr images/garden-temporal/garden.exr 5 --threads 16 --accel bvh --seed 271828
python3 tools/compare_temporal.py --output images/filter/temporal.json
```

Both base paths in `--temporal` are absolute or relative to the working directory. The filter inserts the frame number before `.exr` and refuses existing destinations. The count starts at the clock's inclusive `start` unless you specify `--start-frame`. Keep the full shot's original clock, camera, geometry, seed and resolution, including any `--res WxH` override.

To compare the five frames numbered 0088 through 0092 at the fastest part of the 180-frame Garden dolly, run the following from the checkout root. The renderer and filter evaluate the same eased camera path as the complete shot. They reject ranges outside the clock. The filter uses only the five selected inputs.

```sh
./build/vxR -r -scene images/filter/stable_dolly.vx --start-frame 88 --frame-count 5 --threads 16 --res 3840x2160 --samples 192 --seed 271828 --split-glass --accel bvh --quiet --out garden-stable/garden.exr
./build/vxR --temporal images/filter/stable_dolly.vx images/garden-stable/garden.exr images/garden-temporal/garden.exr 5 --start-frame 88 --threads 16 --accel bvh --seed 271828
python3 tools/compare_temporal.py --start 88 --output images/filter/midpoint.json
```

vxR traces one center-of-pupil ray per pixel for depth and surface identity. It uses the camera path to align up to two earlier and two later input frames. It rejects occluded surfaces and reduces the weight of changing colors and highlights. All filter math uses binary64 with compensated sums. The source and destination EXRs store float32 RGB. Either raw or spatially denoised frames work. Keep the same spatial settings throughout a shot.

The pass keeps at most five input frames in memory. The two frames at either end use shorter windows. Once the shot is complete, filter the original sequence into a fresh directory so preview frames near the cut also get their future neighbors. Object motion, refraction and reflections can move independently of the first visible surface. Check these areas for trails, especially during faster motion.

`tools/compare_temporal.py` requires NumPy and a C++17 compiler. It measures five consecutive 3840 × 2160 Garden frames, including brightness drift and edge contrast. Fixed-pixel differences include genuine camera movement. Run `python3 tools/test_temporal.py` for small deterministic regression tests without the Garden assets.

## GGX materials

Run the [material comparison](scenes/ggx_materials.vx) with the bundled environment map.

```sh
./build/vxR -r -scene scenes/ggx_materials.vx --accel bvh --seed 12345 --quiet --out ggx_materials/demo.png
```

The back row is blue ceramic and the front row is copper. Roughness increases from left to right through 0.14, 0.32, 0.50 and 0.74. The polished surfaces show distinct reflections. The rougher surfaces spread each highlight over a wider area.

To use the same copper in another scene, add this node and set `shader = "copper"` on the geometry. Set its `color` to `236 106 54` for the example's copper tint.

```text
node
{
name = "copper"
type = "vxShader"
active = "true"
    brdf = "ggx"
    roughness = 0.32
    metallic = 1.0
}
```

| Attribute | Default | Effect |
| --- | --- | --- |
| `roughness` | `0.5` | 0 is polished, 1 is rough. The GGX slope parameter is `max(0.001, roughness²)` so the sharpest reflection still has a finite width. |
| `metallic` | `0.0` or `1.0` with a conductor | 0 gives a dielectric with a colored diffuse base and neutral highlights. At 1 the metal has no diffuse term. Intermediate values blend the two. |
| `conductor` | Omitted | Choose `copper`, `bronze` or `gold` for measured reflectance. Omit it to use the surface color and Schlick Fresnel for metal. |
| `ior` | `1.5` | Dielectric index of refraction relative to air. An IOR of 1.5 reflects 4% at normal incidence. Fully metallic surfaces ignore it. |

Roughness and metallic are clamped to 0–1, and IOR to at least 1. The base color comes from the surface, including the voxel palette. A shader with any GGX parameter and no explicit `brdf` also selects GGX.

GGX defaults to isotropic reflections. It replaces all legacy lobe coefficients on that shader. Keep the legacy shader for transparent refraction. A scene can mix both kinds of shader. At each opaque GGX hit the renderer samples local lights and the dome, then traces at most one indirect ray. At zero remaining bounces it still evaluates direct lighting.

### Subsurface scattering

For cloudy wax, put these settings on a dielectric `vxShader` and give a closed object a near-white color such as `color = 253 231 201`.

```vx
    brdf = "ggx"
    roughness = 0.39
    ior = 1.44
    subsurfaceMeanFreePath = 0.14
```

The mean free path is the average distance between extinction events in world units. Zero keeps the original local diffuse material. Increase the distance to spread light farther, or scale it along with the model to preserve the effect. With scattering enabled, the linear surface color at the first hit sets the baseline RGB single-scattering albedo for that walk. A small channel difference compounds over many collisions.

GGX retains surface reflection and replaces the diffuse base with a random walk that defaults to isotropic scattering. It samples exponential free flights, applies absorption per collision and uses Russian roulette on long paths. The default diffuse boundary approximation uses Schlick transmission, internal diffuse reflection and an escape probability averaged over angles. A successful exit gets its own local lights, dome sampling and indirect continuation. Internal collisions are independent of ray depth.

Use closed, consistently oriented triangle meshes or spheres. Open surfaces, nested media, transparent refraction and light transmitted onto other objects through shadow rays are outside this model. Use a nonmetallic shader with IOR at least 1. The example values are illustrative, not measurements of wax.

Compare [wax spheres](scenes/wax.vx) with [opaque spheres](scenes/wax_control.vx) or [a wax casting](scenes/wax_carving.vx) with [the opaque mesh](scenes/wax_carving_control.vx). Set the sky image path to your local HDR environment.

The [full bust](scenes/wax_bust.vx) and [rim-lit portrait](scenes/wax_bust_rim.vx) use the closed Juan mesh and a finite dark backdrop. Both use `lakeside_sunrise_4k.exr` as the only light source. The portraits use shorter mean free paths of 0.0065 and 0.0045 world units to preserve small facial features. Set `subsurfaceMeanFreePath = 0` for an opaque comparison.

```sh
mkdir -p images/wax
for scene in wax_bust wax_bust_rim; do
  ./build/vxR -r -scene "scenes/$scene.vx" --accel bvh --seed 271828 --res 2048x2560 --samples 64 --out "$PWD/images/wax/$scene.png"
done
```

### Heterogeneous wax and directional scattering

Add these settings alongside a positive `subsurfaceMeanFreePath` to reproduce the [backlit wax study](scenes/wax_bust_rim_veined.vx). The [full portrait](scenes/wax_bust_veined.vx) uses a more moderate forward bias of 0.35. Run the portrait command above with `wax_bust_veined wax_bust_rim_veined` for the new pair.

```vx
    subsurfaceDensityVariation = 0.75
    subsurfaceAbsorptionVariation = 0.58
    subsurfaceScale = 0.028
    subsurfaceSeed = 37
    subsurfaceAnisotropy = 0.48
```

- Both variation amounts range from 0 to 1 and default to 0. A shared three-octave field F in [−1, 1] follows the object. The scale is positive in material coordinates (default 0.05), and the seed is an unsigned 32-bit integer (default 0).
- Extinction is (1 + density variation × F) divided by the baseline mean free path. Delta tracking samples proposals at the maximum rate and skips null collisions without redirecting the ray. Absorption variation multiplies each channel's per-collision absorption probability by (1 + absorption variation × F), capped at 1. This makes denser patches more absorbing when both controls are positive.
- `subsurfaceAnisotropy` is the Henyey–Greenstein mean cosine g, strictly between −1 and 1. Positive values favor forward travel, negative values favor reversal, and zero preserves isotropic scattering. This parameter is independent of GGX reflection anisotropy.

For a controlled comparison, zero the two variations to isolate directionality, or set g to zero to isolate spatial variation. These procedural settings describe an illustrative material with a diffuse boundary. They have no measured calibration.

### Translucent marble seams

[Garden Court with veined marble](scenes/garden_veins.vx) gives Venus a separate volume material. Set `subsurfaceVeinWidth` between 0 and 1. Zero preserves the signed variation above. Positive widths select a band around the noise field's zero crossings. Inside the band, a smooth cubic profile reduces extinction and absorption toward the center. Outside it, the base coefficients stay unchanged. Width is a fraction of the noise amplitude. Use `subsurfaceScale` to change the physical spacing in material coordinates.

The scene uses width 0.125, density variation 0.91 and absorption variation 0.38. At a seam's center the local mean free path is about 11 times the base value. The stone remains solid throughout. These are artistic settings. To compare against uniform stone, set both variation amounts to zero.

Run `python3 -B scenes/garden/watch.py --veins` to regenerate the scene and its clock and foreground geometry. The default invocation reproduces the original clock study.

[Garden Court in satin copper](scenes/garden_satin.vx) stretches the mineral field along material Y with `subsurfaceVeinStretch = 5.5`. The factor must be finite and at least 1. It defaults to 1 and only affects materials with positive vein width. The scene also narrows the band to 0.098 and reduces density and absorption variation to 0.72 and 0.23.

Open the [4K comparison](scenes/garden/satin-comparison.html) after rendering both scenes to `images/garden/garden_veins.png` and `images/garden/garden_satin.png` with `--res 3840x2160 --samples 192 --seed 271828 --accel bvh`.

### Rough dielectric subsurface boundaries

Use these independent integer switches on a dielectric GGX material with a positive `subsurfaceMeanFreePath`. Both default to zero for existing scenes.

```vx
    roughBoundary = 1
    subsurfaceGuides = 1
```

With `roughBoundary`, GGX samples visible microfacet normals using the local roughness, anisotropy, surface orientation and micro-bumps. The first hit samples exterior reflection and refraction separately. Exact unpolarized Fresnel and Snell refraction replace the average escape model. At each internal boundary the sampler chooses reflection or escape by Fresnel probability, including total internal reflection. Matching indices transmit straight through. The radiance index factors cancel between entry and exit of a single closed medium.

Exit lighting uses the refractive half-vector Jacobian and correlated Smith masking. Every internal boundary encounter can sample lights, even when the material proposal reflects internally. Only a valid transmitted sample continues outside. This is a single-scattering microfacet interface with repeated volume and internal boundary interactions. It assumes air outside one closed object. Nested dielectrics, shadow-ray caustics and multiple scattering between refractive microfacets are outside this model.

With `subsurfaceGuides`, the OIDN albedo input uses a diffuse reflectance estimate from local absorption and reduced scattering. A rough boundary blends in 25% of the bounded path throughput at escape, zero for lost paths. The visible surface normal preserves the silhouette. The renderer prefilters stochastic guides, keeps lighting out of the guide, and consumes no extra random samples. The unfiltered binary64 NPY is independent of these guides. Use `--no-denoise` to skip OIDN altogether.

Compare the [original bust](scenes/wax_bust_rim_veined.vx) and [rough boundary bust](scenes/wax_bust_rim_veined_rough.vx) at 2048 × 2560, or [Daylight Court](scenes/daylight_court.vx) and [its rough boundary variant](scenes/daylight_court_rough.vx) at 3840 × 2160. Use `--seed 271828 --accel bvh` and the scene sample counts. The court changes the rabbit and amber sphere. Disable only `subsurfaceGuides` to isolate the denoiser change.

### Anisotropic reflections

Add these settings to a GGX shader for a directional finish.

```vx
    anisotropy = 0.92
    anisotropyRotation = 90
```

`anisotropy` ranges from −1 to 1. Zero preserves the original finish. Positive values broaden the distribution of facet slopes along the projected material Y axis and narrow it across that axis. Negative values exchange the axes. `anisotropyRotation` turns the frame around the shading normal in degrees and defaults to zero. At a pole the renderer uses projected X. Directional highlights can converge visibly near these poles. This model changes reflection widths without adding individual scratches.

The GGX distribution, Smith masking and visible-normal sampler use both slope widths. Optional multiple scattering still estimates lost energy from the original isotropic roughness, so compensation is approximate for strongly directional finishes.

Compare [round](scenes/aniso_metals_round.vx), [brushed](scenes/aniso_metals_brushed.vx) and [rotated](scenes/aniso_metals_turned.vx) metals under the Kloofendal sky or the [original](scenes/aniso_urn_round.vx), [vertical](scenes/aniso_urn_brushed.vx) and [horizontal](scenes/aniso_urn_turned.vx) urn reflections under Lakeside Sunrise. Set each dome's `imagePath` to your local EXR if needed.

### Multiple-scattering GGX

Add `multipleScattering = 1` to an opaque GGX shader to approximate repeated reflections between facets. Zero is the default. The Kulla–Conty model adds a reciprocal reflection term using the directional fraction of light lost by single scattering. A shared immutable binary64 table integrates the correlated Smith visible-normal model at startup on first use. Its cosine-weighted average normalizes the extra lobe. The renderer weights successive reflections using the angular mean of the measured metal profile or analytic Schlick average per channel. Existing light and material proposals evaluate the full response with their original PDFs.

The model approximates angular redistribution and absorption. It does not trace individual microscopic paths. The white furnace test checks a unit reflector on an unperturbed surface. It does not guarantee conservation for arbitrary shading normals or layered materials.

Compare [single](scenes/ms_metals_0.vx) and [multiple](scenes/ms_metals_1.vx) scattering for gold, bronze and copper at roughness 0.86. The [vessel baseline](scenes/ms_vessel_0.vx) and [compensated vessel](scenes/ms_vessel_1.vx) use weathered copper. Set the external HDR path for each pair. Keep the camera, exposure and seed fixed.

```sh
./build/vxR -r -scene scenes/ms_metals_1.vx --seed 271828 --accel bvh --threads 16 --res 1080x608 --samples 48 --out metals.jpg
```

### Measured conductors

The [three-metal scene](scenes/ggx_conductors.vx) shows gold, tin bronze and copper from left to right at the same roughness. The ceramic bases use 32³, 16³ and 8³ grids. It runs with the bundled panorama. For natural HDR lighting, point `imagePath` at a linear lat-long EXR and set `gamma = 1`. The `-at` suite can substitute an EXR with `VXR_AT_HDR` and checks the unfiltered binary64 output with one and six workers.

```sh
./build/vxR -r -scene scenes/ggx_conductors.vx --accel bvh --seed 12345 --quiet --out conductors/demo.jpg
```

Use the following shader on a mesh, grid or primitive. Set `conductor` to `"copper"`, `"bronze"` or `"gold"`. An unknown profile causes a scene error.

```text
node
{
name = "bare_copper"
type = "vxShader"
active = "true"
    brdf = "ggx"
    conductor = "copper"
    roughness = 0.24
}
```

A named conductor defaults to full metal coverage. Roughness, micro-bumps, smooth normals and bevels still shape its reflections. The measured metal supplies its own color, so voxel colors and procedural pigments only affect the exposed dielectric fraction. Explicit `metallic` values and curvature adjustments control coverage. For example, use a dark green pigment, `metallic = 0.75` and positive `curvatureMetallic` to suggest deposits in recesses. This approximates patches of oxide. It does not model thin-film interference.

The shader uses the complex refractive index at each wavelength to compute unpolarized Fresnel reflectance for the angle between the view and microfacet normal. It integrates 380–780 nm at 1 nm spacing under CIE D65 daylight and caches the angular response in binary64. Direct and indirect rays use the same response. Radiance and HDR environments remain RGB. See the [measurements, color conversion and limits](data/spectra/README.md) for the Cu90Sn10 digitization, gold gamut bounds and numerical checks.

For a color comparison replace each `conductor` line in the example with `metallic = 1`. That uses the RGB tints saved on the geometry. To isolate the angular difference from Schlick, also set each RGB tint to the corresponding [normal-incidence reflectance](data/spectra/README.md#from-a-spectrum-to-a-ggx-reflection) multiplied by 256. Keep the same seed, lighting, samples and camera.

### UV texture mapping

On a GGX shader, supply either or both paths relative to the scene file.

```
node
{
name = "ceramic"
type = "vxShader"
active = "true"
    brdf = "ggx"
    albedoMap = "pigment.png"
    roughnessMap = "glaze.png"
    textureFilter = "anisotropic"
}
```

- ASCII PLY meshes use named vertex properties `u v`, `s t` or `texture_u texture_v`. Duplicate vertices along a seam so each side has its own UVs. Use triangle or quad index lists. Per-face UV lists and automatic unwrapping are unsupported. Smooth normals can span split vertices. UVs are interpolated independently inside each triangle.
- Spheres use longitude and latitude. Cylinders use their built-in side and cap coordinates. A horizontal plane uses world X and Z, one repeat per world unit. On a free plane the A–B direction defines U.
- UV (0, 0) is the lower left. Bilinear sampling repeats across both axes. PNG, JPEG and PPM pigment is decoded from sRGB before filtering. EXR is linear. Albedo multiplies the object's base color, so use white for an untinted result. A measured conductor retains its measured reflection.
- Roughness uses the linear red channel and replaces the shader's base roughness before procedural variation. Alpha is ignored. Samples are clamped to [0, 1], stored and filtered in binary64. Tangent-space normal maps remain pending.
- Queue resume checks map contents and, for textured jobs, PLY contents.

Run the small tests with NumPy and generate a three-frame ceramic study with the Pretoria Gardens HDR in the same location as Garden Antiquities.

```sh
python3 tools/test_uv.py
python3 tools/uv_study.py
./build/vxR --queue images/uv/study.queue --res 3840x2160 --threads 16 --accel bvh --quiet
```

### Texture filtering

Choose `textureFilter` on each mapped GGX shader. This setting controls image sampling independently of GGX reflection anisotropy.

| Mode | Sampling |
| --- | --- |
| `"bilinear"` (default) | Four neighboring texels at the original resolution. |
| `"trilinear"` | Blend adjacent mip levels selected by the longest projected footprint axis. |
| `"anisotropic"` | Select levels using the shorter axis and average up to 16 trilinear samples along the longer axis. Beyond 16:1 the filter widens the short axis to limit aliasing. |

The renderer builds the pyramid once in linear binary64, including fractional area weights for odd dimensions. It averages the perceptual roughness channel directly. It estimates the camera pixel footprint on the surface tangent plane and differentiates UVs before wrapping. Primary hits on planes, triangles, spheres, cylinders and voxel faces use this estimate. Secondary hits use bilinear sampling. Lens blur still uses aperture sampling. The footprint is approximate near silhouettes, poles, bevels and curved surfaces.

The Garden Antiquities study adds a fine crossed inlay to the floor and keeps the original geometry, camera, Pretoria Gardens HDR and low mist. Run from the repository root with NumPy and the Garden assets available.

```sh
python3 tools/test_uv.py
python3 tools/garden_filter.py
./build/vxR --queue images/filter/garden.queue --res 3840x2160 --threads 16 --accel bvh --quiet
python3 tools/compare_filters.py
```

For the painted sphere, scarlet fence and pale clay dogs, run the following after generating the first study.

```sh
python3 tools/garden_enamel.py
./build/vxR --queue images/filter/enamel.queue --res 3840x2160 --threads 16 --accel bvh --quiet
python3 tools/compare_filters.py --enamel
```

Open `images/filter/enamel_index.html` for the painted scene or `images/filter/index.html` to wipe between frames and inspect the floor at native resolution. The comparison uses unfiltered RGB64 NPY arrays. Neighbor differences measure local contrast, which includes both detail and noise.

The painted scene generator also writes `images/filter/dolly.vx`. This 180-frame shot at 60 fps moves the camera forward 0.65 world units with eased endpoints and a fixed focal length. Render the linear float32 EXRs with the same binary64 integrator settings as the stills. Use a fresh frame folder if any inputs have changed.

```sh
./build/vxR -r -scene images/filter/dolly.vx --resume --threads 16 --res 3840x2160 --samples 192 --seed 271828 --split-glass --accel bvh --quiet --out garden-dolly/garden.exr
```

### Procedural roughness

Run the [copper and glazed ceramic example](scenes/ggx_roughness.vx) with the bundled environment map. For a matching uniform render, set both `roughnessVariation` values to zero and use the same render seed.

```sh
./build/vxR -r -scene scenes/ggx_roughness.vx --accel bvh --seed 12345 --quiet --out roughness/demo.jpg
```

The copper shader uses these settings. Its roughness stays between 0.245 and 0.475. Most points lie closer to the base of 0.36.

```text
    brdf = "ggx"
    metallic = 1
    roughness = 0.36
    roughnessVariation = 0.115
    roughnessScale = 0.018
    roughnessOctaves = 4
    roughnessSeed = 19
```

| Attribute | Default | Effect |
| --- | --- | --- |
| `roughnessVariation` | `0` | Maximum change above or below the base roughness, clamped to 0–1. Zero keeps the finish uniform. |
| `roughnessScale` | `0.1` | Size of the coarsest noise cells in object units. Smaller values give finer detail. Zero or negative values disable variation. |
| `roughnessOctaves` | `4` | Number of noise layers, clamped to 1–8. Each layer halves the cell size. |
| `roughnessSeed` | `0` | Nonnegative integer selecting the pattern independently of the render seed. |

Smooth 3D noise varies the width of reflections without changing base color, normals or geometry. No UVs are required. The pattern follows meshes in their original model coordinates and moves with spheres, cylinders and voxel grids. Planes use world coordinates. Each hit uses one roughness value clamped to 0–1 for direct light, dome lighting and indirect bounces.

### Procedural micro-bump mapping

Micro-bumps tilt the shading normal so reflections bend across a surface. Compare the [roughness example](scenes/ggx_roughness.vx) with the [bumped version](scenes/ggx_microbump.vx). Both use the same copper, glaze, lights, camera and roughness patterns.

```sh
./build/vxR -r -scene scenes/ggx_roughness.vx --accel bvh --seed 12345 --quiet --out microbump/flat.jpg
./build/vxR -r -scene scenes/ggx_microbump.vx --accel bvh --seed 12345 --quiet --out microbump/bumped.jpg
```

Add these settings to a GGX shader for the copper finish. The ceramic uses a gentler strength of `0.018` to keep its rim highlight smooth.

```text
    bumpStrength = 0.064
    bumpScale = 0.029
    bumpOctaves = 3
    bumpSeed = 74
```

| Attribute | Default | Effect |
| --- | --- | --- |
| `bumpStrength` | `0` | Multiplies the surface slope, clamped to 0–1. Zero disables bumps. |
| `bumpScale` | `0.025` | Coarsest cell size in object units. Smaller values give finer bumps at the same slope. Nonpositive values disable bumps. |
| `bumpOctaves` | `3` | Number of noise layers, clamped to 1–8. Each layer halves the cell size and adds finer detail. |
| `bumpSeed` | `0` | Nonnegative integer selecting a pattern independently of roughness and the render seed. |

The renderer computes the slope of a smooth 3D height field in the same coordinates as procedural roughness. Bumps work with constant or varying roughness. Lighting and the denoiser share the tilted normal. Tilt tapers off at grazing angles to avoid flipped reflections. The original surface still determines intersections, ray offsets, silhouettes and cast shadows. Use enough pixel samples to resolve small features.

### Procedural albedo variation

Albedo is the surface color before lighting. Compare the [uniform colors](scenes/ggx_microbump.vx) with [procedural albedo](scenes/ggx_albedo.vx). These scenes share the same lights, camera, roughness and bumps.

```sh
./build/vxR -r -scene scenes/ggx_microbump.vx --accel bvh --seed 12345 --samples 192 --quiet --out albedo/before-spheres.jpg
./build/vxR -r -scene scenes/ggx_albedo.vx --accel bvh --seed 12345 --samples 192 --quiet --out albedo/after-spheres.jpg
```

Add these settings to a GGX shader to vary the brightness of its surface color. The example uses them on the teal glaze.

```text
    albedoVariation = 0.76
    albedoScale = 0.12
    albedoOctaves = 5
    albedoSeed = 90
```

| Attribute | Default | Effect |
| --- | --- | --- |
| `albedoVariation` | `0` | Strength from 0 to 1. Zero keeps the surface color unchanged. |
| `albedoScale` | `0.1` | Size of the coarsest 3D noise cells in material coordinates. Nonpositive values disable variation. |
| `albedoOctaves` | `4` | Number of layers, clamped to 1–8. Each layer halves the cell size. |
| `albedoSeed` | `0` | Nonnegative integer selecting the pattern independently of the render seed. |
| `albedoColor` | Omitted | Optional second linear RGB color. As with geometry `color`, each channel is divided by 256. |

Without `albedoColor`, one noise value scales all three channels. A strength of `0.2` allows up to 20% brighter or darker color. The gain stops when the brightest channel reaches 1 to preserve hue. With `albedoColor`, the peaks of the noise field blend toward the second color in linear RGB. Strength sets the maximum blend fraction. The copper example uses `albedoColor = 98 26 9` for darker reddish patches.

The pattern uses the same material coordinates as roughness, so it follows transformed meshes without UVs. Each hit evaluates the color once. On dielectrics it changes the diffuse base and leaves the specular highlight neutral. On RGB metals it changes the reflection tint. A bare measured conductor uses its own optical data. Direct light, indirect light, the sampling probabilities and the first-hit denoiser guide all use that local color. Roughness, normals and geometry stay unchanged.

## Curvature-aware material variation

The [mixed-grid example](scenes/ggx_curvature.vx) places a bronze mesh on a cylindrical base beside a ceramic sphere and grids of 9³, 18³ and 38³ cells. It uses bundled assets. For a matched baseline, set both `curvatureStrength` values to zero and keep the same render seed.

```sh
./build/vxR -r -scene scenes/ggx_curvature.vx --accel bvh --seed 12345 --quiet --out curvature/demo.jpg
```

For worn bronze, add these settings to a GGX shader.

```text
    curvatureStrength = 0.93
    curvatureScale = 0.037
    curvatureVariation = 0.83
    edgeColor = 224 134 57
    cavityColor = 4 29 25
    curvatureRoughness = 0.27
    curvatureMetallic = 0.84
```

| Attribute | Default | Effect |
| --- | --- | --- |
| `curvatureStrength` | `0` | Overall coverage from 0 to 1. Zero disables the effect and skips mesh preparation. |
| `curvatureScale` | `0.02` | Length in world units. Wider bands on sharp edges and more response on gentle curves as it increases. Nonpositive values disable the effect. |
| `curvatureVariation` | `0` | Break up wear with the albedo noise field, from 0 to 1. Pigment peaks favor deposits and valleys favor polishing. Uses `albedoScale`, `albedoOctaves` and `albedoSeed` even when `albedoVariation` is zero. |
| `edgeColor`, `cavityColor` | Omitted | Optional linear RGB targets for convex and concave regions. Channels are divided by 256. An omitted target preserves the local color. |
| `curvatureRoughness` | `0.2` | Maximum decrease in perceptual roughness on exposed edges and increase in recesses. Use zero for unchanged roughness. |
| `curvatureMetallic` | `0` | Maximum increase in metallic on exposed edges and decrease in recesses. Positive values suit bare metal with oxide deposits. |

The signed mask is positive on convex regions, negative in recesses and zero on a flat surface. For smooth surfaces with mean curvature `H`, the mask is `x / (1 + abs(x))` where `x = curvatureScale × H`. A sphere with radius equal to `curvatureScale` gives half coverage before strength and noise. A cylinder side has half the mean curvature of a sphere of the same radius. Planes stay neutral.

Mesh preparation estimates mean curvature from the change in geometric normals across triangles and averages it at shared vertices by area. Exactly coincident positions share the estimate across split vertices. Results depend on mesh resolution and consistent orientation. On cylinders and voxel grids, a smooth band handles sharp rims and corners. The grid checks neighboring cells to distinguish exposed steps, flat joins and inside corners. Stud tops and feet receive opposite signs. Band widths are capped by local feature size.

The mask mixes the local albedo after procedural texturing. Roughness and metallic adjustments accept values from −1 to 1 and the resulting parameters stay in 0–1. All light paths, sampling probabilities and the first-hit albedo guide use the same finish. Geometry and normals are unchanged. This approximates wear within each object. It does not simulate contact between separate objects, material removal or the history of exposure.

## Smooth mesh normals and physical bevels

The [rabbit comparison](scenes/ggx_bevel.vx) uses one PLY as a smooth metal casting and as two voxel shells at 18³ and 45³. The [lattice scene](scenes/ggx_lattice.vx) places a mesh bust, a 45³ voxel bust and an 18³ base under an 88³ perforated canopy. Both scenes work with the bundled panorama.

| Node | Attribute | Default | Meaning |
| --- | --- | --- | --- |
| `vxGeometry` | `smoothAngle` | `0` | Maximum angle between adjacent triangle normals, in degrees. Zero preserves the existing PLY or flat shading. Try `58` for a casting. |
| `vxGrid`, `vxCylinder` | `bevelRadius` | `0` | Radius in world units. Zero keeps sharp edges. Start at 5–15% of a cell width for grids. |
| `vxGrid` | `studs` | `1` | Set to `0` for plain voxels without studs or painted brick seams. |
| `vxFractal` | [Mandelbrot sections](#tidal-fold) in a named grid. |
| `vxGridGeometry` | `grid` | all grids | Name of the destination `vxGrid`. Use one source node per transform when placing several copies. |

A positive `smoothAngle` generates angle-weighted corner normals at load time. Exactly coincident PLY vertices can join across a shared, consistently wound edge with two incident faces. Open boundaries, non-manifold edges, isolated point contacts and creases above the threshold stay separate. At a hit, the renderer interpolates the three normals by barycentric weight. GGX layers micro-bumps on the result. The triangle still defines the silhouette, culling, the permitted light hemisphere and the direction of the ray offset. GGX secondary rays now use a small scale-aware offset so thin details can cast contact shadows.

A positive `bevelRadius` changes intersections for camera, shadow and bounce rays. The renderer rounds exposed voxel edges and corners, stud tops and both rims of a cylinder. Coplanar voxel joins stay sealed. The radius is limited to half a plain voxel or 22% of a studded voxel to leave the full stud base supported. Cylinder rims are limited to the smaller of radius and half-height. Studs have an open base and use at most their own radius and height. Imported triangle meshes retain their original topology.

Use `fill = "mesh"` on the destination grid to start without procedural ground. The voxelizer marks cells intersected by the transformed triangles. This creates a shell, preserves openings large enough to resolve at the chosen density, and uses the grid tint. For a solid cube use `fill = "box"`. The existing `noiseScale`, `noiseCarve` and `noiseAdd` controls can break up either form.

For natural lighting set the scene's `vxImage.imagePath` to a linear lat-long EXR and use `gamma = 1`. Keep the same camera, HDR, samples and seed for a baseline with `smoothAngle = 0` and `bevelRadius = 0`. The `-at` suite checks both bundled scenes across acceleration backends and compares linear masters from one and six workers. Set `VXR_AT_HDR` to run those tests with a local EXR and verify the sky distribution.

```sh
./build/vxR -r -scene scenes/ggx_bevel.vx --accel bvh --seed 12345 --samples 96 --out bevel/rabbits.jpg
./build/vxR -r -scene scenes/ggx_lattice.vx --accel bvh --seed 12345 --res 4000x2400 --samples 192 --out bevel/lattice.jpg
VXR_AT_HDR=/path/to/daylight.exr ./build/vxR -at
```

## Background

vxR started in 2002 as a personal renderer, after an attempt to implement subsurface scattering inside a shader network that did not expose enough render data. It has stayed a study project for C++ and rendering math. The legacy shader stores one hit inside the surface. GGX now supports a volumetric random walk.

### Copper history experiment

Run from the repository root with NumPy and the Garden Antiquities Pretoria Gardens HDR. The generator writes four scenes, meshes, a learned decoder and face statistics under `images/copper`. Use a fresh output directory for a new run.

```sh
OPENBLAS_NUM_THREADS=1 python3 tools/copper_history.py
./build/vxR --queue images/copper/history.queue --res 3840x2160 --threads 16 --accel bvh --quiet
python3 tools/compare_copper.py
```

The procedural reference gives the exterior a full exposure. Recesses receive the fraction remaining after the cut. A two-dimensional embedding per exposure history and a shared 24-unit network learn nine synthetic histories from three depths at 64². Both methods receive cut membership, a fixed moisture field and depth. The test uses familiar histories at an unseen depth and 144² resolution on the same spiral family. It measures approximation of a specified rule. It cannot establish how real copper corrodes or infer the order from geometry alone.

Both methods threshold coverage against identical random numbers per boundary quad, then bake the mesh into copper and oxide groups. Coverage metrics weight each quad equally, including vertical walls. The learned model runs offline in binary64. The renderer uses the same physical shading in every case. Image error includes sampling noise. Compare the learned field against the synthetic reference before interpreting image differences.

### Copper history transfer to bronze and brass

Run the copper generator above once to save the decoder. These commands keep its weights and embedding table frozen. Use a fresh output directory under `images/alloys`.

```sh
python3 -B tools/alloy_transfer.py
python3 -B tools/alloy_transfer.py --anchored
./build/vxR --queue images/alloys/transfer.queue --threads 16 --res 3840x2160 --accel bvh --quiet
./build/vxR --queue images/alloys/anchored.queue --threads 16 --res 3840x2160 --accel bvh --quiet
python3 tools/compare_alloys.py
```

Open `images/alloys/index.html` for the frames and raw arrays. The model takes no alloy identity. Adding the difference between endpoint codes to the fresh code recovers the original copper weathered code. The resulting coverage is identical across alloys. The calibrated variant adds the decoded change from half exposure to a full per-face procedural half-exposure map for each alloy and clips to [0, 1]. This gives it additional information. Neither variant fits new weights.

The two target curves are synthetic sensitivity tests. Bronze uses the measured conductor and brass uses a chosen Schlick metal tint. Each alloy keeps its own oxide color across all methods. Comparisons share one random threshold per quad within this study. The score is mean absolute RGB difference divided by mean reference RGB on the central 1440 × 1440 pixels, before display mapping or denoising.

### Brass holdout with separate embeddings

Run from the checkout root with NumPy, the Garden Antiquities HDR and a fresh output directory. The generator trains offline using binary64 and writes the frozen network to `images/holdout/model.npz` before evaluating brass.

```sh
OPENBLAS_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1 python3 -B tools/brass_holdout.py
python3 -B tools/check_holdout.py
./build/vxR --queue images/holdout/test.queue --threads 16 --res 3840x2160 --accel bvh --quiet
python3 tools/compare_alloys.py --holdout
```

Open `images/holdout/index.html` for the 4K frames and RGB64 arrays. Three learned encoders each produce three values. Material uses nominal copper fraction, environment uses humidity and salt inputs, and history uses exposure duration and the fraction after carving. A shared decoder combines the codes with local cut membership, moisture and recess depth. Only coverage is learned. Lighting, the tinted brass shader and oxide finish remain fixed.

Training uses synthetic copper and bronze at fractions 1 and 0.88. Test brass at 0.70 requires extrapolation. This scalar cannot distinguish tin from zinc. The standard case repeats the earlier alloy test. The coastal case increases humidity and salt while retaining the same HDR. No brass response field or half-exposure map goes into the model. The brass reference was known from the earlier study, so this is a training holdout rather than a blind materials validation.

`coverage.json` includes counterfactual tests replacing one code at a time. The linear control extrapolates per-face copper and bronze reference coverage at the test conditions and clips to [0, 1]. It requires both source fields at inference. The neural decoder only needs its saved weights and descriptors. Compare per-quad coverage errors separately from the rendered crop errors in `errors.json`.
