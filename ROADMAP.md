# Render quality roadmap

vxR is meant to be precise more than fast: a place to try ideas that do not show up in other renderers, with double-precision sample math and scene transforms that mean what they say. Speed work is welcome when it does not change a ray.

Next realism improvements, ordered by leverage. They build on the existing HDR dome and sun disk, linear sample buffer, denoise pass, EXR output, and per-mesh BVH.

## Scene and camera transforms

**Current starting work.** Full 4x4 matrices from `.vx` nodes must drive camera rays and object placement. Today the parser stores `transform = [1 0 0 0 ...]` and most of the engine only reads the translation (last row) plus, for meshes, the diagonal scale. Rotation, shear, and a non-diagonal linear part were incomplete or ignored. Primary rays used that origin and a hardcoded 45° XZ yaw rather than the matrix basis.

The convention, matching Maya and the existing scene files, is row-major storage with translation in the last row (indices 12, 13, 14). A `vxCamera` matrix is camera-to-world. Rays are built in camera space (film mapping, focal length, thin lens, the historical +Z look with that 45° yaw so translation-only cameras on the −X/−Z diagonal still aim at the origin) and then the 4x4 maps origin as a point and direction as a vector. Mesh vertices are baked through the same point transform at import; normals use the inverse-transpose. Triangles are already in world space after that — do not transform them again at ray time.

Identity-rotation scenes such as `juan_kloofendal.vx` and `tiger_snake_kloofendal.vx` keep their framing because their matrices never encoded a look-at; the camera-space convention is unchanged. Cylinders, grids, and analytic spheres still sit on the translation of the matrix; their bounding boxes ignore rotation (a known gap, not part of this pass).

## Highest leverage

### 1. Multiple importance sampling (MIS) for dome + sun + BRDF

GI is a cosine-weighted hemisphere; the sun is a separate shadow ray. Bright sky/sun disks will stay noisy or firefly-heavy until you mix BRDF samples with light samples (and weight them). This is the usual jump from “lit” to “photographic” on HDR skies.

### 2. A real microfacet BRDF (GGX) instead of `reflectionCoefficent` + `reflectionRadius`

Dielectric vs conductor, roughness, Fresnel. Stone, skin, wet ground, and the snake will stop looking like Lambert plus a blurry mirror.

### 3. Next-event estimation on the dome

Don’t wait for a random bounce to hit the sun disk. Sample the HDR (or the compact disk you already detect) explicitly. Pairs with MIS.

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

Suggested sequence: scene/camera matrices (this work), then MIS + dome NEE, then GGX + exposure/view transform, then denoiser AOVs.
