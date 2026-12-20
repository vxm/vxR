# Render quality roadmap

Correctness governs optimization. Keep fast math disabled and use IEEE 754 binary64 per RGB channel throughout light transport and in the linear master. Pursue efficient algorithms, cache locality, multithreading and SIMD while preserving per-pixel sampling order and compensated sums. Verify seeded renders against a single-worker reference and check the ray counts. Keep narrower formats at the input and export boundaries, with denoising confined to a separate copy. See [color and lighting precision](README.md#color-and-lighting-precision).

Next realism improvements, ordered by leverage. They build on the existing HDR dome and sun disk, linear sample buffer, denoise pass, EXR output, and per-mesh BVH.

The [vxM Blender integration plan](docs/blender-integration.md) covers F12 rendering, camera matching, persistent grid reuse and compositor output.

## Progress at a glance

| Area | Implemented | Remaining |
| --- | --- | --- |
| Render Wrangler | In-process queue, shared settings, job overrides, validation, persistent checkpoints and restart | Mid-image sample recovery and automatic asset change detection are outside the current scope |
| Precision and delivery | Binary64 transport and NPY master, compensated sums, deterministic seeded workers, EXR export | Continue reference comparisons for optimization work |
| Camera and transforms | Camera and mesh matrices, thin lens, planar focus, dolly and resumable EXR sequences | Rotation and scale for analytic shapes and grids, blur calibration, optical vignetting and lens profiles |
| Direct lighting | Dome, sun and BRDF MIS, HDR next-event estimation | Full-resolution sky distribution and finite shadow-ray limits |
| GGX | Visible normals, anisotropy, optional multiple scattering, measured copper, bronze and gold Fresnel | Standalone rough glass, mesh UV tangents and anisotropic multiple-scattering compensation |
| Surface and mesh detail | Procedural roughness, bump, albedo, curvature wear, smooth normals, rounded grids, studs, cylinders and [anisotropic UV filtering](README.md#texture-filtering) | Vertex colors, tangent normal maps, secondary-ray footprints, displacement, subdivision, mesh bevels and contact shading |
| [Volumetric fog](#volumetric-fog-and-density-grids) | [Homogeneous absorption, discrete voxel densities and bounded multiple scattering under HDR light](README.md#volumetric-fog) | Sparse traversal, interpolation, additional light types and convergence studies |
| Subsurface scattering | Heterogeneous random walks, directional phase, rough boundaries, subsurface guides, translucent marble seams and directional stretch | Nested media, measured coefficients and imported volume fields |
| Denoising and color | OIDN albedo and normal guides, depth-guided temporal denoising for static-scene dollies, filmic display and sRGB | Faster camera motion, moving objects, reflected and refracted motion, exposure controls and selectable view transforms |
| Sampling | Worker scheduling, mesh BVH cache, voxel occupancy skipping, adaptive sampling and roulette inside scattering solids | General path roulette and firefly bias tests |
| Spectral transport | Measured conductor tables integrated into RGB | External spectra, spectral lights and materials, wavelength sampling, XYZ output and reference validation |
| Blender | Separate F12 extension, scene camera and limited active camera, viewport references and attribute editing | Blender-authored triangles in memory, persistent scene reuse, compositor passes and previews |
| Specialized lighting | HDR dome sampling, sun extraction and [optional glass path splitting](README.md#indirect-glass-paths), [sphere targeting](README.md#caustic-sampling) and [sphere manifold sampling](README.md#sphere-manifold-sampling) | Atmospheric scattering, mesh caustics and multi-object specular chains |
| Diffuse research | Lambert and [qualitative Oren–Nayar](README.md#garden-harvest) | EON and Burley comparisons, basalt turntable and layered patina study |
| Neural research | Research plan | Learned patina, unresolved normal distributions and directional models with analytic fallbacks |

## Render Wrangler

The [initial implementation](https://github.com/vxm/vxR/commit/9dcdea75b887d2dd3683e0ad1428ed4fe2b2ec6a) replaced the external render loop with an ordered queue in one vxR process. It validates the job list before work begins and releases each scene before loading the next. The [Garden Court queue](queues/garden.queue) compares four HDR environments with fixed geometry and camera settings.

[Persistent resume](README.md#resuming-a-render-queue) now records completed jobs and individual dolly frames. The restart tests stop a live process, rerun the queue and check that completed outputs survive unchanged. See [queue tests](tools/test_queue.py).

## Scene and camera transforms

Landed (PR #4, `a562372`). Primary rays use the `vxCamera` 4x4, and mesh vertices are baked at import. Checked visually: orbit, elevation, roll (including 90°), dolly, from-below, from-above, and pitched. `juan_kloofendal.vx` and `tiger_snake_kloofendal.vx` still look right. A voxel grid stays in world space when the camera orbits (bricks stay axis-aligned). The numeric center ray matches `transformVector` within 1e-9.

The convention, matching Maya and the existing scene files, is row-major storage with translation in the last row (indices 12, 13, 14). A `vxCamera` matrix is camera-to-world. Rays are built in camera space (film mapping, focal length, thin lens, the historical +Z look with that 45° yaw so translation-only cameras on the −X/−Z diagonal still aim at the origin) and then the 4x4 maps origin as a point and direction as a vector. Mesh vertices are baked through the same point transform at import; normals use the inverse-transpose. Triangles are already in world space after that — do not transform them again at ray time.

Cylinders, analytic spheres, and `vxGrid` object matrices still use translation only (`origin()`). Rotating or scaling those nodes is ignored. Bounding boxes for cylinders and grids still ignore rotation.

## Highest leverage

### 1. Multiple importance sampling (MIS) for dome + sun + BRDF

Landed on `mis-dome`. At a diffuse hit the renderer draws one sample from each active strategy and mixes them with the balance heuristic

`w_i = pdf_i / (pdf_brdf + pdf_sun + pdf_env)`

A strategy that was not drawn contributes a 0 pdf, which is the two-strategy form `w = pdf_this / (pdf_this + pdf_other)`.

- **BRDF.** Cosine-weighted hemisphere, `pdf = cosθ/π` (`Mis::sampleCosineHemisphere`). A hit on geometry is unchanged indirect light. A hit on the dome contributes `Le * w_brdf` after the existing Lambert cancellation, i.e. `Le * brdf * cos / pdf_brdf * w_brdf` with `brdf = kd/π` and `kd` the surface color. Inside the detected sun cone, `Le` is the disk radiance below, not the raw pixel, so a GI ray that finds the sun is not added again at full strength.
- **Sun disk.** One shadow ray into the cone `Dome::prepareSun` already finds. `pdf = 1/Ω`. `Le = sunIrradiance / Ω` (intensity and `lightClamp` already applied to that integral). The estimator is `Le * brdf * cos / pdf_sun * w_sun`. The old `domeDirectLight` term (`E * N·L`, no `1/π`, no weight) is not added while MIS is on, or the sun would be counted twice and would not match the BRDF. `--no-mis` keeps that term and the unweighted GI ray.
- **Sky.** One luminance-weighted shadow ray. The light image is binned to at most about 1024×512, every texel is accumulated (a 16k map does not get a full-resolution table), and the pdf is that mass over the bin's solid angle. Directions below the surface are folded onto the hemisphere. An image with no positive luminance falls back to `pdf = 1/(2π)`. The ray reads the same per-sample `lightClamp` as `computeLight`. Drawn only on vertices that also draw a BRDF sample.

For EXR maps, `SkyDistribution` weights each texel by luminance after the image curve, intensity and clamp, times its solid angle. It samples longitude and cosθ uniformly within each selected cell. A direction below the surface flips to its antipode, so all three strategies use `pdf_env(d) = p(d) + p(−d)`, where `p` is the density on the sphere. Sky contributions share `giColorMultiplier`. The sun retains its disk color. Eight-bit maps use uniform hemisphere sampling.

Sun detection scans every texel at full resolution. The sun cone uses the detected solid angle and luminance centroid. Its radiance stays `sunIrradiance/Ω` because clamping the disk integral and clamping individual pixels give different results.

### 2. GGX microfacet shading

Implemented for [opaque materials](README.md#ggx-materials). `GgxBrdf` uses an isotropic or [anisotropic GGX distribution](README.md#anisotropic-reflections), height-correlated Smith masking and either Schlick Fresnel or [measured conductor Fresnel](README.md#measured-conductors). The dielectric base is attenuated on entry and exit. Metals have no diffuse base. See [the material comparison](scenes/ggx_materials.vx).

One continuation ray samples a mixture of cosine-weighted diffuse and [visible GGX normals](https://ggx-research.github.io/publication/2023/06/09/publication-ggx.html). The light and material strategies all evaluate both lobes. A dome hit uses `Le × f × cosθ / (pdf_material + pdf_sun + pdf_sky)` with inactive strategies omitted. A geometry hit uses only the material PDF. At the depth limit the material sample tests visibility to the dome. `--no-mis` keeps only the material strategy for GGX dome light.

The shader tests check reciprocity, highlight width, the sampled PDF against numerical integration, indirect bounces and a white furnace with known reflectance. Single scattering remains the default. [Optional multiple scattering](README.md#multiple-scattering-ggx) approximates repeated reflections between facets. Standalone rough glass, mesh UV tangent control and anisotropic multiple-scattering compensation remain open.

[Procedural roughness](README.md#procedural-roughness) is available on GGX shaders. Seeded 3D noise varies the finish across a surface without UVs. The [copper and ceramic scene](scenes/ggx_roughness.vx) demonstrates the effect on a metal and a dielectric.

[Procedural micro-bumps](README.md#procedural-micro-bump-mapping) tilt the GGX shading normal using analytic noise gradients. The [matching example](scenes/ggx_microbump.vx) adds fine relief while keeping the roughness patterns fixed. Displacement and filtering of subpixel detail remain open.

[Procedural albedo variation](README.md#procedural-albedo-variation) is available for GGX metals and dielectrics. The [example scene](scenes/ggx_albedo.vx) blends a second color into the copper and varies the brightness of the glaze and slate. The denoiser sees the same local color as the lighting calculation.

[Curvature-aware material variation](README.md#curvature-aware-material-variation) adjusts GGX color, roughness and metallic using signed surface curvature. The [mixed-grid scene](scenes/ggx_curvature.vx) combines three voxel densities, an imported mesh, a cylinder and a sphere. Mesh curvature depends on local tessellation. Filtering wear narrower than a pixel remains open.

[Smooth mesh normals and physical bevels](README.md#smooth-mesh-normals-and-physical-bevels) are implemented. PLY meshes support crease-aware corner interpolation. Grid shells, studs and cylinders have optional rounded intersections. The [rabbit study](scenes/ggx_bevel.vx) compares two voxel resolutions with the original mesh. The [lattice scene](scenes/ggx_lattice.vx) tests daylight passing through an open voxel roof.

### 3. Next-event estimation on the dome

Landed with item 1: a sun-disk shadow ray (pdf `1/Ω`, radiance `sunIrradiance/Ω`) and a luminance-binned sample of the rest of the HDR. Still open: a full-resolution CDF (the table is capped near 1024×512) and a finite shadow-ray `tMax` (the separate bullet below, not this item).

### 4. Color management

The standalone display path already applies a filmic luminance curve and sRGB encoding. Add exposure in stops and selectable, documented view transforms. Compare a highlight ramp and saturated metals with the same linear master in Blender. Apply the view transform once.

### 5. Denoise with guide buffers

First-hit albedo and world normal guides are implemented. [Temporal denoising](README.md#temporal-denoising) reconstructs depth and surface identity for static-scene dollies. In the first five 4K Garden frames with stable samples and spatial denoising, average adjacent-frame luminance variation fell from 1.211% to 0.384%. The median contrast ratio on strong edges was 99.5%. The camera barely moves at this point and the metric includes real motion.

Next, check the fastest part of the dolly against a higher-sample reference. Inspect silhouettes, newly visible surfaces, glass and floor highlights for lag. Measure how much the center-of-pupil approximation costs in defocused areas before adding more guides or separate reflected and refracted motion.

## Next tier

- **Mesh detail.** Add tangent-space normal maps, subdivision for smooth silhouettes and topology-aware bevels for hard edges on imported PLY meshes.
- **Material variation.** Add vertex color as albedo and footprint filtering for fine material detail.
- **Ground detail.** Pair procedural roughness with subtle color variation and contact shading.
- **Camera.** The renderer includes optional circular aperture sampling and a planar focus target with `thinLens = 1`. Validate blur diameter against a focus chart and consider optical vignetting and measured lens profiles.
- **Shadow rays with a real tMax to the light** — sharper contact, fewer lights leaking through.
- **Adaptive sampling** is [implemented](README.md#adaptive-sampling) with per-channel error targets, a fixed-weight pilot and full sampling for rare peaks and high-risk reflective surfaces. General path roulette and detecting rare indirect paths missed by the pilot remain open.

## Volumetric fog and density grids

[Garden Harvest](README.md#garden-harvest-atmosphere-study) now compares clear air, homogeneous absorption, a 42×56×16 density field, distant mist and a 64×64×40 ground bank. The camera, HDR light, materials and leaf occluders are held fixed. Analytical tests check Beer–Lambert transmission, finite shadow lengths, grid crossings, inverse optical depth, phase normalization and the mean scattering cosine. Seeded renders test worker consistency.

- **Measure scaling.** A dense 512³ binary64 density field needs 1 GiB. Compare sparse bricks and empty-space skipping against dense traversal. Measure memory, cells visited, wall time and raw RGB64 agreement. Evaluate density interpolation separately.
- **Extend transport.** Test explicit lights, medium boundaries around solids and multiple scattering against high-sample slab references. Measure variance over seeds. Include the perforated-grid shadow study and measure changes in contrast and integrated radiance.
- **Import fields.** Evaluate externally authored animated grids and a compact on-disk format after the sparse representation is validated.

## Spectral data and transport

[Measured conductors](README.md#measured-conductors) are implemented for copper, Cu90Sn10 bronze and gold. The [compiled tables and provenance](data/spectra/README.md) cover complex refractive indices, the CIE 1931 2° observer and daylight D65. GGX uses an angular cache of the integrated conductor Fresnel response. Tests check optical references, the cache against direct integration, and a [mixed-grid scene](scenes/ggx_conductors.vx) with an optional HDR dome. Light transport remains binary64 RGB.

The next milestones extend the material calculation to wavelength-resolved lighting and paths.

1. **External spectral assets.** Load user-supplied tables of wavelength in nanometres and reflectance, emitted spectral radiance or complex refractive index (`n`, `k`). Record units, source, license, wavelength range, spacing and normalization. Validate finite values, increasing wavelengths, reflectance bounds and nonnegative radiance. Specify interpolation and behavior outside the recorded range.
2. **Lighting and materials.** Accept illuminant spectra and measured reflectance curves in scene nodes. Evaluate conductor Fresnel at the path wavelength under the actual illuminant. Keep existing RGB scenes reproducible. Label any spectrum reconstructed from an RGB color or HDR panorama as an approximation. Three color channels cannot identify the original spectrum.
3. **Transport and output.** Sample wavelengths with explicit probability densities. Carry them through the path and account for wavelength selection once when estimating the integral. Combine directional light and BSDF samples using compatible MIS densities. Accumulate CIE XYZ with documented observer data, normalization and compensated binary64 sums, then transform to the chosen linear RGB space for display. Retain a full-precision master.
4. **Validation.** Compare sampled results to deterministic numerical integration of the same tables. Test a neutral white furnace, narrow spectral lines, two materials that match under one illuminant and diverge under another, and a metal under daylight. Reuse the mixed-density lattice scene to check reflected color in shadow. Require seeded worker-count agreement and bounds on integration error.

## Later / specialized

- **Subsurface** — [GGX wax](README.md#subsurface-scattering) supports [heterogeneous extinction and absorption with Henyey–Greenstein scattering](README.md#heterogeneous-wax-and-directional-scattering). [Rough dielectric boundaries and subsurface-aware OIDN guides](README.md#rough-dielectric-subsurface-boundaries) are optional. Nested media, measured scattering coefficients and imported volume fields remain open.
- **Caustics.** Validate the sphere manifold solver on an isolated glass-and-diffuse receiver across seeds before generalizing to meshes.
- **Firefly control.** Assess outlier handling against an unclamped reference and quantify any radiance bias.

## Research after the current milestones

Use the rough diffuse study as a baseline for judging whether a learned material adds useful detail.

### Diffuse reflection under moving light

Garden Harvest compares Lambert and qualitative Oren–Nayar under identical illumination. Compare these with [EON, an energy-preserving rough diffuse model](https://jcgt.org/published/0014/01/06/). Include Burley diffuse as an artistic comparison. Control diffuse roughness separately from highlight width and bump amplitude so we can tell which effect changes the appearance.

**The basalt turntable.** Lock the camera on one fractured rock. Move a small area light from behind the camera to grazing incidence, then repeat under a rotating HDR dome. Compare the illuminated ridges, shadow boundary and brightness when light and view align. Repeat with a smooth sphere of the same material to separate shape from scattering. Keep geometry, albedo, specular response, seed and exposure fixed. A white plaster cast and a dark stone should reveal different failure modes.

**Copper in transition.** Revisit the 8K vessel. Evaluate a continuous, filterable oxidation mask at the surface hit so the patina boundary can cross a triangle. Use the measured conductor for exposed metal and a rough dielectric for weathered areas. Mix complete material responses by coverage. Keep bare copper free of diffuse scattering. Compare close-ups at three distances and a slow focus pull for crawling edges. Treat this as patchy coverage. A translucent oxide film would require a separate layered model.

**Checks.** Integrate the combined response over the hemisphere, test reciprocity and grazing angles, and check the smooth limit against the baseline. Use a white furnace to distinguish expected absorption from energy gain. Compare cosine sampling against numerical integration before adding a specialized sampler. Ensure light and material sampling evaluate the same response and use consistent PDFs.

### Demonstration plan — one garden, changing light

**What should a viewer be able to verify?** A mark on a sculpture stays in place through a camera move, changes appearance when light passes through it and survives a local edit to the scene. Show the same take twice with one requested change. The useful promise to an artist is that everything else stays under their control.

1. **Make the reference shot first.** Start from Garden Antiquities. Move from the copper eagle toward Venus over six seconds. Keep the geometry, exposure and focus marks fixed between takes. Sweep the HDR dome from side light toward backlight. Check framing in 24 evenly spaced previews before committing to 360 frames at 4K. Track a vein on Venus, a highlight crossing the eagle and the moving leaf shadows. Save the camera path, dome rotations, seeds, scene hash and linear RGB64 frames.
2. **Show a precise revision.** Repeat with one translucent seam widened in object space. Show the two takes in sync and inspect the seam in reflection and at grazing angles. Compare two independent seeds to estimate the noise floor. Allow indirect illumination and reflections to change where physics predicts it. Watch for texture drift, flicker and unrelated changes to the silhouettes.
3. **Give learned materials one job.** Fit patina on a real copper sample under calibrated light. Reserve one view and one light direction before fitting. Compare a procedural fit and a learned field against the same withheld photographs, then transfer the finish to the eagle. Show the failures alongside the best angle. Advance only if the learned version improves held-out linear RGB error beyond capture uncertainty and stays stable in motion at a recorded cost.
4. **Extend surface textures.** GGX supports bilinear, trilinear and anisotropic UV filtering. Evaluate temporal stability under a moving camera and triplanar projection on scans without UVs. Add tangent-space normals and verify mirrored seams.
5. **Test generative diffusion as an authoring tool.** Let an artist sketch a mineral vein or corrosion mask. Generate a fixed set of object-space material maps once, save them with the scene and allow local repainting. Reuse the exact maps for every frame. Compare time to an approved revision against hand-authored maps. Reject baked highlights, inconsistent seams and edits that leak outside the mask.

**Next decision.** Review the reference shot and the one-seam revision before training anything. If the marble fails under backlighting, investigate thickness, optical coefficients and boundary transport first. Keep the copper capture experiment separate from claims about measured marble.

### Embedding experiments

**Lead experiment — what appears when we carve?** Use a single material volume and expose new sections by removing voxels. Compare two operations in reverse order. Weather the copper and then cut it to expose fresh metal. Cut first and then weather it to allow patina inside the recess. The final geometry is identical. Can a learned representation preserve that difference while a marble vein crossing the same cut stays continuous?

Build paired histories from controlled synthetic fields. Keep original coordinates, exposure history and cut time available to both the procedural baseline and learned model. Hold out cut depths and grid resolutions. Compare hidden cross-sections to ground truth, measure vein alignment across matching halves and verify that untouched regions stay stable. Repeat with the history input removed. A single photograph cannot determine a hidden interior uniquely. With real scans, present plausible alternatives and their uncertainty.

**Decision rule.** Show both histories side by side under moving light. Keep the simpler field if it matches the result. A useful embedding should enable a transferable edit or predict held-out structure better at equal storage. Treat the experiments below as optional diagnostic tools.

Keep this track independent of image textures. Use the existing procedural shaders to generate known targets. Save a small bank of named vectors, their source examples, decoder version and the camera and illumination held out for evaluation. Keep artist-proposed concepts in the same test set.

- **What lives in the vector?** Learn 4-, 8- and 16-dimensional material embeddings with a shared decoder. Feed it the vector, object-space coordinates and curvature. Predict bounded coverage, roughness and pigment. Compare with the same number of editable scalar controls. Hold back one combination of wear and roughness to test generalization.
- **Can a concept travel?** Estimate a direction from clean to weathered across several paired examples. Apply it to a withheld finish on the eagle and then to a second shape. Inspect seven steps including slight extrapolation. Measure whether coverage increases, how much the unworn pigment drifts and whether highlights follow the moving light. Repeat with shuffled pairs as a control.
- **Can two concepts be edited independently?** Sweep patina and polishing on a 5 × 5 contact sheet. Measure unwanted changes along each axis. Compare global vectors with a spatial field of local embeddings for a masked edit. Test stability under a dolly and changes in scale.
- **Does language help?** Compare an artist-selected exemplar with text or image embedding retrieval from the same library. Keep the selected vector editable and render it under unseen HDR lighting. Record which concepts fail, including ambiguous prompts. Treat semantic similarity and physical accuracy as separate scores.

Start with saved vectors and an offline decoder. Only integrate inference in the renderer after a repeatable improvement over the procedural controls. Preserve the raw per-channel results and the exact vector for each sample.

### Neural shaders

**First candidate — a learned patina field.** Train a small network offline to predict coverage, tint and roughness from object-space position, curvature at several scales and a filtered surface footprint. Use registered scans or controlled multi-light photographs with recorded scale and provenance. Start with a procedural field as a known test target. Feed bounded parameters into the tested material models. Keep direct illumination, shadows and reflections in vxR. Rotate the sun and move the object independently to reveal baked lighting or patterns sliding across the surface.

**A rock at three scales.** Compare the same basalt as a detailed mesh, a voxelized casting and a distant silhouette. Explore predicting a distribution of unresolved surface normals from the local footprint. The goal is to retain the broad glint of a mineral seam as individual facets become smaller than a pixel. Compare against supersampled geometry during a slow dolly. Measure temporal shimmer as well as single-frame error.

**Later candidate — directional scattering.** Explore a compact, reciprocal approximation to a measured or simulated layered material. Compare with a fitted analytic model on withheld lighting and viewing angles. Evaluate a learned sampling distribution separately, keeping a known proposal with full support and an evaluable mixture PDF. See [NVIDIA’s neural appearance models](https://research.nvidia.com/labs/rtr/neural_appearance_models/) for work on layered materials, filtering and sampling.

**Conditions for adoption.** Keep inference optional and independent of Blender. Record model version, training rights, inputs, units, domain and precision. Retain an analytic fallback. Use binary64 inference and accumulation in the reference path, with fast math disabled. Check seeded agreement across worker counts before optimizing batches or SIMD. Compare raw linear masters under unseen HDR maps, extreme angles and changes in scale. Record error, memory, render time and animated stability. Prefer the analytic material when it performs equally well.

If generative diffusion is explored, keep it as a separate offline experiment for tileable material maps. Test generated maps under new illumination and label them as synthetic. Diffuse reflection remains a light-transport calculation.
