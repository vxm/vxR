# Render quality roadmap

Correctness governs optimization. Keep fast math disabled and use IEEE 754 binary64 per RGB channel throughout light transport and in the linear master. Pursue efficient algorithms, cache locality, multithreading and SIMD while preserving per-pixel sampling order and compensated sums. Verify seeded renders against a single-worker reference and check the ray counts. Keep narrower formats at the input and export boundaries, with denoising confined to a separate copy. See [color and lighting precision](README.md#color-and-lighting-precision).

Next realism improvements, ordered by leverage. They build on the existing HDR dome and sun disk, linear sample buffer, denoise pass, EXR output, and per-mesh BVH.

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

Implemented for [opaque materials](README.md#ggx-materials). `GgxBrdf` uses an isotropic GGX distribution, height-correlated Smith masking and either Schlick Fresnel or [measured conductor Fresnel](README.md#measured-conductors). The dielectric base is attenuated on entry and exit. Metals have no diffuse base. See [the material comparison](scenes/ggx_materials.vx).

One continuation ray samples a mixture of cosine-weighted diffuse and [visible GGX normals](https://ggx-research.github.io/publication/2023/06/09/publication-ggx.html). The light and material strategies all evaluate both lobes. A dome hit uses `Le × f × cosθ / (pdf_material + pdf_sun + pdf_sky)` with inactive strategies omitted. A geometry hit uses only the material PDF. At the depth limit the material sample tests visibility to the dome. `--no-mis` keeps only the material strategy for GGX dome light.

The shader tests check reciprocity, highlight width, the sampled PDF against numerical integration, indirect bounces and a white furnace with known reflectance. This is a single-scattering reflection model. Rough transmission, anisotropy and multiple scattering between facets remain open.

[Procedural roughness](README.md#procedural-roughness) is available on GGX shaders. Seeded 3D noise varies the finish across a surface without UVs. The [copper and ceramic scene](scenes/ggx_roughness.vx) demonstrates the effect on a metal and a dielectric.

[Procedural micro-bumps](README.md#procedural-micro-bump-mapping) tilt the GGX shading normal using analytic noise gradients. The [matching example](scenes/ggx_microbump.vx) adds fine relief while keeping the roughness patterns fixed. Displacement and filtering of subpixel detail remain open.

[Procedural albedo variation](README.md#procedural-albedo-variation) is available for GGX metals and dielectrics. The [example scene](scenes/ggx_albedo.vx) blends a second color into the copper and varies the brightness of the glaze and slate. The denoiser sees the same local color as the lighting calculation.

[Curvature-aware material variation](README.md#curvature-aware-material-variation) adjusts GGX color, roughness and metallic using signed surface curvature. The [mixed-grid scene](scenes/ggx_curvature.vx) combines three voxel densities, an imported mesh, a cylinder and a sphere. Mesh curvature depends on local tessellation. Filtering wear narrower than a pixel remains open.

[Smooth mesh normals and physical bevels](README.md#smooth-mesh-normals-and-physical-bevels) are implemented. PLY meshes support crease-aware corner interpolation. Grid shells, studs and cylinders have optional rounded intersections. The [rabbit study](scenes/ggx_bevel.vx) compares two voxel resolutions with the original mesh. The [lattice scene](scenes/ggx_lattice.vx) tests daylight passing through an open voxel roof.

### 3. Next-event estimation on the dome

Landed with item 1: a sun-disk shadow ray (pdf `1/Ω`, radiance `sunIrradiance/Ω`) and a luminance-binned sample of the rest of the HDR. Still open: a full-resolution CDF (the table is capped near 1024×512) and a finite shadow-ray `tMax` (the separate bullet below, not this item).

### 4. Color management

Keep path tracing in linear (you’re there). Add a named view transform (filmic / AgX / ACES) and exposure. 8-bit JPEG without a grade still clips the sky you paid for in the EXR.

### 5. Denoise with guide buffers

First-hit albedo and world normal guides are implemented. Evaluate a depth pass and check fine detail at matched sample counts against the unfiltered binary64 master.

## Next tier

- **Mesh detail.** Add tangent-space normal maps, subdivision for smooth silhouettes and topology-aware bevels for hard edges on imported PLY meshes.
- **Material variation.** Add UV-mapped roughness and color, vertex color as albedo, and filtering for fine material detail.
- **Ground detail.** Pair procedural roughness with subtle color variation and contact shading.
- **Camera:** use `lensSize` / `focusDistance` for shallow DOF; a mild optical vignette.
- **Shadow rays with a real tMax to the light** — sharper contact, fewer lights leaking through.
- **Russian roulette + adaptive spp** — spend samples on the silhouette and sun highlights, not the empty sky.

## Spectral data and transport

[Measured conductors](README.md#measured-conductors) are implemented for copper, Cu90Sn10 bronze and gold. The [compiled tables and provenance](data/spectra/README.md) cover complex refractive indices, the CIE 1931 2° observer and daylight D65. GGX uses an angular cache of the integrated conductor Fresnel response. Tests check optical references, the cache against direct integration, and a [mixed-grid scene](scenes/ggx_conductors.vx) with an optional HDR dome. Light transport remains binary64 RGB.

The next milestones extend the material calculation to wavelength-resolved lighting and paths.

1. **External spectral assets.** Load user-supplied tables of wavelength in nanometres and reflectance, emitted spectral radiance or complex refractive index (`n`, `k`). Record units, source, license, wavelength range, spacing and normalization. Validate finite values, increasing wavelengths, reflectance bounds and nonnegative radiance. Specify interpolation and behavior outside the recorded range.
2. **Lighting and materials.** Accept illuminant spectra and measured reflectance curves in scene nodes. Evaluate conductor Fresnel at the path wavelength under the actual illuminant. Keep existing RGB scenes reproducible. Label any spectrum reconstructed from an RGB color or HDR panorama as an approximation. Three color channels cannot identify the original spectrum.
3. **Transport and output.** Sample wavelengths with explicit probability densities. Carry them through the path and account for wavelength selection once when estimating the integral. Combine directional light and BSDF samples using compatible MIS densities. Accumulate CIE XYZ with documented observer data, normalization and compensated binary64 sums, then transform to the chosen linear RGB space for display. Retain a full-precision master.
4. **Validation.** Compare sampled results to deterministic numerical integration of the same tables. Test a neutral white furnace, narrow spectral lines, two materials that match under one illuminant and diverge under another, and a metal under daylight. Reuse the mixed-density lattice scene to check reflected color in shadow. Require seeded worker-count agreement and bounds on integration error.

## Later / specialized

- **Subsurface** — existing `ssc*` knobs (`sscSamples`, `sscRadius`, `sscCoefficent`, `sscColorMultiplier`); a dipole or random-walk on the bust/snake would read as skin/scale, not painted plaster.
- **Volume / aerial perspective** — cheap exponential fog toward the HDR horizon.
- **Caustics** — glass/water; skip until MIS exists.
- **Firefly control.** Assess outlier handling against an unclamped reference and quantify any radiance bias.

Scene and camera matrices, dome MIS and opaque GGX are implemented, with the transform limits noted above. The next steps are exposure and view transforms, then the remaining denoiser guide buffers.
