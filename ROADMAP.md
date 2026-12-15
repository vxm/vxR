# Render quality roadmap

vxR is meant to be precise more than fast: a place to try ideas that do not show up in other renderers, with double-precision sample math and scene transforms that mean what they say. Speed work is welcome when it does not change a ray.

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

The sun cone is the detected solid angle placed on the luminance centroid, not the exact bright-pixel mask. Its radiance stays `sunIrradiance/Ω` rather than the clamped pixel, because those two integrals are not the same. GGX is not started.

### 2. A real microfacet BRDF (GGX) instead of `reflectionCoefficent` + `reflectionRadius`

Dielectric vs conductor, roughness, Fresnel. Stone, skin, wet ground, and the snake will stop looking like Lambert plus a blurry mirror.

### 3. Next-event estimation on the dome

Landed with item 1: a sun-disk shadow ray (pdf `1/Ω`, radiance `sunIrradiance/Ω`) and a luminance-binned sample of the rest of the HDR. Still open: a full-resolution CDF (the table is capped near 1024×512) and a finite shadow-ray `tMax` (the separate bullet below, not this item).

### 4. Color management

Keep path tracing in linear (you’re there). Add a named view transform (filmic / AgX / ACES) and exposure. 8-bit JPEG without a grade still clips the sky you paid for in the EXR.

### 5. Denoise with guide buffers

Albedo, normal, depth AOVs into the denoiser. Same spp looks much cleaner; you can drop 256 spp on the snake without the plastic smear.

## Next tier

- **Mesh normals and tangent-frame shading.** PLY faceting is a realism killer even with a perfect BRDF.
- **Textured roughness/albedo** on meshes that already have UVs (or vertex color as albedo).
- **Ground that isn’t a constant plane** — slight albedo variation, roughness, contact from the GI you already have.
- **Camera:** use `lensSize` / `focusDistance` for shallow DOF; a mild optical vignette.
- **Shadow rays with a real tMax to the light** — sharper contact, fewer lights leaking through.
- **Russian roulette + adaptive spp** — spend samples on the silhouette and sun highlights, not the empty sky.

## Later / specialized

- **Subsurface** — existing `ssc*` knobs (`sscSamples`, `sscRadius`, `sscCoefficent`, `sscColorMultiplier`); a dipole or random-walk on the bust/snake would read as skin/scale, not painted plaster.
- **Volume / aerial perspective** — cheap exponential fog toward the HDR horizon.
- **Caustics** — glass/water; skip until MIS exists.
- **Spectral or at least tight firefly clamp** — hue-preserving, after MIS, not instead of it.

Suggested sequence: scene/camera matrices are in (except the cylinder, analytic sphere, and vxGrid object-matrix leftover). MIS and dome next-event (sun disk plus a binned HDR sample) are in (`mis-dome`). GGX and exposure/view transform are not. Denoiser AOVs come after those.
