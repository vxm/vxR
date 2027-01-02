# Render quality roadmap

Correctness governs optimization. Keep fast math disabled and use IEEE 754 binary64 per RGB channel throughout light transport and in the linear master. Pursue efficient algorithms, cache locality, multithreading and SIMD while preserving per-pixel sampling order and compensated sums. Verify seeded renders against a single-worker reference and check the ray counts. Keep narrower formats at the input and export boundaries, with denoising confined to a separate copy. See [color and lighting precision](README.md#color-and-lighting-precision).

The table tracks shipped features and open work. The [Garden measurements](#garden-dolly-and-temporal-stability) and [embedding experiments](#embedding-experiments) record what the tests established and which decisions still need evidence.

The [vxM Blender integration plan](docs/blender-integration.md) covers F12 rendering, camera matching, persistent grid reuse and compositor output.

## Progress at a glance

| Area | Implemented | Remaining |
| --- | --- | --- |
| [vxR Studio](#vxr-studio-and-ab-testing) | [OpenGL scene editor](editor/README.md), [scene nodes](editor/README.md#scene-nodes), gizmos, linked instances, saved groups, [Render Setup](editor/README.md#render-setup), [RGB64 Inspector](editor/README.md#rgb64-inspector), [live monitoring](editor/README.md#watch-and-stop-a-render), [pause and resume](editor/README.md#pause-and-resume), [automatic recovery](editor/README.md#automatic-recovery) and [4K roughness sweeps](editor/README.md#roughness-sweeps) | More sweep parameters, blind trials and regression tests |
| [Instance simulation](editor/INSTANCE_RESEARCH.md) | Seeded particles, floor impacts, static baking, [opposing crowds and verified yields](editor/INSTANCE_RESEARCH.md#does-yielding-help-another-agent), local oMLX planning, proxy vision, stereo footsteps and decision logs | Scene collisions, saved simulation recipes, learned speed choice, physical sensory cues and motion samples |
| Render Wrangler | In-process CLI queue, per-job overrides, persistent job and frame checkpoints, [seeded still recovery](README.md#resuming-an-interrupted-still) with asset checks including HDRIs, [Studio A/B queue](editor/README.md#render-wrangler) with live additions, variants, reordering and automatic recovery | Recovery within a dolly frame, dependency tracking for queues without still checkpoints |
| Precision and delivery | [Fractional scene colors](README.md#color-and-lighting-precision), round-trip Sun Court clast tints and transforms, binary64 transport and NPY master, compensated sums, deterministic seeded workers, EXR export | Audit remaining scene writers and editor save paths for whole-channel rounding, decimal precision and linear color units. Compare seeded raw output across export and reload. |
| [Light-path reconstruction](README.md#garden-light-paths) | Seven camera-side RGB64 layers, separate filtering and detail recovery, a fixed high-sample window and raw reconstruction checks | Per-path guides through reflections and refraction, temporal validation and independent-seed checks for rare highlights |
| Camera and transforms | Camera and mesh matrices, thin lens, [spherical prescriptions](README.md#spherical-lens-files), [anamorphic, split-diopter and probe cameras](docs/specialty-lenses.md), curved blades, [internal iris](README.md#internal-iris), barrel clipping, resumable EXR dollies and [frame ranges at original speed](README.md#camera-dolly-and-exr-sequences) | Rotation and scale for analytic shapes and grids, [measured lens calibration and distorted reprojection](#physical-lenses-first) |
| [Quartz sand](#dry-sand-and-quartz) | Seeded surface grains on the bunny. [Sun Court](#sun-court-and-displaced-sand) adds packed grains, transport between chips and wavelength-dependent iron-stain absorption | Validate a single specimen's spectrum and bulk transport, resolve silhouettes and filter moving glints |
| [Geology](#geological-material-formation) | Stretched three-dimensional veins in a scattering solid, smooth dielectric gemstones and instanced amber | Fracture growth, mineral phases, inclusions, nested boundaries and held-out material histories |
| Direct lighting | Dome, sun and BRDF MIS, HDR next-event estimation, [stratified mesh sampling and luminous solids](README.md#incandescent-garden), physical rectangular area lights, incandescent temperature, working spot lights | Full-resolution sky distribution, instanced emitters and direct mesh lighting in fog |
| GGX | Visible normals, anisotropy, optional multiple scattering, measured copper, bronze and gold Fresnel | Standalone rough glass, mesh UV tangents and anisotropic multiple-scattering compensation |
| Surface and mesh detail | Procedural roughness, bump, albedo, curvature wear, smooth normals, rounded grid shells, studs and cylinders | Vertex colors, displacement, subdivision, mesh bevels and contact shading |
| [Texture mapping](README.md#uv-texture-mapping) | PLY UVs, analytic UVs, albedo and roughness maps, linear mipmaps and [anisotropic filtering](README.md#texture-filtering) for primary hits | Tangent-space normals, mirrored seams, triplanar mapping and secondary-ray footprints |
| Solid voxel scenes | Triangle voxelization, [sealed interior fill and ellipsoid cuts](README.md#carving-the-voxel-tiger), Mandelbrot sections, [per-cell tint and face patterns](README.md#celadon-blocks-and-the-gold-raven), column fill and occupancy skipping | Filter unresolved detail and compare solid grids with the source mesh at multiple distances |
| [Geometry instancing](#geometry-instancing) | Shared PLY meshes, per-placement transforms and material overrides, 30,000 pebbles and three lamps rendered in the 4K Garden | Scatter masks, motion tests, Blender collection instances and large foliage populations |
| [Volumetric fog](#volumetric-fog-and-density-grids) | [Homogeneous absorption, discrete voxel densities and bounded multiple scattering under HDR light](README.md#volumetric-fog), plus direct in-scattering from explicit lights | Sparse traversal, interpolation, mesh-emitter fog lighting and convergence studies |
| Subsurface scattering | Heterogeneous random walks, directional phase, rough boundaries, subsurface guides, translucent marble seams and directional stretch | Nested media, measured coefficients and imported volume fields |
| Denoising and color | OIDN surface and subsurface guides, [temporal reprojection](README.md#temporal-denoising) for camera dollies through static scenes, filmic display and sRGB | Moving objects, reflected and refracted motion, exposure controls and selectable view transforms |
| Sampling | Worker scheduling, mesh BVH cache, [full-pixel box integration](README.md#pixel-sampling), stable per-sample streams, adaptive sampling, [sparse replay, sun guiding and Fresnel splitting in sand](docs/scree-paths.md) | Rare indirect paths missed by the pilot, rough mineral exits, general path roulette and bias tests across seeds |
| [Spectral transport](#spectral-data-and-transport) | Sampled wavelengths through specialty lenses, quartz chips and stained sand. Measured conductor tables integrated into RGB | Spectral sources and metals, XYZ output, reference validation and [graded-index optics](#experimental-optics) |
| Blender | Separate F12 extension, scene camera and limited active camera, viewport references and attribute editing | Blender-authored triangles in memory, persistent scene reuse, compositor passes and previews |
| Specialized lighting | HDR dome sampling, sun extraction and [optional glass path splitting](README.md#indirect-glass-paths), [sphere targeting](README.md#caustic-sampling), [sphere manifold sampling](README.md#sphere-manifold-sampling) and [glass microfractures](#glass-microfractures) | Mesh caustics, reflective chains and multi-object specular chains |
| Diffuse research | Lambert and [qualitative Oren–Nayar](README.md#garden-harvest) | EON and Burley comparisons, basalt turntable and layered patina study |
| Neural research | Offline synthetic [copper history, alloy transfer and held-out brass tests](#embedding-experiments) | Calibrated real samples, unseen shapes and lighting, unresolved normal distributions and directional models |

## Next Garden studies

**Priority.** Finish measuring the engraved bunny and keep the physical camera first among new optical features. Use the same Garden, one Pretoria Gardens HDR sky, the fixed leaf occluders and a saved camera for each comparison. Change one variable per pair. Keep a separate calibration scene when a known source, geometry or spectrum is needed.

**Evidence to keep.** Save the scene, camera, seed, actual sample counts, build, worker count, timings, raw RGB64 arrays and 4K views at a common exposure. Label diagnostic crops and any exposure compensation. Judge the whole composition and the native pixels. Benchmark speed with isolated runs. Continue long renders at low priority on a limited worker budget while the workstation is in use. Include filtering in that budget.

### Open Garden validation

The [current Garden](scenes/garden_glass/quartz-triplet.vx) keeps the carved 224³ tiger, the gold raven, its seat and the three cuts. It has one grid. The secondary voxel ornaments, studded reliefs, side screens and foreground urn have been removed. A solid onyx pedestal supports the rear sculpture. The lower fence ends behind the bronze head, leaving her silhouette against blue. The open foreground reveals the amethyst and the reflections below the bust. Use the [scene generator](tools/garden_open.py) to preserve this layout when making new camera variants.

The [4K viewer](scenes/garden/paths.html) reads `images/garden_paths/open/`. Keep the earlier Garden controls separate. Removing the side screens changes illumination and reflections even on objects that stayed put.

| Study | What is established | What to check next |
| --- | --- | --- |
| Composition | Two 864 × 486 studies compared the fence placement under the same HDR sky. The lower fence was selected. | Inspect the right edge, cast shadows on the bronze and floor contact at native resolution. |
| [Triplet](queues/garden_sand.queue) and [Garden 44](queues/garden_optics.queue) | The first 4K pairs are complete at 192 samples per pixel. Each pair matches diameter, pixel filter, central exposure target and seed. | Judge the 4.3 mm portrait separately. Check whether the new iris keeps the engraved sites distinct without streaking the gold raven. |
| [Internal iris](queues/garden_iris.queue) | Three calibrated 3 mm views use seven curved blades and full-pixel integration. Garden 44i improved the edge targets in the [optical tests](#physical-lenses-first). | Compare Garden 44 rear versus internal stop, then the two internal prescriptions. Check image displacement, lost rays, noise and the falloff of detail from the bunny to the bronze before choosing a default. |
| [Engraved crystal](queues/garden_paths.queue) | Same camera and scene for the ordinary and separated 192-sample runs, the 512-sample exposure with extra crystal samples and the independent 2,048-sample reference. | Verify raw equality and layer sums on this composition. Score the reconstruction, then check that glints in the eye, ear and engraved base remain local. |

**Native 4K inspection.** At 3 mm the four-element camera separates the waves in the bronze hair and defines Venus’s profile more clearly than the triplet. The triplet resolves more individual engraving sites in the ears, while stretching the defocused gold highlights into streaks. In the 2 mm full-pixel pair, the opening around the raven is better defined, but the bird is still ahead of the focus plane. The 3 mm and 2 mm pairs also differ in pixel filtering. A comparison across those pairs cannot isolate aperture alone.

All four renders retained 1,592,524,800 primary samples each. The seven raw layers reconstructed within 2.28 × 10⁻¹³ per channel, and linear EXR luminance agreed with the float32 export of the reconstructed RGB64 array. Mean unfiltered luminance was 0.12305 and 0.12296 for the 3 mm triplet and Garden 44 respectively, and 0.12313 and 0.12281 at 2 mm. The 3 mm images resumed from checkpoints while the machine was under variable load. Do not use these timings to rank lenses.

**Focus test.** Compare the final two jobs of the [iris queue](queues/garden_iris.queue). Both use a 2 mm curved stop on Garden 44i. The film moves 0.501 mm to bring the focus plane from 866 to 727 mm. Keep the physical sensor width and camera pose fixed. Record the small change in framing and assess the engraving, raven, central sand grains and bronze curls at 1:1.

**Marble and fine detail.** The first completed rows at 192 samples show visible variance in Venus’s hair, face and shoulders. They are unfiltered and the three lenses shift the image slightly. Inspect the raw, subsurface, specular and reconstructed crops at matched framing. Repeat a fixed crop with an independent seed and a higher budget on the same camera. Test whether highlights persist and whether the filter preserves the nose, curls and the boundary of the cast shadow. Keep a separate record of true quartz glints on the central sand bunny.

### Physical lenses first

**Specialty designs.** [Three new compound cameras](README.md#specialty-compound-lenses) combine exact geometric surface intersections with dispersive glass, wavelength-dependent absorption and optional two-reflection ghosts. The [scene tests](docs/specialty-lenses.md) measured 1.368× central horizontal squeeze in Garden, separate focus at the tiger opening (495 mm) and rabbit (832 mm) with a +0.897 D split attachment, and a probe working distance of 26.83 mm at 0.189× magnification in Fallen Quartz. These are ray measurements. A future image comparison should check edge bokeh, the split transition, flare direction, noise from rare ghost paths and clearance around the physical probe.

**Working prototype.** The [air-spaced triplet](README.md#dry-quartz-and-a-physical-triplet) has a fixed 44.56 mm effective focal length. Rays cross six spherical faces with Snell refraction and Fresnel losses. The rear stop supports a circle, straight blades or circular arcs. Tests cover focus, aperture area and sampling weights, clipping, off-axis attenuation and spherical aberration. The original 4K sand views, prior to opening up the Garden, compared a thin lens and two seven-blade stops. At 192 samples per pixel, reducing the stop from 3 to 2 mm and increasing gain by 2.25× changed mean linear EXR luminance from 0.10614 to 0.10627. More of the stepped tiger and gold raven came into focus. Neither stop clipped rays in this shot. Keep the wider-field clipping test.

**Aperture calibration.** The [five-light test](README.md#aperture-calibration) holds diameter and gain fixed. Two unfiltered 4K exposures used 2,048 samples per pixel around the lights. Changing the five blades from straight to curvature 0.8 increased geometric area by 24.50% and integrated linear luminance of the central highlight by 24.18%. Its 80% energy diameter grew from 96.94 to 108.54 pixels. The two outer highlights grew from about 102 to 114 pixels. The sources were finite disks. This checks the sampled opening and radiometric response of the model. Calibration against a physical lens remains open.

**Interchangeable optics.** [Prescription files](README.md#spherical-lens-files) supply vertex positions, signed radii, indices and clear diameters. The ray tracer handles plane and spherical faces, including cemented interfaces. Tests check byte-equivalent raw pixels for the built-in and file-backed triplet, a plano-convex control, invalid prescriptions and queue invalidation. The [four-element design](data/lenses/garden-44.lens) was fitted by tracing bundles to two planes, with penalties for spread, field distortion, changes in magnification and insufficient clearance. It trades light transmission for better correction away from the centre.

**4K focus measurement.** The [five disks](tools/test_lens.py) are 0.34 mm across at a distance of 866 mm, in the Garden focus plane. The same seven-blade 3 mm stop and full-pixel integration were used for both lenses. The cameras compensate for changes in paraxial magnification and central irradiance. The table gives RMS radii in pixels from a 2,048-sample strip across the five targets, without denoising.

| Lens | Left | Mid-left | Centre | Mid-right | Right | Axial transmission before gain |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Triplet | 2.250 | 1.082 | 0.724 | 1.091 | 2.277 | 68.94% |
| Garden 44 | 0.847 | 0.718 | 0.707 | 0.717 | 0.845 | 56.91% |

The outer pair, about 80% of the way to the horizontal edges, had a 62.6% smaller mean RMS radius. Their centroids shifted inward by about five pixels. This measures geometric blur including the finite target and sensor pixels. It does not establish sharpness at every depth, physical diffraction limits or a photographic lens match.

**Internal aperture.** The [Open Garden camera](README.md#internal-iris) supports a physical iris between elements. A full disk enclosing the rear face projection remains in the sampling mixture, so first-order optics can guide rays without cropping the true pupil. A thick singlet regression checks the vertex-side intersection when rays originate behind the centre of a negative-radius face. The earlier intersection could block even the axial ray.

The [constant radiance test](source/ShaderUnitTest.cpp) uses 131,072 deterministic samples per position and proposal. The Garden 44 stop is at 5.54 mm with seven blades, 3 mm diameter and curvature 0.8. Flux includes zeros for rejected rays. Acceptance measures how many sensor samples pass the optics. The guided and uniform proposals estimate the same physical integral.

| Film position in mm | Guided flux | Uniform flux | Guided acceptance | Uniform acceptance |
| --- | ---: | ---: | ---: | ---: |
| 0, 0 | 0.995196 | 0.995087 | 70.18% | 6.92% |
| 17, −7 | 0.773778 | 0.774531 | 73.09% | 6.62% |
| 23, 13 | 0.617907 | 0.618735 | 76.05% | 6.68% |

The largest relative flux difference at these positions is 0.134%. These finite numerical comparisons also show real falloff toward the corner. The test repeats with straight blades, a circular stop and a second focus distance. Acceptance alone does not measure speed, variance or physical transmission.

**4K internal iris study.** Moving the 3 mm curved stop inside the original four-element design increased off-axis blur. [Garden 44i](data/lenses/garden-44i.lens) uses different radii and spacings at the same glass indices. The five targets occupy the same plane as the earlier focus study. All three shots use full-pixel sampling, 2,048 samples per pixel in the target strip, seven blades with curvature 0.8 and first-order compensation for exposure and framing.

| Configuration | Left | Mid-left | Centre | Mid-right | Right |
| --- | ---: | ---: | ---: | ---: | ---: |
| Garden 44 rear | 0.857 | 0.720 | 0.707 | 0.721 | 0.853 |
| Garden 44 internal | 0.953 | 0.772 | 0.707 | 0.766 | 0.940 |
| Garden 44i internal | 0.781 | 0.714 | 0.707 | 0.715 | 0.782 |

Mean outer RMS radius fell 17.4% from the original internal iris and 8.6% from the rear stop. The outer centroids moved about four pixels inward. These values include pixel phase, finite source size and Monte Carlo uncertainty. Central integrated luminance differed by up to 3.4% relative to the rear stop.

An independent reverse-ray check traces 32,768 samples from each film point and measures the weighted RMS footprint on the focus plane in equivalent pixels. This removes the target size and sensor pixel phase. For the two internal-iris designs the footprint at field slopes (0.39, 0) fell from 0.654 to 0.405 pixels and at (0.46, 0.25) from 1.919 to 0.135 pixels. The axial values were 0.00606 and 0.00609 pixels. These are geometric optics predictions before diffraction.

**Still to do**

1. Compare a centred doublet and a measured photographic lens. Check pupil positions, focal length, focus distance and field of view against independent measurements.
2. Test the pupil estimate across more lens designs and aperture sizes. Compare a uniform sky at fixed gain across f-numbers. Separate sensor cosine falloff, optical vignetting and barrel clipping. Measure the error from the paraxial texture footprint at the edge of the field.
3. Extend the [five-light aperture test](README.md#aperture-calibration) to corners, several focus distances, front and rear defocus and a focus sweep. Record blur diameter, lost energy, highlight shape, distortion and focus shift from spherical aberration. Repeat on the clock rim, engraved rabbit and out-of-focus bronze. Check a focus pull for changes in framing.
4. Support reprojection through the distorted lens before enabling temporal denoising with this camera. Validate sharp and defocused targets independently. Keep the thin lens as a control.
5. Extend the specialty lenses' lateral colour check to axial focus shifts across the field. Compare the d-line control and a slow dolly for unstable highlights. Evaluate coatings, higher-order ghosts, sensor reflections and diffraction separately against calibration images. The original triplet retains fixed indices.

### Light paths and the engraved bunny

**Implemented.** [Seven additive camera-side layers](README.md#garden-light-paths) preserve the raw estimator. They separate diffuse, specular, transmission, engraving, subsurface, emission and volume contributions. In the earlier Garden composition the 4K combined and separated runs at 192 samples per pixel produced identical raw arrays. The maximum per-channel difference between the raw layer sum and the master was 2.27 × 10⁻¹³. These checks establish reconstruction before filtering. The filtered image still needs a separate quality comparison.

- **Measure reconstruction.** Compare those two 192-sample filters to the unfiltered 2,048-sample run with an independent seed. Score the 512-sample Garden with its 672 × 672 window at 4,096 samples separately. That window has twice the reference budget. Use the [fixed regions](tools/compare_light_paths.py) for the eye and muzzle, ear, body, base, glass and entire frame. Report linear error, exposure error and how much of squared error comes from the brightest outliers. Repeat with additional seeds before changing defaults.
- **Keep the engraving distinct from noise.** Inspect outer sky reflections, light transmitted through the sphere and reflections at internal gaps individually. Measure which bright sites persist under repeat sampling. Test separate depth, normal and surface identity guides along reflected and refracted paths. The current layers share first-hit guides. Check that isolated glints survive without spreading bright noise into adjacent pixels.
- **Improve sampling.** Compare fixed windows with a separately sampled pilot that locates rare glints and difficult glass paths automatically. Keep pilot decisions independent of the final estimate. Check for bias against unclamped references and count the pilot cost. Track time and peak memory alongside error.
- **Validate motion.** Compare a locked camera with the [Garden dolly](#garden-dolly-and-temporal-stability), especially frames 0088–0089. Track reflected and refracted features, reject newly visible surfaces and measure trails. Fixed-pixel frame changes include camera motion and genuine highlight movement. Only the locked-camera control isolates sampling variation in a static scene.
- **Calibrate the engraving.** Follow the [microfracture study](#glass-microfractures) with measured site size, spacing and orientation, a controlled moving light and a known glass sample. Check the planar floor and the eye and muzzle masks from several angles. Test automatic feature selection on a second scan. Investigate depth-dependent beam focusing through the curved host and refracted direct light from small sources.

### Dry sand and quartz

**Implemented.** The [dry sand bunny](scenes/garden_glass/quartz-sand.vx) replaces wax on the large sculpture. The little rabbit inside the sphere remains an engraving. Grain colour, surface normals and roughness share an object-space field. Sparkle comes from the light and dielectric Fresnel. The silhouette is still the smooth mesh.

**Sampling across a moving grain field.** The legacy Garden jitter reached 70.54% of each pixel horizontally and 39.68% vertically. The optional [box filter](README.md#pixel-sampling) integrates a full pixel and centres its temporal visibility ray. The [sand test](tools/test_sand_motion.py) moves the camera by a quarter pixel along both axes between five views of a fixed plane. Each 320 × 180 candidate uses 128 samples per pixel. A separate 4K exposure at each pose contributes 576 samples per comparison pixel after averaging in linear light. All measurements use unfiltered RGB64.

| Sensor sampling | Mean luminance | Luminance MAE | Luminance RMSE | MAE of changes relative to reference |
| --- | ---: | ---: | ---: | ---: |
| Legacy | 0.426782 | 0.048432 | 0.089138 | 0.064925 |
| Box | 0.426838 | 0.015681 | 0.031503 | 0.023298 |

The mean absolute error in adjacent-frame changes fell 64.1% after subtracting the change in the reference pair. Both sets include physical camera movement. The reference is also sampled. This tests one grain scale and directional source. Check the engraved glass, grain glints and voxel silhouettes under the Garden sky before considering a default change.

1. Compare wax, rough diffuse sand and the current quartz mixture with the same lens. Include a close 4K view of the muzzle and a grazing view of the rim. Check grain size in physical units, shadow contrast and whether sun glints follow individual grains under a moving light.
2. Build a reference patch from explicitly shaped grains with a range of sizes and orientations. Trace masking, shadows, refraction, absorption and multiple scattering inside and between clear quartz and worn opaque grains. Compare brightness, colour and directional response to the surface approximation. Check energy under uniform illumination.
3. Resolve silhouette grains nearby. At a distance, filter the distribution of facet normals over the pixel footprint. Compare against supersampled geometry at several distances and during a slow dolly. Preserve aggregate highlight energy as individual glints become too small to resolve. Test whether a learned distribution improves on an analytic one using the [same held-out lights](#neural-shaders).

### Sun Court and displaced sand

**Implemented.** [Height fields](README.md#height-fields-and-sun-court) store signed binary64 heights. A 481 × 801 map gives the hall 768,000 triangles shared by camera, visibility and indirect rays. The sand reaches the midpoint of the copper Venus within 2 mm on the central vertical axis. [Regression tests](tools/test_height_field.py) compare a tilted, textured field to a separately triangulated PLY, exercise nonuniform and mirrored transforms, verify shadows behind a ridge and check that a changed map invalidates queue resume.

**HDR daylight test.** The [Sun Court queue](queues/brutalist.queue) uses one Kloofendal panorama. The measured views share the four-element Garden 44i, 51 mm sensor width, 3 mm internal stop, gain 385 and yaw 198° on the dome. Each uses 64 samples per pixel at 640 × 360 with seed 271828 and path-addressed draws. Depth zero includes direct sun and sky. Depth ten permits up to ten further surface interactions, including specular reflections. The neutral control changes the sand pigments at matching linear luminance.

| Mean unfiltered scene-linear luminance | Direct | Depth 10 | Depth 10, grey pigments |
| --- | ---: | ---: | ---: |
| Whole image | 0.07982 | 0.09584 | 0.09606 |
| Face | 0.05042 | 0.12861 | 0.12664 |
| Copper below the ribs | 0.02956 | 0.12878 | 0.12594 |
| Shaded step | 0.01829 | 0.02812 | 0.02815 |

Use the raw RGB64 arrays with weights (0.2126729, 0.7151522, 0.0721750). The three patches in row, column order are `[99:120,393:411]`, `[166:188,401:433]` and `[220:240,349:372]`. On the copper the mean RGB changes from (0.16622, 0.11616, 0.10406) with neutral sand to (0.20395, 0.11199, 0.07364) with golden sand. The bounce comparison includes every reflecting surface. The pigment control isolates the effect of sand colour at this viewpoint.

**Weathered Gusts.** The [4K scene](README.md#weathered-sun-court-in-4k) uses a 961 × 1601 height map with 3,072,000 triangles. Compared at the original sample locations, the finer ripples and slope relaxation change the bed by 3.1 mm RMS. The camera, Venus and single HDR dome keep their original transforms. Mesh chips break up the concrete edges. A common wear pattern changes both reflected colour and roughness.

**Copper patina.** [Aged Venus](README.md#aging-the-copper-venus) adds object-space oxide and verdigris coverage to measured copper, with curvature-dependent wear. The matched scenes differ only by `copperPatina`. [Regression tests](tools/test_copper_patina.py) check the zero setting, translation, repeatability across worker counts and invalid materials. Shader tests check reciprocity and the direction of wear.

**Measured mineral patina.** The optional [USGS profile](README.md#measured-mineral-patina) uses laboratory reflectance spectra of cuprite and malachite as proxies for deposits. The mineral area has a separate diffuse response. Tests cover the integrated RGB values, the original dielectric fraction, reciprocity, diffuse and specular separation, and the sampling density at full coverage. Measuring angular scattering on patinated copper, separating roughness by layer and relating corrosion to time or thickness remain open.

**Sun Court copper comparison.** Both [4K frames](scenes/brutalist/compare.html#detail) used 256 fixed samples per pixel, depth 10, seed 271828, two workers and the same Kloofendal HDR dome and physical lens. With the same patch coordinates as above multiplied by six, mean unfiltered scene-linear luminance changed from 0.12974 to 0.07539 on the face and from 0.12690 to 0.04063 below the ribs at `copperPatina = 0.625`. The shaded step changed from 0.02786 to 0.02681. The comparison shows the response at one view and exposure. It does not establish optical accuracy against a measured sample.

**Upper roof and indirect illumination.** The [roof study](README.md#sun-court-under-a-concrete-roof) keeps the lens, exposure, geometry below the roof and HDRI fixed. All four runs used 3840 × 2160, 256 samples per pixel, path sampling and seed 271828. The [analysis](tools/compare_sun_court.py) uses mean unfiltered RGB64 luminance and the same patches as the previous 4K test.

| Region | Original patina | USGS minerals | Minerals under roof, direct | Minerals under roof, depth 10 | Indirect share under roof |
| --- | ---: | ---: | ---: | ---: | ---: |
| Frame | 0.08523 | 0.08473 | 0.02765 | 0.03321 | 16.7% |
| Face | 0.07539 | 0.07087 | 0.01624 | 0.03591 | 54.8% |
| Below ribs | 0.04063 | 0.03616 | 0.00906 | 0.01821 | 50.2% |
| Shaded step | 0.02681 | 0.02666 | 0.01157 | 0.01516 | 23.7% |

The first two columns compare the full patina models in the open court. The roof lowers mean frame luminance by 60.8% relative to the open mineral version. The indirect share is the depth-ten minus direct mean divided by the depth-ten mean under that roof. It includes both diffuse and glossy paths from all surfaces. The unfiltered difference was nonnegative in every channel. Adding it back to direct light reconstructed the depth-ten array within 2.8 × 10⁻¹⁷ per channel. This checks the arithmetic on the matched frames. It does not measure convergence.

**Ten versus twenty bounces.** The [paired roof test](README.md#ten-versus-twenty-bounces) used the same executable, two workers, 3840 × 2160, 256 samples per pixel and path seed 271828. The fresh ten-bounce run reproduced the earlier RGB64 array, EXR and PNG byte for byte. Twenty bounces took 3 h 56 min 03 s versus 3 h 22 min 43 s at ten (+16.4% elapsed, +17.8% process CPU time, +17.0% rays). Other work shared the machine. Mean unfiltered luminance rose by 0.00000121% over the frame and 0.00000196% on the face. Of 8,294,400 display pixels, 333 changed by one 8-bit level at most. None changed in the face, rib or step regions. Keep ten for this view. One paired seed cannot establish convergence.

**Fallen Venus.** The [sand study](README.md#fallen-venus) rotates the scan into a drift and uses its upper surface to support a separate quartz mesh. A second frame omits just that mesh. The static model limits slopes along eight directions and discards runoff. It does not accumulate sand under overhangs. The 1.5 mm procedural grains vary colour, roughness and shading normals without adding separate grain geometry.

**Buried stones and quartz.** [Fallen Grit](README.md#buried-stones-and-quartz) places 1,757 pebbles and 321 faceted quartz chips across the dunes. A 4 mm projection of the copper supports eroded deposits and 7,861 separate grains. The [geometry tests](tools/test_brutalist_grit.py) check terrain contact, paired mesh edges, seated deposit boundaries and contact with the scan. The opaque milky chips serve as a control.

**Translucent quartz.** [Fallen Quartz](README.md#translucent-quartz) adds rough refraction and heterogeneous subsurface scattering to the same 321 chips and 1,493 grains on Venus. The nominal 2.4 mm mean free path is an estimate. A [transport test](tools/test_quartz.cpp) exposed repeated random draws between entry and the first free flight. The path sampler now separates those draws for all subsurface materials, changing seeded results.

**Sand returning light into quartz.** The [local air-gap model](source/Subsurface.cpp) samples the dry sand shader and allows repeated reflection and re-entry at a buried quartz facet. Copper remains absorbing at these contacts. In a numerical test with 16 paired probes per floor chip, 2,372 of 5,136 paths escaped only with sand return enabled. Paths already escaping retained identical RGB weights. These counts describe the chosen probes and do not measure scene brightness.

**Direct mineral contacts and lateral scattering.** [Fallen Quartz](README.md#translucent-quartz) traces buried paths across [individual grains and air pores](source/SandPacking.cpp). The refractive index at the contact determines whether a path enters the bed. In 5,136 floor probes with the surface closed and returns restricted to the same chip, 680 re-entry events involved more than one grain and 234 probes subsequently escaped after such a return. The largest distance between exit and re-entry was 7.27 mm. A separate 24,000-probe test of an index-matched half-space returned 15.396% after one scatter, against 15.343% analytically.

**Transport between chips and through exposed sand.** [Fallen Quartz](scenes/brutalist/fallen-quartz.vx) enables `sandSurfaceTransport`. A path can cross the packed bed into another chip, emerge through the triangulated surface or enter the bed from air. The [numerical tests](tools/test_quartz.cpp) check the destination material, straight transmission through pores, rough mineral exits and occlusion by gravel. With the original 1.68 mm diameter grains and procedural chip optics, 2,134 of 20,544 paths launched from all 321 floor chips exited through sand. The reverse test produced 288 chip entries from 5,136 launches. A separate test aimed 8,192 paths from buried facets of `stone1869` towards `stone1942`. The latter was the last chip visited by 135 paths, of which 21 escaped through its exposed faces.

**Measurement-based mineral optics.** The [new profiles](data/spectra/README.md#quartz-and-sand) use retrieved crystalline quartz absorption and model the scattering of spherical fluid inclusions in three RGB bands. A separate 550 nm quartz sand fit reproduces whole-grain albedo 0.94990 against 0.95 and forward cosine 0.11675 against 0.1155. The 310 µm packing gave 49.84% pore space in 100,000 probes. The new scene produced 678 sand exits and 35 reverse entries with the launch counts above. No targeted path ended at the second chip across the 5.16 mm minimum sampled separation, even with the previous chip walk restored. In a separate 50 µm gap test, 1,835 of 2,048 paths transferred and 1,292 escaped through the second chip. The bed changed in both geometry and optical properties. These counts depend on the launch conditions and do not measure image brightness.

**Iron-stained quartz.** [Fallen Quartz](scenes/brutalist/fallen-quartz.vx) uses [measured limonite optical constants](data/spectra/README.md#iron-stained-sand) in a thin absorbing layer on about 42% of the packed grains. The layer filters the accumulated path length over 380–780 nm before conversion to RGB. The [numerical fit](tools/sand_stain_fit.h) targets the low end of a published pale dune sand red fraction of 0.404–0.446. An independent seed gave 0.4065 over 20,000 launches. With and without the stain, 5,136 matched bed launches in the scene gave the same trajectory counts. Their summed exit weights retained 75.9% red, 60.0% green and 42.4% blue relative to neutral quartz. These tests use no scene lighting or images.

**Open.** Compare Fallen Venus, Fallen Grit and Fallen Quartz in 4K under the same HDRI with the same updated build. Isolate grain size, contact, chip optics and sand optics. Toggle only `sandStain` for the iron comparison. Measure cost and noise near the surface. Check thin edges, shadows, denoising and transitions near hair and folds. Obtain angular scattering, absorption and reflectance spectra for one sample of iron-stained sand. Test patchy clay coatings and their effect on interface scattering. Reproduce the independent 650 nm dry-bed experiment at its grain sizes. Investigate overlapping deposits and cavities below overhangs. Repeat the depth comparison across seeds. Compare the [broken crests](scenes/brutalist/gusts.vx) with measured ripple spacing in a real sheltered site. The current drift shapes use procedural waves with slope relaxation. A wind and sediment simulation remains a separate research question.

### Caustics through meshes and multiple interfaces

The existing solver handles a sphere. The [Garden Relief result](README.md#sphere-manifold-sampling) improved global error while slightly increasing error at the glass base. Keep the method optional. Repeat the isolated sphere and diffuse receiver across seeds before generalizing.

Extend the solver to finite triangle faces. Start with a parallel slab and prism, then solve entry and exit chains through closed meshes and instances. Progress to multiple refracting solids, nested interfaces and mixed reflection and transmission. Validate face boundaries, occlusion, total internal reflection, path-space Jacobians and MIS against independent high-sample runs. Compare golden light through amber onto pale marble and violet patterns beneath amethyst. Measure the position, colour and integrated energy of each caustic across seeds. Include failed solves and wall time. Test RGB absorption first, then repeat with [spectral transport](#wavelength-dependent-transport) to isolate dispersion.

### Wavelength-dependent transport

[Fallen Quartz](scenes/brutalist/fallen-quartz.vx) now carries a sampled wavelength through dispersive boundaries, chip scattering, stained sand and chip transfers. In 20,544 chip launches distributed over 450, 550 and 650 nm, 479 exited through sand. Another 5,136 bed launches produced 26 chip entries. These are connectivity counts. The [1.2 million path sand measurement](data/spectra/quartz-transport.md#numerical-checks) gave a red fraction of 0.40236 with standard error 0.00157, close to the 0.404 field endpoint. Keep the RGB results above as separate controls.

Extend the [spectral work](#spectral-data-and-transport) to light sources and metals. Use a prism and thickness wedges as controls before testing chromatic caustics and coloured gemstone shadows. Measure convergence in XYZ and separate measured spectra from estimates derived from the Garden RGB sky.

### Geological material formation

The [marble study](README.md#rose-quartz-and-amber) varies density, absorption and scattering colour in stretched veins. Grow branching fractures through an object-space volume with a fixed seed and history. Nucleate crystals along fracture boundaries, trap inclusions and impurities, and give each mineral phase its own absorption, scattering and refractive index. Resolve nested boundaries and verify path lengths through a known layered cut before trying irregular seams.

Compare the same cut through pale blue stone, translucent pink seams and clear quartz. Track grain size, vein continuity and attenuation with thickness. Compare procedural growth with separate [material, environment and history embeddings](#embedding-experiments) on a held-out cut under new skies. Keep the lighting calculation in the renderer.

## Render Wrangler

The [initial implementation](https://github.com/vxm/vxR/commit/9dcdea75b887d2dd3683e0ad1428ed4fe2b2ec6a) replaced the external render loop with an ordered queue in one vxR process. It validates the job list before work begins and releases each scene before loading the next. The [Garden Court queue](queues/garden.queue) compares four HDR environments with fixed geometry and camera settings.

[Persistent resume](README.md#resuming-a-render-queue) records completed jobs and individual dolly frames. An unsuccessful retry that encounters an existing EXR preserves the previous checkpoint. Stateful animations replay as a unit and keep separate numbered outputs for each frame. The [queue tests](tools/test_queue.py) interrupt a live process, check for altered or missing files and verify that completed outputs survive unchanged.

**Seeded still recovery is implemented.** The [per-still journal](README.md#resuming-an-interrupted-still) flushes completed spans of 64 pixels. It preserves binary64 radiance, opacity, first-hit guides, seven optional paths, confidence values, sample counts, performance counters and elapsed sampling time. It rejects mismatched inputs and damaged complete records. A partial trailing record is discarded after earlier records pass validation. Use the same executable and render inputs to resume with a different worker count.

The [interruption test](tools/test_still_checkpoint.py) stops two workers, simulates a torn append and resumes with one worker. It verified byte equality of the RGB64 master, all seven layers and reconstruction against an uninterrupted run, plus identical counters with a higher-budget detail window. The queue test also covers an incomplete last span, re-export, changed EXR lighting and a replaced lens file. At 3840 × 2160 the current format requires about 309 MB with no filters or layers, 707 MB with guides alone, or 2.30 GB with guides and separated paths.

**4K recovery in use.** The triplet and Garden 44 shots resumed with four workers each after starting with two. The renderer restored all 3,522,368 and 3,533,888 saved pixels respectively and continued sampling. The batch switched from five concurrent copies of the Garden to two, retaining the eight-worker limit and queuing the other shots on disk. The smaller interruption test establishes byte agreement. The live 4K recovery verifies continuity and record counts.

**Remaining recovery work**

- Extend pixel recovery to a dolly frame. An interruption at 93.5% of Garden frame 0088 required restarting that frame. Current dolly checkpoints cover completed frames only.
- Measure checkpoint overhead in an isolated run. Repeat the 4K byte comparison with a conventional queue still and separated paths. Test disk exhaustion and power loss separately from an explicit pause. Keep queue recovery opt-in while measuring storage and overhead.
- Track all external dependencies in ordinary queues too. Explore live changes to a shared CPU budget across simultaneous jobs and filtering. Compare raw output against a fixed worker count. Consider a memory limit as well as a worker limit. Concurrent jobs duplicate the scene and each film can grow during filtering.

## vxR Studio and A/B testing

**The aim** is to make a scene double as a repeatable experiment. An artist should be able to ask “If I roughen these two statues, does the glint on the third one change?”, try it without disturbing the scene, and hand someone else the exact test. Keep the result, the evidence and the decision together, including the beautiful ideas that failed.

**Studio workflow.** [Six workspaces](editor/README.md#workspaces) share one scene. Scene, Shaders and Nodes support linked placements, material presets, validated batch assignments and connection inspection. Render includes Scope stills through 4096 × 1716. Crowds and Agents expose simulation presets, agent selection, the room, speech timing and memory. Baking a crowd or particles saves static instances.

**Scene storage.** [VXB 1](editor/SCENE_FORMAT.md) stores the original text and a checksummed binary64 field index. Studio can open, save and convert both formats. The renderer consumes ordinary text snapshots. The 10,059-node Fallen Venus study survived a binary round trip back to byte-identical text. Assets, experiments and simulation logs remain external.

**Next storage experiments.** The [first document benchmark](editor/SCENE_FORMAT.md#inspect-a-scene-without-opening-a-window) shows the extra validation cost. Test independently bounds-checked index reads before attempting a faster load path. Introduce stable node identities and test rename, duplication, deletion and undo before attaching saved card layouts or lab recipes. Test whether a reopened crowd recipe reproduces the same tick and whether agent memory replays against the right log. Require explicit version handling and safe preservation of unfamiliar data. Extend A/B and sweep framing to Scope and test synchronized pixels before offering wide comparisons.

**Available today.** [Studio's A/B workspace](editor/README.md#ab-workspace) pins a scene and varies base GGX roughness on a selection or a shared shader. Studio lists affected nodes, runs matched previews or native 4K renders, checks both controls in local mode, saves marks and allows a tested edit to be applied in one undo step. Trials reopen in Studio and replay from the command line. [Wrangler](editor/README.md#render-wrangler) runs the comparisons inside Studio. [Build benchmarks](tools/ab_bench.py), [layer comparisons](tools/compare_light_paths.py) and [path diagnostics](tools/compare_path_trace.py) remain separate tools.

**Group control.** Two [Copper Court](editor/examples/Copper-Court.vx) scene files differed only by the two saved-group comments. At 512 × 288, eight samples per pixel, seed 271828 and two workers, their unfiltered RGB64 NPY files matched byte for byte.

### First milestone — Copper Court results

**Implemented and tested in Studio.** Would roughening the two linked statues soften their highlights and change the light on the untouched Venus? We pinned the full scene with **Linked pair** selected. Shared mode identified the third Venus and the invisible prototype as additional shader users. Local mode gave only the two selected placements a copy of the copper shader. We changed its base roughness from 0.33 to 0.48 and kept the lens, HDRI, geometry and remaining shader parameters fixed.

The four sequential 640 × 360 previews used 16 samples per pixel, seed 271828 and two workers. The A/A repeat and unchanged 0.33 shader copy matched A byte for byte in RGB64. A separate command-line replay reproduced both A and B NPY files byte for byte. The live checks covered wipe, signed differences, saved marks after restart, cancellation, applying B and undoing it. The original scene file remained unchanged.

| 9 × 9 patch center from top left | A mean Y | B mean Y | B − A |
| --- | ---: | ---: | ---: |
| Central statue highlight (276, 148) | 2.137644 | 1.272031 | −0.865613 |
| Original Venus cheek (402, 110) | 0.138461 | 0.140513 | +0.002052 |
| Shaded sand (235, 263) | 0.055878 | 0.058057 | +0.002179 |

The smoother copper preserved sharper reflections in the folds. The rougher variant spread the highlight and softened the faces. The measurements use unclipped linear RGB64 with Y weights (0.2126, 0.7152, 0.0722). Repeating the same seed checks reproducibility. The small cheek and sand differences still need independent seed pairs before we can attribute them to indirect illumination.

### Copper Court at native 4K

We promoted the same pin to 3840 × 2160. Only resolution changed in the render settings. A took 779.9 s, the repeat 829.7 s, the unchanged local copy 742.7 s and B 834.8 s. The four processes took 53.1 minutes in total, including loading and export. Both controls matched A byte for byte in RGB64, EXR and PNG. The 54 × 54 regions cover the same part of the image as the preview marks.

| Patch center from top left | A mean Y | B mean Y | B − A |
| --- | ---: | ---: | ---: |
| Central statue highlight (1659, 891) | 1.817344 | 1.196823 | −0.620522 |
| Original Venus cheek (2415, 663) | 0.128071 | 0.128341 | +0.000271 |
| Shaded sand (1413, 1581) | 0.062353 | 0.061014 | −0.001339 |

We inspected the same crops side by side at 100% and 200%. B softened the glints across the face and reduced the marked highlight by 34.1%. A kept clearer reflections in the drapery. Whole-frame mean linear Y rose from 0.101038 to 0.103047. The sand difference changed sign from the preview, so keep the indirect-light question open until we have independent seed pairs.

**Live rendering.** A subsequent test used interleaved pixels for early whole-frame feedback in Render Preview and A/B. Both 640 × 360 RGB64 variants matched the original previews byte for byte. The viewer showed the full composition by 5.5% in a separate 4K run. We stopped that test through an attached viewer and verified it stayed incomplete. The live mean and peak use finished RGB64 pixels, before display mapping. The peak can rise long after the mean appears stable.

**Pause and resume.** Studio now checkpoints interleaved stills for Render Preview and A/B. [Pause and Quit](editor/README.md#pause-and-resume) waits for the current stage to save before exiting. On resume, Studio verifies the pinned inputs, completed stages and active checkpoint. The [renderer interruption test](tools/test_live_checkpoint.py) checks a process restart, a changed seed, an incompatible checkpoint layout and re-export. The [trial tests](editor/test_abtrial.mm) cover changed inputs and controls, locking, repeated pause and stop during verification.

**Copper Court recovery test.** We ran the 3840 × 2160 linked pair at 16 samples per pixel with seed 271828 and two workers. Quitting and reopening Studio twice during A restored 1,223,224 and then 4,912,200 pixels. Pause and Quit preserved the finished A, its elapsed time, all three measurement patches and 653,040 pixels of the A/A repeat. A final restart restored 505,320 pixels of B after validating all nine files from the previous stages.

All twelve output files across A, repeat, shader binding control and B matched the uninterrupted run byte for byte, including the raw RGB64 NPYs, EXRs and PNGs. The independent 640 × 360 preview also matched after restoring 52,600 pixels. This test used explicit pauses.

**[Automatic recovery](editor/README.md#automatic-recovery).** Reopening Studio continues the most recent interrupted preview or A/B run from this checkout. Studio waits for the previous writer to exit, checks the saved inputs and completed stages, then restores the active stage. Explicitly paused jobs stay paused. Live checkpoints request a storage flush after two seconds or 8 MiB of new data and at completion.

We repeated the same Copper Court 4K test without pressing Pause. After we forced Studio to exit during A, it restored 292,560 pixels on launch. We then terminated both processes and cut the final checkpoint record in half to simulate an interrupted write. All 39,117 complete records survived, restoring 2,347,016 pixels. Further restarts recovered 840,600 pixels of the repeat and 348,960 pixels of B. Studio kept all three measurement patches and verified the nine completed files before continuing B.

All twelve recovered 4K files matched the uninterrupted run byte for byte across the RGB64 masters, EXRs and PNGs. We checked the three readings in Pair view and jumped to the copper highlight at 100% linked zoom. A separate 640 × 360 preview recovered 145,280 pixels and matched the uninterrupted preview in all three formats.

**[Render Wrangler in Studio](editor/README.md#render-wrangler).** The CLI and Studio share ordered job dispatch. Studio pins an independent recipe per comparison at enqueue time. The queue runs with two workers, shows live energy and progress, estimates raw master storage and supports reviewing a completed comparison while the next one renders. Reopening Studio after a crash verifies the completed jobs and resumes the active stage before moving on. A manual pause holds the entire queue.

The [queue test](editor/test_abqueue.mm) runs three comparisons through a disposable renderer. It forces an exit in the second comparison and again during verification, checks all eleven stage launches in order, and exercises recovery when the result reached disk before the queue advanced. A changed recipe or replaced output blocks continuation.

**Live queue editing.** Add a comparison during a run or open **New variant…** from any verified pin. Drag, use ⌥↑ or ⌥↓, or choose **Run next** to change the waiting order. The current comparison keeps its renderer and checkpoint. Wrangler publishes changes by job ID, protects the active and completed rows and reads the new order between comparisons. The regression tests force an exit after a live reorder and check a slow addition that outlasts the final image export, including an explicit pause.

In the live interface, a four-preview conductor test finished in the edited roughness order 0.388, 0.62, 0.29, 0.12. All 42 recorded output digests matched. All ten baseline and control images agreed byte for byte across RGB64, EXR and PNG. Reopening Studio preserved the order and completion state.

**Live additions during a 4K render.** We started [GGX conductors](scenes/ggx_conductors.vx) with copper roughness 0.238 → 0.388 at 3840 × 2160. During A we added two more 4K comparisons, then promoted a Copper Court preview from last to next during the repeat. Each active renderer kept its process ID through the edits. After 0.388, Wrangler rendered Copper Court at 0.42, then the 4K copper variants at 0.56 and 0.135. All 39 outputs from the 13 new stages passed their digest checks. The seven 4K baselines and controls matched byte for byte in each format. The original two saved Copper Court rows stayed in place. Studio reopened with all six rows saved in the edited order.

**Live Copper Court queue test.** We queued two native 3840 × 2160 comparisons at 16 samples per pixel, seed 271828 and two workers. The first changed the linked pair from roughness 0.33 to 0.48. The second changed the shared copper shader from 0.33 to 0.21. Each kept three 54 × 54 measurement patches.

During the first baseline, a forced Studio exit restored 648,000 pixels. Pause and Quit held the whole queue until an explicit resume restored 765,416 pixels. Terminating both Studio and the renderer then restored 2,767,200 pixels. We reviewed the first pair while the second rendered. Terminating both processes again during the second comparison's A/A repeat restored 347,880 pixels. The first comparison and second baseline kept their original timestamps. Both jobs finished. All 21 files passed their recorded digest checks. All 18 with an uninterrupted reference matched byte for byte, including the interrupted RGB64 masters. The new shared B had no prior reference.

At (1659, 890) the central highlight's mean linear Y was 1.8175 in A, 1.1984 in the rougher local B and 2.3358 in the smoother shared B. The latter showed sharper reflections across all three statues. Compare each variant with A separately because the two edits affect different sets of objects.

### Copper sphere roughness sweep

**Implemented and measured.** The [sweep workspace](editor/README.md#roughness-sweeps) queues 2–15 values, verifies each pair against the same pin and shows a synchronized contact sheet. In [GGX conductors](scenes/ggx_conductors.vx), only the right-hand sphere uses `sample_copper`. We kept A at 0.238 and changed the shared shader in steps of 0.1. Every B rendered at 3840 × 2160 with 16 spp, two workers and seed 271828. Wrangler validated and reused the saved A and repeat. All 63 output hashes passed. The seven B processes took 1,005.9 seconds in total, excluding queue validation and control copying.

| Roughness | Seconds for B | Highlight mean Y | Full-frame RGB64 RMSE vs A |
| ---: | ---: | ---: | ---: |
| 0.238 (A) | reused | 0.31213 | 0 |
| 0.1 | 133.7 | 0.32018 | 0.01282 |
| 0.2 | 132.4 | 0.31674 | 0.00777 |
| 0.3 | 135.6 | 0.29598 | 0.00859 |
| 0.4 | 140.4 | 0.25481 | 0.01204 |
| 0.5 | 139.0 | 0.20511 | 0.01536 |
| 0.6 | 160.1 | 0.15830 | 0.01840 |
| 0.7 | 164.6 | 0.12438 | 0.02122 |

The 54 × 54 patch centered at (2925, 571) covers the upper reflection. We checked both 4K exports against the linear NPY masters. Reflected detail is sharp at 0.1, still legible at 0.2 and broad by 0.4. The patch gets dimmer as the highlight spreads. One patch cannot measure total reflected energy. RMSE here measures material change. A single timed run per setting cannot establish a speed trend.

### Scene connections and instance research

**Available in Studio.** A [node editor](editor/README.md#scene-nodes) exposes shader, mesh prototype, image and grid links. It shares document selection and undo with the viewport. [Particle Lab and Crowd Lab](editor/README.md#particle-and-crowd-labs) share a 120 Hz clock and immutable instance snapshots. Both can bake one tick as ordinary placements. We verified shader reassignment, restoring an inherited material, timeline replay and undoing entire batches in Copper Court.

**First controlled result.** With 64 agents, radius 0.14, speed 1.4 and seed 271828, 48 discs cleared a 0.9-unit door in five seconds. All 64 cleared a 3.4-unit opening. This measures a flat, idealized doorway with fixed priority. Particles currently collide only with the test floor.

**Neural yielding experiment.** In [24 held-out doorway runs](editor/INSTANCE_RESEARCH.md#neural-yielding-experiment), a small network using agent, surroundings and motion history predicted at least 25% mean loss of forward progress over the next 100 ms with 93.0% precision and 95.1% recall. For agents with less than 1% mean loss in the preceding 100 ms, history improved recall from 60.3% to 70.3%. A fixed rule translates the prediction into up to 40% voluntary braking. The existing contact solver still decides which movements are possible.

**Trade-off.** With braking, mean solver correction per agent fell from 0.813 to 0.478 scene units and RMS acceleration fell from 9.39 to 7.79 units/s². In five seconds 1,081 of 1,152 agents crossed, down from 1,096 under the original rules. Keep the rules as the baseline. The model learned to anticipate a synthetic solver's constraints. Human yielding behavior remains an open question.

**Who gained time?** [Crowd Lab](editor/README.md#opposing-traffic-and-local-planning) now tests one short brake at a time against an unchanged copy of the same state. In 12 opposing runs, 517 of 576 crossed under the cooperative policy, compared with 514 under the rules. One-way traffic lost one crossing. The learned benefit score alone predicted rare events poorly. Keep verifying proposed actions with physics and compare the ranking against random choice among verified actions. Test longer delays, multiple doorways, varying priorities and how often the same individual bears the cost.

**Local perception.** A [small oMLX experiment](editor/INSTANCE_RESEARCH.md#local-planning-with-omlx) pits decisions based on measured consequences against choices made from a first-person proxy image and two footstep intensity levels. Plans, choices and observations are logged locally and independent of render threads. One layout established that the interfaces work. Whether the models use the cues reliably remains open.

**Collective decisions.** [The meeting](editor/meeting/README.md) runs separately from Studio. Four people share evidence, can repair a missed report and vote privately. In one paired test through the local Rocket-Next API, the chair requested a repeat only when a trolley masked the report. Everyone then had all four facts. Both initial ballots still picked a noisy venue 4–0. A scripted objection changed one vote. The simulator held the decision. Reversing the two response options changed 16 of 18 individual first picks. The rules baseline chose the quiet venue in both runs.

**Free-form speech.** In [four local discussions](editor/meeting/README.md#what-changed-after-discussion) the agents wrote their own remarks. No agent changed their initial vote after hearing everyone. Bea selected the quiet Atrium once in a replay with only her own remarks. Omitting any one other speaker still left her voting for the Garden. All 51 ballot evaluations, including controls, favored the first option in each individual pass. Combining the two orders mitigates a fixed position preference but cannot establish persuasion.

**Private beliefs.** The [source and confidence experiment](editor/INSTANCE_RESEARCH.md#which-evidence-changes-a-private-decision) tracks who heard each record and counts an origin only once. A delayed report changed the chair's rule recommendation only when the copy arrived. The [replay](editor/meeting/README.md#private-beliefs) varies the notice's reliability and removes evidence one source at a time. All 72 combined model ballots still favored the Garden in two runs. Each individual scoring pass selected the first option.

**Sight and hearing in Studio.** [Interaction Lab](editor/README.md#interaction-lab) runs four matched offline trials of the private-belief meeting. A divider affects neither channel, sight alone, sound alone or both. The head test gives 100%, 50% and 0% visibility for Nico at an open table, 142 cm and 178 cm. With the trolley masking speech, losing the visual cue stops Mara from asking for clarification. She keeps the Garden recommendation unless Bea relays the notice independently. With an extra 9 dB of noise, the acoustic estimate puts Bea’s sound check below Ivo’s threshold. He waits. These are simulated rule decisions. The original words and ballots remain archived.

**Simulation time and perception.** A [shared 120 Hz clock](editor/SimulationClock.h) now timestamps individual meeting events, crowd choices and particle frames. [Interaction Lab](editor/README.md#reaction-times-and-interruptions) schedules speech, geometric travel time, listener-specific overlap, reaction delays and missed slots. The recordings have no measured speech timings. In the synthetic 142 cm test, a 600 ms delay from Mara and a 500 ms early start from Ivo leave the outcome unchanged individually. Together they obscure 307 ms of her request at Bea’s seat. Bea withholds the relay and Mara keeps the Garden. Scheduled delivery rescues a missed request but cannot guarantee that the relay itself is heard. This is a rule-based sensitivity test. The agents' archived language-model choices are unchanged.

**Learned turn taking.** [Interaction Lab](editor/README.md#learning-when-to-yield-or-ask-again) compares the original rules, learned yielding, learned repeat requests, both together and an always-respond control. Two [small offline networks](editor/ConversationTraining.md) use local cues. In 13 matched timing cases Mara received the notice in 6 under the original rules and 12 with both networks at 142 cm with the trolley. At 178 cm without the trolley the counts were 0 and 12. Always responding tied those outcomes. In heavy noise the networks skipped 12 futile questions. The replay logs record observations, actions, waits and evidence transfers. The roles, timing and room remain scripted.

**Predicting turn endings.** [Interaction Lab](editor/README.md#predicting-the-end-of-a-turn) varies actual speech lengths independently of the agents' estimates. Two small classifiers use elapsed time alone or elapsed time plus synthetic changes in pitch, rate and mouth opening. In [300 matched validation cases](editor/EndingTraining.md#paired-meeting-results) cue-based handoffs saved 126 ms per meeting on average, with 296 notices delivered. Always yielding delivered 300. The elapsed control saved 5 ms and also delivered 300. Temporary dips still caused false starts. Real speech and facial motion remain untested.

**Interruption repair and private goals.** [Interaction Lab](editor/README.md#recognizing-an-interruption-and-giving-the-floor-back) now checks for continued speech after an early start. Ivo and Nico can give the floor back, wait for silence and resume. Their private priorities change how long they require strong evidence. The [matched replay](editor/RepairTraining.md#replay-of-the-four-missed-notices) recovered all four previously missed notices with neutral goals and preserved the 296 successful deliveries. Pressing ahead recovered none of the four despite the same initial detections. In 300 further synthetic runs neutral repair recovered two misses. The priorities are configured and the signals simulated.

**Inferring private priorities.** [Interaction Lab observers](editor/README.md#inferring-private-priorities) now estimate an incoming speaker's priority from local overlap duration and who stopped first. In [four archived cases under three priorities](editor/IntentTraining.md#four-missed-notices), observers identified six priorities correctly and abstained on six. A 150 ms stop could indicate either neutral timing or a protective response. In a wider synthetic holdout the model answered only 239 of 52,575 usable observations, with 237 correct. The estimates are logged separately and do not affect decisions.

**Persistent beliefs.** [Interaction Lab](editor/README.md#remembering-other-speakers) saves separate observer histories across explicitly accepted performances. Seeds count once per series. In [3,600 paired sequences](editor/IntentTraining.md#independent-sequences) memory improved probability estimates for stable goals and worsened them when goals changed every six meetings. At the switch, 27 of 32 confident forecasts still favoured the preceding goal. Saved beliefs do not drive the dialogue or vote.

**Voiced meetings.** [Interaction Lab](editor/README.md#play-a-voiced-meeting) plays four local voices on the simulation clock. A stereo source mix preserves overlap, lost turns, pauses and resumptions. With Give floor back on performance 99500042 Nico stops after 200 ms, waits 925 ms and then finishes his line. The short script represents simulated actions. The original transcript remains separate.

**Listening from each seat.** [Hear as](editor/README.md#listening-from-a-seat) replays the same voices with propagation delay, stereo direction, room and trolley noise and single-band divider attenuation. A/B bypass changes only sound paths. With Predict endings on 99500042, Nico speaks across the last 1.106 s of Bea’s warning. At Mara the 142 cm screen cuts Nico by 1.13 dB and the warning stays below the required coverage. In a separate scheduled replay a 178 cm divider cuts Nico by 13.64 dB. Coverage rises from 63.1% to 100%, and the open and divided simulations recommend Garden and Atrium respectively. The model estimates audibility from timing and signal levels. Feedback from measured speech cues remains open.

**Next timing work.** Compare different rates of forgetting on unseen sequences. Separate changes of intention from missing cues and test when an observer should ask instead of acting on an older belief. Rotate listener and witness roles. Test whether speakers request a repeat when a handback comes too late. Connect the three labs to one running world. Replay moving seats and obstacles. Compare the single-band estimate and 80% clarity rule against time-aligned audio, frequency-dependent transmission and room reflections. Test rendered views alongside geometric visibility. Keep model latency separate from simulated reaction time.

**Next experiment.** Measure ballot reliability before interpreting changes of mind. Swap venue names and which venue has the drilling. Vary the default preference, model correlated reports and compare matched-length irrelevant speech against a specific challenge. Track invented facts and false attribution separately from the vote. Rotate who holds the key fact and test conflicting reports. Compare a forced vote with abstaining, asking a specific witness or requesting a measurement. Track unnecessary repeats, minority objections and time to agreement. Then connect hearing and sight to positions in Crowd Lab and replay verified decisions on the simulation clock. Keep inference outside the graphics process.

**Next research scene.** In Sun Court, let an agent hear someone behind a concrete corner, see their shadow cross the sand and decide whether to give way before seeing their body. Hold geometry fixed while suppressing sound, delaying the shadow or changing a copper reflection in the observation alone. Measure early correct yields, false alarms and lost time. Couple footsteps to conserved sand displacement, dust and settling. A second group could read the first group's tracks. These [perception and particle experiments](editor/INSTANCE_RESEARCH.md#6-let-the-rendered-world-inform-decisions) need actual scene colliders, agent-view rendering and time-resolved sound. Preserve versioned observations and actions so a slow planning pass can be replayed exactly for a 4K render.

### Renderer features in the Studio interface

The [Render Setup](editor/README.md#render-setup) and [RGB64 Inspector](editor/README.md#rgb64-inspector) windows connect these two roadmaps. Each row separates the current entry point from the next interface task.

| Renderer capability | Studio today | Next interface task |
| --- | --- | --- |
| Physical cameras | [Camera inspector and surface focus](editor/README.md#camera-and-surface-focus) with optical units, internal stop checks and undoable picks on meshes, instances, primitives and terrain | Calibrate lens sweeps, measure off-axis focus against traced spots and extend picking to specialty lenses and occupied voxels |
| Materials and HDR lighting | [Material inspector](editor/README.md#materials-and-weathering) with linked and local edits, measured metals, fractal noise, sand and subsurface controls. Sun Court studies use the same HDR sky. Render Setup locates lights, engraving, quartz, fog and volume nodes. | Add matched lighting trials, physical swatches and texture-footprint diagnostics |
| Sampling and light transport | Configure seeded stills up to 4K, worker limits, adaptive caps and tolerance, path RNG, dome MIS, glass splitting, sphere proposals and denoising. Save and reload a still recipe. | Pin these controls in matched A/B trials, show the exact changes and report cost by stage |
| Path separation | Export seven layers and reconstruction. Switch layers in the raw inspector. | Add per-pixel reconstruction checks and link rare pixels to sparse path replays |
| Image review | Compare existing RGB64 masters, including older renders with unknown settings. Link exposure, channels, pan and zoom. Jump to peak Y and inspect signed differences. | Persist the review state, support shared crop exports and validate selectable HDR display transforms |

**Headless validation.** In a one-worker GGX conductor still at 640 × 360 and one sample per pixel, a complete checkpoint restored 230,400 pixels. All nine NPY files matched the first export byte for byte. With denoising off, the reconstruction differed from the master by 1.07 × 10⁻¹⁷ RGB RMSE. This checks export and recovery, without testing convergence.

The inspector also read the two existing 3840 × 2160 Sun Court masters `scree-4k.npy` and `scree-revised-2spp-4k.npy`. Independent scans agreed on peak coordinates (3115, 1320) and (1046, 1012) using Studio’s Y weights. Remapping to −15 EV preserved those coordinates, the original RGB64 buffers and the signed difference. The AppKit controls still need a live usability pass.

**Sun Court focus tests.** With the saved camera and a 640 × 360 gate, pixel centres on the sand (320, 323), Venus (415, 144) and the stairs (320, 165) gave axial distances of 9.094, 14.383 and 26.167 m. Coordinates start at the top left. The original distance was 14.425 m. Opening the iris from 3 to 5 mm at fixed gain raised mean scene-linear Y from 0.0956 to 0.2662 in matched four-sample tests. The selected axial plane does not guarantee minimum blur at off-axis points. The [Formwork](scenes/brutalist/formwork.vx) and [Gold in Sand](scenes/brutalist/relics.vx) previews used 1280 × 720, eight samples per pixel, seed 271828 and two workers. All RGB64 values were finite. These were headless checks. Live AppKit interaction and high-sample optical comparisons remain open.

### Next workspace milestones

- **Test storage failures.** Exercise a full disk and a real power interruption on a dedicated test machine. The forced exits and truncated write above test process recovery and journal validation. Hardware and filesystem behavior still determine which recent writes survive a power cut.
- **Expand the A/B recipe.** Add lens, lighting, material and integrator overrides, a readable parameter diff, build options and the display transform. Retain the current fixed settings for existing trials.
- **Spend samples deliberately.** Request independent references where needed. Draw a region to set `--detail`, which adds samples there while rendering the full frame. Report actual regional sample counts, elapsed time and peak memory. A detail region can outsample the nominal reference.
- **Keep a decision record.** Save synchronized crops, measurements, a short verdict and a replay command. Search by scene, group, renderer revision or unresolved question. Turn a confirmed failure into a small regression test. Keep an inconclusive result open.

### Decide what evidence would change our minds

| Question | How to test it |
| --- | --- |
| Should the images be identical? | Toggle group comments, vary worker count or resume a stopped still. Compare seeded RGB64 bytes and relevant counters. Check sums of separated light paths with a stated rounding tolerance. |
| Is a sampling change better? | Compare estimators of the same image at equal samples and separately at equal time. Use independent high-sample references. Report linear RMSE, signed bias, worst affected patches and uncertainty across independent seed pairs. Shared seeds can help diagnosis but paths may diverge. |
| Is a build faster? | Warm up, alternate A/B and B/A on an otherwise idle machine and repeat. Separate loading, acceleration build, sampling and export. Require the corresponding image checks to pass. |
| Is the change visible or desirable? | Randomize the sides. In an ABX trial, ask which image matches an unlabeled X. In a separate trial, ask for a preference with a tie option. Include identical pairs. A preferred look alone cannot validate a physical model. |
| Is the optics model closer to reality? | Compare point spread, falloff and focus shift with held-out measurements at fixed framing and exposure. A different lens or material changes the target image. Distance from the old render cannot rank its physical accuracy. |

### Experiments you can draw in the viewport

- **Paint what to protect.** Circle the engraving to keep it readable, mark the raven to preserve its highlights and brush the background where softer focus would help. Sweep focus distance and iris diameter. Lay out a contact sheet of the tradeoffs with the same crops under every frame. The brush defines where to measure. It never changes the light.
- **Ask which knob matters here.** Click a dark fold on Venus. Render small positive and negative changes to roughness, patina and dome yaw one at a time. Show each response as a signed image beside its parameter step. Repeat with fresh seeds and gray out effects buried in noise. Warn when a silhouette or shadow edge moves across the probe.
- **Find the cheapest convincing image.** Scrub a strip of actual renders at increasing sample budgets, then hide the costs and choose the first version whose grain, glints and engraving hold up at delivery size. Reveal time, memory and error against a reference. Test the chosen budget again in motion, where a still can hide crawling highlights.

### Renderer studies to automate

- **Follow one glint.** Click the [engraved bunny's eye](#light-paths-and-the-engraved-bunny) and see which of the seven camera-side layers changed. Trace matching samples in a small rectangle and stop at the first differing bounce, primitive or sampling decision. Add throughput, probability density and MIS weights to the trace. Test the suspected cause by changing one input again. The layer alone cannot identify the responsible object.
- **Measure where the sand lights the building.** Complete the [Sun Court](queues/brutalist.queue) comparison with neutral sand at zero indirect bounces. Cross gold and equal-luminance neutral sand with depths 0 and 10. Map `(gold10 − neutral10) − (gold0 − neutral0)` on the ribs, face and shaded stairs. This isolates how the color effect changes with bounce depth. It does not identify individual paths.
- **Find the light that breaks a shader.** Sweep HDRI yaw over sand, amber and brushed copper. Rank angles by rare bright errors against a reference for each angle. Recheck the worst cases on fresh seeds and nearby unseen angles. Save the smallest repeatable example with a bookmark to the offending pixel.
- **Build an optical bench.** Put a grid of pinholes behind the subject. Plot center and corner highlights, clipped pupils and energy loss while moving the stop. Change aperture and pixel filtering in separate trials to resolve the ambiguity in the [Garden comparison](#open-garden-validation). Carry the measured settings back into the hero shot.
- **Separate shimmer from camera motion.** Cross locked camera and dolly with stable and changing sample sequences. Render frames 0086–0094 to score 0088–0092 with two neighbors on either side. Compare each frame to its own reference and play the residuals. [Frame differences](#garden-dolly-and-temporal-stability) include genuine motion and moving reflections. First-hit matching cannot follow a bunny seen through glass.
- **Ask what survived the transfer.** Hold brass, a new carving and a new sky out of [weathering experiments](#embedding-experiments). Give a simple baseline and the learned model the same inputs. Reveal the material names only after judging the images. Report agreement with synthetic targets separately from evidence about real corrosion.
- **Shrink a failure into a test scene.** On a copy, remove groups, simplify shaders and reduce the frame range one step at a time. Keep each simplification only if the original failure still reproduces at the marked region. Confirm it with fresh seeds when statistical, then export the minimal scene, dependency list and check alongside the original evidence.

## Garden dolly and temporal stability

The [painted Garden Antiquities generator](tools/garden_enamel.py) produces a 180-frame, 60 fps camera move toward the wax bunny. The camera travels 0.65 world units with eased endpoints, fixed focal length and a fixed focus target. The scene and HDR lighting stay still.

| Milestone | What changed |
| --- | --- |
| Stable sampling (`4412193`) | `stableSamples = 1` keys the random stream by seed, pixel and sample index. A path that terminates early cannot shift the following samples. The default seed of zero also covers random grid construction. |
| Temporal denoising (`59a34aa`) | A separate pass reconstructs first-hit depth and surface identity, reprojects up to two input frames on either side, and rejects occlusions and large color changes. Accumulation uses compensated binary64 sums. Source and output EXRs store linear float32 RGB. |
| Frame selection (`2415269`) | `--start-frame` and `--frame-count` select an absolute interval without retiming the clock. [Tests](tools/test_temporal.py) compare a short render with the corresponding full-shot frames byte for byte and check the middle filtered frame with all four neighbors present. |

**Opening test, frames 0000–0004.** The same 3840 × 2160 shot used 192 samples per pixel, spatial denoising and a fixed seed. Each result averages four adjacent-frame comparisons. The first metric divides mean absolute luminance change by the earlier frame's mean luminance. Both metrics include genuine movement.

| Sampling and filtering | Fixed-pixel luminance change | Pixels changing by more than 0.1 stop |
| --- | ---: | ---: |
| Original sampling | 2.496% | 6.495% |
| Stable sampling | 1.211% | 2.208% |
| Stable sampling with temporal filtering | 0.384% | 0.179% |

The temporal pass retained 99.5% of median strong-edge contrast and changed average luminance by −0.0044%. One and 16 workers produced identical filtered EXRs. Glass improved less than the bunny. The camera moves slowly here, so this test alone gives little evidence about trailing edges at speed.

**Midpoint test, frames 0088–0092.** Filtering the [same five 4K EXRs](README.md#temporal-denoising) reduced mean relative luminance change at fixed pixels from 4.69% to 3.67%. After matching the first visible surface at 97.66% of pixels, change fell from 2.10% to 0.75% overall and from 2.48% to 0.57% on the bunny. Glass remained the hardest region at 7.46% before and 5.99% after. The metric includes real changes in reflections. Only frame 0090 had a complete five-frame window. Refilter from the original EXRs when neighboring frames are available.

## Geometry instancing

**First scene.** The [Garden pebble study](tools/instance_garden.py) places 1,000 stones on one patch of floor between the copper bird and dancing dogs. Four irregular meshes provide 8,192 unique triangles and 2,048,000 placed triangles. A fixed seed varies size, rotation, pigment and finish. The existing sculptures and HDR lighting stay in place. The generator makes a separate opening still and close-up.

**Renderer.** [Mesh instances](README.md#geometry-instancing) share local vertices, triangles, smooth normals, UVs, curvature and the triangle BVH. A placement carries its transform, world bounds, shader and color. The scene BVH selects candidates before a ray traverses a shared mesh. Each placement has its own identity for visibility, subsurface paths and temporal reprojection.

**Validation.** The [instance tests](tools/test_instances.py) compare independently transformed meshes with shared placements, including nonuniform scales, UVs, material overrides, shadows, different worker counts and both scene accelerators. In the 1,000-stone study, the mean absolute difference between binary64 RGB masters was 1.32 × 10⁻¹⁴.

| Standalone scene | PLY loads | Peak process memory | Scene build | Ray tracing |
| --- | ---: | ---: | ---: | ---: |
| 1 placement | 4 | 18.3 MiB | 5.9 ms | 98 ms |
| 1,000 placements | 4 | 24.4 MiB | 5.6 ms | 141 ms |
| 10,000 placements | 4 | 55.1 MiB | 13.0 ms | 146 ms |
| 1,000 independently transformed meshes | 1,000 | 726.1 MiB | 1,584 ms | 145 ms |

Medians of three local runs at 384 × 216, four samples, four workers, BVH and no denoising. All four prototypes load even for a single placement. Scene build excludes text parsing, which took 204 ms at 10,000 placements. The renderer reused mesh caches after the first run. A 4K render was running concurrently, so the most useful differences are memory and load count. Run [the benchmark](tools/benchmark_instances.py) with `python3 -B tools/benchmark_instances.py` after building vxR. It requires NumPy.

**Clustered Garden.** The [second study](README.md#geometry-instancing) places 6,000 stones in irregular groups with open floor between them. The number of pale stones falls from 265 to 151. Three differently sized lamps share a single 164,999-triangle scan. All 6,003 placements touch the floor and the stone footprints clear the brass rings and each other.

**Voxel shadows.** The same shot replaces the three front-left tiles with a 54³ mesh grid of the tiger. Its 5,790 active cells preserve overhangs. In a 4K center-ray test, another cell of that grid blocked the direction to the center of the HDR sun at 24,604 of 176,931 visible, sun-facing points (13.9%). This measures geometric self-shadowing along one direction. The final lighting also includes the rest of the sky, the finite sun disk and indirect light.

**Stress study.** A 16% larger tiger on an 84³ grid has 14,086 active cells and 14.9% self-shadowing by the same test. The 30,000 pebbles account for 61,440,000 placed triangles from the same four meshes. The [standalone benchmark](tools/benchmark_instances.py) with `--stress` isolates the stones at 384 × 216, four samples and four workers. Three-run medians while the 4K jobs shared the machine were as follows.

| Stones | PLY loads | Peak process memory | Parse | Scene build | Ray tracing |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 6,000 | 4 | 40.5 MiB | 181 ms | 29 ms | 293 ms |
| 30,000 | 4 | 127.8 MiB | 1,607 ms | 99 ms | 289 ms |

Parsing the individual scene nodes took the most time at 30,000 placements. The small difference in tracing time is within run-to-run variation. Measure a compact representation for batches of transforms before increasing populations further.

**Full Garden results.** Both [4K stills](scenes/garden/instances.html) used 192 samples per pixel, seed 271828, 16 workers and the same Pretoria Gardens HDR sky. Each traced 1,592,524,800 camera rays. The 54³ tiger with 6,000 stones took 3 h 08 min and peaked at 6.33 GiB. The larger 84³ tiger with 30,000 stones took 3 h 06 min and peaked at 6.34 GiB. The jobs overlapped each other and a separate dolly render, so these times cannot establish a speed advantage. Both unfiltered RGB64 arrays and both EXRs passed dimension and finite-value checks.

**Carved interiors.** [Four tiger studies](README.md#carving-the-voxel-tiger) share the 84³ grid and the wide 4K camera for the sun visibility check. The original shell blocked its own light at 14.90% of sun-facing points, the ochre cuts at 16.48%, the raven opening at 19.51% and the winged figure at 19.91%. The last two share the same 13,159 cells. Each sculpture conceals different parts of the opening. All four shapes have 694 cells touching the bottom layer and no detached cells. The comparison images are 960 × 540 close-ups.

**Celadon and gold.** The [deeper raven](README.md#celadon-blocks-and-the-gold-raven) keeps a level seat and a narrower skylight at 84³, 128³, 168³ and 224³. The 224³ close-up has 97,492 connected blocks. Of 106,984 camera-visible samples on the raven sculpture, 43,610 (40.76%) could see the center of the sun. The original 84³ opening admitted direct sun at 79.91%. In the 4K close-up, the plain and painted 224³ grids both blocked 537,825 of 2,580,269 sun-facing points (20.84%). The camera differs from the wide study above. Tint and the three circle patterns are evaluated at the hit, keeping one byte per voxel. Next check thin ring stability in motion and under minification.

**Next.** Check contact shadows and reflections during a dolly. Measure curvature error under nonuniform scaling. Explore scatter masks painted in world space, density controlled by a grid, and larger populations of leaves or grass. Investigate Blender collection instances.

## Scene and camera transforms

Landed (PR #4, `a562372`). Primary rays use the `vxCamera` 4x4, and mesh vertices are baked at import. Checked visually: orbit, elevation, roll (including 90°), dolly, from-below, from-above, and pitched. `juan_kloofendal.vx` and `tiger_snake_kloofendal.vx` still look right. A voxel grid stays in world space when the camera orbits (bricks stay axis-aligned). The numeric center ray matches `transformVector` within 1e-9.

The convention, matching Maya and the existing scene files, is row-major storage with translation in the last row (indices 12, 13, 14). A `vxCamera` matrix is camera-to-world. Rays are built in camera space (film mapping, focal length, thin lens, the historical +Z look with that 45° yaw so translation-only cameras on the −X/−Z diagonal still aim at the origin) and then the 4x4 maps origin as a point and direction as a vector. Mesh vertices are baked through the same point transform at import; normals use the inverse-transpose. Triangles are already in world space after that — do not transform them again at ray time.

Cylinders, analytic spheres, and `vxGrid` object matrices still use translation only (`origin()`). Rotating or scaling those nodes is ignored. Bounding boxes for cylinders and grids still ignore rotation.

Axis-aligned and free planes now share the same intersection check for visible hits and shadows. The [regression tests](source/ShaderUnitTest.cpp) cover translated origins, UV axes, parallel rays and degenerate planes. [Tidal Fold](README.md#tidal-fold) exercises a single 2048³ grid with voxelized triangle sheets and 38 Mandelbrot sections. [Garden Relief](scenes/garden_relief.vx) uses several smaller grids with solid column fill.

## Lighting, materials and image quality

### Area lights, spots and incandescent temperature

`vxAreaLight` now uses the full node matrix. Samples are taken on the local XZ rectangle and transformed into the world, so rotation and scale move the panel. GGX illumination uses the rectangle area, the emitter cosine and inverse-square falloff. The light is hittable, and default MIS mixes the area sample with a BRDF ray that strikes the panel. `--no-mis` keeps the area sample alone.

Optional `temperature` on analytic lights integrates Planck radiance times a visible-range tungsten emissivity against the CIE 1931 observer, then normalizes luminance. Intensity stays independent of kelvin. `vxSpotLight` now lights surfaces inside a cone with optional inner and outer angles in degrees.

[Spotlights and point lights](README.md#spotlight-units-and-colour) now share inverse-square falloff across surface paths and the volume integrator. Tests check quarter intensity at twice the distance, rejection outside the cone, constant directional illumination, Lambert normalization and the projected solid angle of a rectangle. The warm spot studies below predate the surface correction. Photometric calibration, measured angular emission profiles and matching the legacy sphere and analytic sun samplers across surfaces and volumes remain open.

The [4K area tests](images/advance/area_small.jpg) compare a small 3200 K panel with a large panel of similar power. The small source keeps a compact highlight; the large source spreads the reflection and softens the terminator.

The painted Garden warmth stills at frame 88 add unused meshes and 143 instances, then light the set with incandescent sources. [Dim 2200 K](images/warmth/dim.0088.jpg), [strong 2700 K](images/warmth/strong.0088.jpg), [3200 K halogen](images/warmth/halogen.0088.jpg), [mixed warm and cool panels](images/warmth/mixed.0088.jpg) and [warm spots](images/warmth/spots.0088.jpg) are 3840 × 2160 at 64 samples. The dim frame stays candle-warm and dark; the spot frame throws a hotter pool across the rabbit, bust and foreground cups.

### Glass microfractures

`vxFractureCloud` imports the vertices of an ASCII PLY. Faces, when present, supply a shading normal for each kept point. Each kept point becomes a bounding sphere used only as a hit bound. `minDistance` keeps the laser dots separate. When `hostRadius` is set, the cloud is centered and scaled to fit inside the host glass.

[Finite air gaps](README.md#glass-microfractures) now replace wrapped diffuse shading. A fixed cluster of twelve disks per site gives view-dependent highlights. Glass-to-air interfaces at normal incidence return 1/13 of incident energy for a 1.5-index host after internal reflections. [Controls](tools/test_fractures.py) check that matching indices reproduce clear glass, darkness stays black and one and four workers agree exactly.

The [layered engraving study](README.md#layered-engraving-in-a-polished-sphere) resamples the scan from multiple views and adds a planar stippled base. The opt-in polished sphere traces refracted paths to visible emitters and applies RGB absorption over each interior segment. Normal and oblique beam tests check the direction and attenuation of the direct transmitted path. The [studio scene](scenes/glass_studio.vx) remains available as a control.

The [Daylight Garden](README.md#daylight-garden-engraving) fits the engraving into the existing crystal. Matched wide and long-lens views isolate local changes in site density around the eyes and muzzle under one HDR sky. The masks are hand-fitted to this scan. Closed triangle meshes and their instances now support the same polished dielectric transport as spheres. The [regression tests](tools/test_fractures.py) check a faceted slab, three instance thicknesses and open-shell rejection. The [rose quartz study](README.md#rose-quartz-and-amber) combines instanced amber with local colour and density variation inside the marble. Nested media and gemstone dispersion remain open.

The geometry and absorption coefficients still need calibration against a photograph of a known engraving under a moving strip light, with matched viewing angles and site spacing. The model neglects gap thickness, diffraction, interference and polarization history. Investigate refracted direct lighting for point sources and focusing through curved glass during fabrication.

The [isolated test](scenes/glass_fracture_test.vx) keeps only the sphere and its base, lit by the garden HDR map. The [Garden glass scene](scenes/garden_glass.vx) keeps the warm-spot set and inscribes the rabbit as a smaller point cloud inside the host.

### Incandescent Garden

The [bunny-only study](README.md#incandescent-garden) uses the transformed rabbit triangles as the sole source. It traced 1,592,524,800 camera rays at 3840 × 2160 and 192 samples per pixel with 16 workers. The run took 28 min 38 s, including output and some overlap with smaller tests. The renderer recorded zero dome lookups. The unfiltered RGB64 master and linear EXR both passed finite-value checks. With emission removed, all raw channels in a 320 × 180 control were zero.

The [panel test](tools/check_mesh_emission.py) covers one-sided visibility, area weighting, attenuation, occlusion and reproducibility. On its nearly uniform receiver, the sampled-light estimator had 8.73% of the red-channel spatial variance of the material-only estimate at 128 samples. Their mean red values were 0.63677 and 0.64081. This is a local test of the estimator. The full Garden includes different materials, curved surfaces and glass.

**Luminous solids.** A constant surface source plus [integrated interior emission](README.md#a-luminous-interior) removes angular extinction at the silhouette. A diffuse exit layer averages 128 interior chords per triangle. Repairing three underside caps on a generated copy reduced missed exits from 233 to zero over 8,917,504 rays on the repaired bunny. The dark control still produced zero in every channel. On the panel test, four stratified area samples reduced variance to 2.02% of the material-only result with a mean red value of 0.63638. Check true internal scattering and transmission through rough dielectrics separately.

**Path depth.** Matched 4K renders at 192 samples per pixel, four area samples per GGX hit and seed 271828 gave the following changes in [unfiltered RGB64 luminance](tools/compare_incandescent.py). Each comparison holds the source and camera fixed. Render jobs shared the machine. The windows include nearby objects and sample noise.

| Depth change | Entire frame | Glass center | Bunny body | Foreground tiger |
| --- | ---: | ---: | ---: | ---: |
| [4 to 8](scenes/garden/instances.html?study=depth) | +1.23% | +9.51% | +0.022% | +5.81% |
| [8 to 12](scenes/garden/instances.html?study=deep) | +0.078% | +0.56% | +0.00057% | +0.43% |

Use eight bounces for the angular studies. In a separate 640 × 360 preview at 48 samples per pixel and depth eight, a passive white card outside the left frame edge raised the tiger window's mean from 0.000170 to 0.001086, still very dark at the original exposure.

**Directional emission.** The [angular studies](README.md#directional-emission) preserve RGB power per patch while changing the distribution over directions. The first uses an adjustable cosine-squared profile. The second integrates two Planck spectra through an absorbing and emitting grey layer. The panel tests include smooth normals, the shading horizon, illumination of another object and an independent angular integration. A future radiometric mode could use calibrated emission units, measured directional emissivity and wavelength-dependent transport. The present temperatures set the directional color change in an RGB renderer.

At 4K, 192 samples per pixel and depth eight, the [thermal layer](scenes/garden/instances.html?study=thermal) raised mean raw luminance in the bunny body window by 28.65% and in the central glass by 3.45% against the same interior emitter with uniform angular radiance. The cosine-squared version raised them by 36.44% and 3.87%. The thermal version kept a warmer outline at reduced exposure. These camera measurements depend on direction even when total emitted power is fixed.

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

[UV texture mapping](README.md#uv-texture-mapping) and [texture filtering](README.md#texture-filtering) landed in `1be9d74` and `4412193`. Albedo and roughness are filtered in linear binary64. Bilinear is the default. Trilinear and anisotropic modes use primary-ray footprints, with up to 16 taps along the major axis. Secondary hits still use bilinear filtering. The [UV regression tests](tools/test_uv.py) and [4K Garden study](tools/compare_filters.py) cover different scales and viewing angles. Check motion with the filter mode as the only variable before selecting a new default.

### 3. Next-event estimation on the dome

Landed with item 1: a sun-disk shadow ray (pdf `1/Ω`, radiance `sunIrradiance/Ω`) and a luminance-binned sample of the rest of the HDR. Still open: a full-resolution CDF (the table is capped near 1024×512) and a finite shadow-ray `tMax` (the separate bullet below, not this item).

### 4. Color management

The standalone display path already applies a filmic luminance curve and sRGB encoding. Add exposure in stops and selectable, documented view transforms. Compare a highlight ramp and saturated metals with the same linear master in Blender. Apply the view transform once.

For the Garden showcase, document an HDR viewing path from the same scene-linear master. Record exposure, scene white, target peak luminance, gamut conversion, highlight roll-off, transfer curve and colour tags alongside each export. Compare the glass glints and amber on a phone and in the editing timeline. Preserve the RGB64 master when making SDR and HDR previews.

### 5. Denoise with guide buffers

OIDN uses first-hit albedo and world normals, with optional subsurface guides. The [Garden dolly study](#garden-dolly-and-temporal-stability) tests the additional temporal pass. A higher-sample reference for the fastest poses remains open. Use it to measure any loss of detail in defocused areas, where a single ray through the center of the pupil can see a different surface from some aperture samples.

## Next tier

- **Mesh detail.** Add tangent-space normal maps, subdivision for smooth silhouettes and topology-aware bevels for hard edges on imported PLY meshes.
- **Material variation.** Add vertex color as albedo and filter procedural detail smaller than a pixel.
- **Ground detail.** Pair procedural roughness with subtle color variation and contact shading.
- **Camera.** Keep the planar thin lens as a control for the [triplet measurements and next optical work](#physical-lenses-first).
- **Shadow rays with a real tMax to the light** — sharper contact, fewer lights leaking through.
- **Adaptive sampling.** [Highlight detection](README.md#comparing-sampling-methods) reduced raw RGB RMSE from 0.48315 to 0.39674 in the 4K Garden Court test. Fixed sampling scored 0.39439. Three pixels accounted for about 72% of the revised sampler's squared error. Repeat across seeds before changing the default.

## Volumetric fog and density grids

[Garden Harvest](README.md#garden-harvest-atmosphere-study) now compares clear air, homogeneous absorption, a 42×56×16 density field, distant mist and a 64×64×40 ground bank. The camera, HDR light, materials and leaf occluders are held fixed. Analytical tests check Beer–Lambert transmission, finite shadow lengths, grid crossings, inverse optical depth, phase normalization and the mean scattering cosine. Seeded renders test worker consistency.

[Garden Antiquities](README.md#garden-antiquities-multiple-scattering) compares one and eight scattering orders under the same HDR dome. The renderer accepts 1–16 orders and uses roulette for continuation. The cap can darken optically thick fog. [Volume tests](tools/test_fog.py) include a uniform-sky check. Explicit lights now scatter in the medium as well as attenuating along shadow connections. Area lights use the same geometry term as surface lighting; point and spot lights use inverse-square falloff; directional lights keep a constant incident radiance. The [4K fog tests](images/advance/fog_area.jpg) show a warm area source filling a volume with no dome, and a [spot beam](images/advance/fog_spot.jpg) cutting through the same kind of haze. The [Garden spots-and-fog still](images/warmth/spots_fog.0088.jpg) lights frame 88 from the sides with weaker 2700 K and 2200 K spots through a taller, denser mist.

[Garden ground mist](README.md#ground-mist-in-the-garden) compares a 0.34-unit bank with 0.135-unit ribbons under a fixed camera. The denser field more than doubles vertical optical depth over 29.5% of the shared footprint. The area transmitting more than 95% of vertical light also grows from 5.4% to 43.1%. These figures integrate extinction through each grid column and weight by floor area. Camera rays cross the layer at a shallower angle and also receive scattered light.

- **Measure scaling.** A dense 512³ binary64 density field needs 1 GiB. Compare sparse bricks and empty-space skipping against dense traversal. Measure memory, cells visited, wall time and raw RGB64 agreement. Evaluate density interpolation separately.
- **Extend transport.** Test explicit lights, medium boundaries around solids and multiple scattering against high-sample slab references. Measure variance over seeds. Include the perforated-grid shadow study and measure changes in contrast and integrated radiance.
- **Import fields.** Evaluate externally authored animated grids and a compact on-disk format after the sparse representation is validated.

## Spectral data and transport

[Measured conductors](README.md#measured-conductors) are implemented for copper, Cu90Sn10 bronze and gold. The [compiled tables and provenance](data/spectra/README.md) cover complex refractive indices, the CIE 1931 2° observer and daylight D65. GGX uses an angular cache of the integrated conductor Fresnel response. Tests check optical references, the cache against direct integration, and a [mixed-grid scene](scenes/ggx_conductors.vx) with an optional HDR dome.

**Sampled transport.** The [wavelength sampler](source/SpectralPath.cpp) covers 380–780 nm in 1 nm steps. The selected wavelength follows one complete camera ray tree. Specialty glass, quartz and the limonite shells use that wavelength directly. The camera projects once with the inverse selection probability. The [tests](tools/spectral_path_test.h) check primary reproduction, attenuation, thread isolation, matching mineral indices and additive light-path reconstruction. RGB sources and other RGB materials still rely on an approximate spectral reconstruction. Accumulation stays binary64.

The next milestones extend the material calculation to wavelength-resolved lighting and paths.

1. **External spectral assets.** Load user-supplied tables of wavelength in nanometres and reflectance, emitted spectral radiance or complex refractive index (`n`, `k`). Record units, source, license, wavelength range, spacing and normalization. Validate finite values, increasing wavelengths, reflectance bounds and nonnegative radiance. Specify interpolation and behavior outside the recorded range.
2. **Lighting and materials.** Accept illuminant spectra and measured reflectance curves in scene nodes. Evaluate conductor Fresnel at the path wavelength under the actual illuminant. Keep existing RGB scenes reproducible. Label any spectrum reconstructed from an RGB color or HDR panorama as an approximation. Three color channels cannot identify the original spectrum.
3. **Transport and output.** Compare single wavelengths with correlated wavelength packets. Combine spectral light and BSDF proposals with compatible MIS densities. Add explicit XYZ accumulation and spectral diagnostics alongside the signed linear RGB master. Measure colour noise at fixed path count and fixed time.
4. **Validation.** Compare sampled results to deterministic numerical integration of the same tables. Test a neutral white furnace, narrow spectral lines, two materials that match under one illuminant and diverge under another, and a metal under daylight. Reuse the mixed-density lattice scene to check reflected color in shadow. Require seeded worker-count agreement and bounds on integration error.

## Experimental optics

This is a working order of increasing implementation difficulty for vxR. It can change as the experiments reveal dependencies.

| Order | Subject | Current state and next experiment |
|---:|---|---|
| 1 | Spectral rendering | Implemented for selected optics and minerals. Add measured sources and spectral conductor Fresnel. |
| 2 | Graded-index refraction | [Sun Court heated air](README.md#heated-air-above-the-sand) implemented for dome lighting. Layered and radial rod checks pass. Finite emitters and moving temperature fields remain open. |
| 3 | Compound optical lenses | Spherical, anamorphic, split-diopter and probe designs implemented. Compare to bench measurements and add coatings. |
| 4 | Fluorescence | Planned. Sample excitation and emission wavelengths jointly with a measured excitation–emission matrix. Account for quantum yield and photon energy. |
| 5 | Polarization | Planned. Carry Stokes vectors, rotate reference frames at interfaces and test Brewster's angle and crossed polarizers. |
| 6 | Birefringence | Planned. Resolve the crystal axis and ordinary and extraordinary paths. Measure walk-off through a quartz plate. |
| 7 | Gravitational lensing | Planned. Integrate null geodesics in a simple static metric. Compare deflection in the weak-field limit. |
| 8 | Diffraction | Planned. Check a round aperture against the Airy pattern, then evaluate the blade shapes with the lens pupil. |
| 9 | Coherent wave interference | Planned. Carry phase and optical path differences across mutually coherent paths. Start with two slits and vary coherence length. |

### Graded-index refraction in Sun Court

[Sun Court Heat](scenes/brutalist/heat.vx) derives a continuous dry-air index n(x, λ) from a [prescribed temperature profile](docs/heated-air-field.md) above two displaced sand surfaces. With geometric arc length s and unit tangent t, the [integrator](headers/GradedRay.h) follows the [geometric-optics ray equation](https://gge.ext.unb.ca/Pubs/TR262.pdf#page=77)

```
dx/ds = t
dt/ds = (∇n − t (t · ∇n)) / n
d(optical path length)/ds = n
```

**Implemented.** Adaptive Runge–Kutta integration tracks position, direction and optical length in binary64. [Arc bounds](source/ArcBounds.cpp) exclude empty space before [refining candidate hits](source/AirPath.cpp). Constant-index regions use straight segments. The dome estimator samples local directions and evaluates the HDR environment along the escaping tangent. The [tests](tools/test_heated_air.cpp) cover a smooth turning point, the layered Snell invariant, reversal, convergence, rod focus, near-tangent visibility, dispersion and the real Sun Court meshes.

**Scene tests.** The [air comparison](scenes/brutalist/compare.html#heat) keeps the camera fixed. The [lower views](README.md#sun-court-with-broken-concrete) add partially buried concrete fragments, packed sand and translucent quartz. The bank view keeps the stairway visible. The crest view probes long paths close to the dune. A fixed rear-pupil ray tracks a [0.694 pixel shift](docs/heated-air-field.md#grazing-view-across-the-dune) at one point on Venus in the 4K projection. The [spectral probe close-up](docs/specialty-lenses.md#a-sunlit-quartz-grain-on-venus) exposes the need for less rounded grains, finer bronze relief and independent checks on very bright paths.

**Next.** Render paired, high-sample temperature controls at grazing incidence. Measure apparent displacement separately from sampling noise. Validate a sunlit and shaded temperature field against measurements before adding convection. Finite emitters need a boundary-value solve, potentially several connecting paths and a focusing Jacobian. Integrate extinction over geometric length before combining this model with fog. Curved ray differentials and temporal reprojection remain open.

## Later / specialized

- **Subsurface** — [GGX wax](README.md#subsurface-scattering) supports [heterogeneous extinction and absorption with Henyey–Greenstein scattering](README.md#heterogeneous-wax-and-directional-scattering). [Rough dielectric boundaries and subsurface-aware OIDN guides](README.md#rough-dielectric-subsurface-boundaries) are optional. Nested media, measured scattering coefficients and imported volume fields remain open.
- **Caustics.** In the [Garden Relief study](README.md#sphere-manifold-sampling), adding the sphere manifold proposal to cone targeting reduced raw frame RMSE from 0.18975 to 0.17957. Error at the base of the glass increased slightly and wall time rose from 49m08s to 54m34s. Keep the solver optional. Test an isolated glass sphere and diffuse receiver across seeds before generalizing to meshes.
- **Rare bright paths.** [Replayed all 58 original Sun Court pixels](docs/scree-paths.md) above raw Y 100. Six pore paths reached the solar disk and accounted for 89.89% of the selected luminance. Three glints on Venus persisted at 2,048 samples. In the [4K comparison](scenes/brutalist/compare.html#paths), guided grain scattering, long-walk survival, Fresnel splitting and separate exit streams reduced the fraction of summed Y above 100 from 24.94% to 4.69% at two samples without clamping. At six samples it was 5.17%. Two new paths dominate that result. [Fixed-position tests](docs/scree-paths.md#checks-away-from-the-original-peaks) show much less variation between seeds in two sunlit patches.
- **Foreground sand.** [Joined the overlapping height fields](docs/sand-bed.md), kept one grain packing at the junction and extended the single-grain proposal to inward paths near the critical angle. The [matched 4K crop](scenes/brutalist/compare.html#bed-line) shows the dark seam disappearing. The earlier +1.87% shade difference varied with seed and sample budget. At 64 positions × 16 fresh seeds × 4,096 samples, the corrected renderer differed from an unguided control by +0.631% and from a narrower solar proposal by −0.128%. Separating sunlight and nearby sky through pores left −0.022% against the unguided control. Preserve the energy. Test multi-grain connections and rough surface exits on new seeds.
- **Wind sorting.** [Sun Court drift studies](tools/brutalist_drift.py) add settled sand on five slab tops and a spatial distribution of iron-stained grains tied to bed relief and shelter. The local fractions are an art-directed estimate. Check them against samples from real deposits. Thin surface patches still lack explicit transport into the underlying concrete.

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

**Next decision.** The current bunny dolly uses a fixed sky. The rotating-light take and one-seam revision remain open. Review them before fitting a material to captured data. If the marble fails under backlighting, investigate thickness, optical coefficients and boundary transport first. Keep the copper capture experiment separate from claims about measured marble.

### Embedding experiments

**Completed offline studies.** The decoder predicts oxide coverage from synthetic examples. The generators bake that coverage into the choice of material on each quad. vxR calculates the lighting. The studies used synthetic exposure curves and do not establish how real alloys corrode.

| Study | Result | Limitation |
| --- | --- | --- |
| [Copper history](README.md#copper-history-experiment) (`d60a653`) | Mean absolute coverage error inside the cut was 0.228 percentage points for cutting first and 0.020 for cutting last. Swapping the history codes raised both errors above 78 points. | The test changed depth and resolution within a familiar spiral family. The exposure histories were known. |
| [Frozen copper transfer](README.md#copper-history-transfer-to-bronze-and-brass) (`a5935b2`) | On weathered cuts, relative RGB error was 9.72% for bronze and 20.29% for brass. Adding the alloy's full half-exposure map reduced those errors to 1.10% and 3.64%. | The calibrated version receives additional per-face information at inference. |
| [Separate material, environment and history embeddings](README.md#brass-holdout-with-separate-embeddings) (`d723c89`) | Training on copper and bronze gave 10.20% relative RGB error on standard weathered brass and 5.98% in the coastal case. | Brass was excluded from training. Its reference curve was already known. The coastal test changed humidity and salt with the same HDR lighting. Copper fraction alone cannot distinguish tin from zinc. |

The RGB scores compare the central 1440 × 1440 crop of the 4K binary64 master with the matching procedural render before denoising. The [linear control](tools/check_holdout.py) had lower coverage error than the network in all four brass tests. For weathered brass, standard and coastal errors were 3.41 and 2.44 percentage points for the linear control versus 7.36 and 4.79 for the network. The control needs both source coverage fields at inference. Compare storage and input costs alongside accuracy before moving inference into the renderer.

**Open experiment — what appears when we carve a volume?** Remove voxels to reveal an unseen cross-section. Weather the copper and then cut it to expose fresh metal. Cut first and then weather it to allow patina inside the recess. The final geometry is identical. Can a learned representation preserve that difference while a marble vein crossing the same cut stays continuous?

Build paired histories from controlled synthetic fields. Keep original coordinates, exposure history and cut time available to both the procedural baseline and learned model. Hold out cut depths and grid resolutions. Compare hidden cross-sections to ground truth, measure vein alignment across matching halves and verify that untouched regions stay stable. Repeat with the history input removed. A single photograph cannot determine a hidden interior uniquely. With real scans, present plausible alternatives and their uncertainty.

**Decision rule.** Show both histories side by side under moving light. Keep the simpler field if it matches the result. A useful embedding should enable a transferable edit or predict held-out structure better at equal storage. Treat the experiments below as optional diagnostic tools.

Keep this track independent of image textures. Use the existing procedural shaders to generate known targets. Save a small bank of named vectors, their source examples, decoder version and the camera and illumination held out for evaluation. Keep artist-proposed concepts in the same test set.

- **What lives in the vector?** Learn 4-, 8- and 16-dimensional material embeddings with a shared decoder. Feed it the vector, object-space coordinates and curvature. Predict bounded coverage, roughness and pigment. Compare with the same number of editable scalar controls. Hold back one combination of wear and roughness to test generalization.
- **Can a concept travel?** Estimate a direction from clean to weathered across several paired examples. Apply it to a withheld finish on the eagle and then to a second shape. Inspect seven steps including slight extrapolation. Measure whether coverage increases, how much the unworn pigment drifts and whether highlights follow the moving light. Repeat with shuffled pairs as a control.
- **Can two concepts be edited independently?** Sweep patina and polishing on a 5 × 5 contact sheet. Measure unwanted changes along each axis. Compare global vectors with a spatial field of local embeddings for a masked edit. Test stability under a dolly and changes in scale.
- **Does language help?** Compare an artist-selected exemplar with text or image embedding retrieval from the same library. Keep the selected vector editable and render it under unseen HDR lighting. Record which concepts fail, including ambiguous prompts. Treat semantic similarity and physical accuracy as separate scores.

Keep the saved vectors and offline decoder as a baseline. Only integrate inference in the renderer after a repeatable improvement over the procedural controls. Preserve the raw per-channel results and the exact vector for each sample.

### Neural shaders

**First candidate — a learned patina field.** Train a small network offline to predict coverage, tint and roughness from object-space position, curvature at several scales and a filtered surface footprint. Use registered scans or controlled multi-light photographs with recorded scale and provenance. Start with a procedural field as a known test target. Feed bounded parameters into the tested material models. Keep direct illumination, shadows and reflections in vxR. Rotate the sun and move the object independently to reveal baked lighting or patterns sliding across the surface.

**A rock at three scales.** Compare the same basalt as a detailed mesh, a voxelized casting and a distant silhouette. Explore predicting a distribution of unresolved surface normals from the local footprint. The goal is to retain the broad glint of a mineral seam as individual facets become smaller than a pixel. Compare against supersampled geometry during a slow dolly. Measure temporal shimmer as well as single-frame error.

**Later candidate — directional scattering.** Explore a compact, reciprocal approximation to a measured or simulated layered material. Compare with a fitted analytic model on withheld lighting and viewing angles. Evaluate a learned sampling distribution separately, keeping a known proposal with full support and an evaluable mixture PDF. See [NVIDIA’s neural appearance models](https://research.nvidia.com/labs/rtr/neural_appearance_models/) for work on layered materials, filtering and sampling.

**Conditions for adoption.** Keep inference optional and independent of Blender. Record model version, training rights, inputs, units, domain and precision. Retain an analytic fallback. Use binary64 inference and accumulation in the reference path, with fast math disabled. Check seeded agreement across worker counts before optimizing batches or SIMD. Compare raw linear masters under unseen HDR maps, extreme angles and changes in scale. Record error, memory, render time and animated stability. Prefer the analytic material when it performs equally well.

If generative diffusion is explored, keep it as a separate offline experiment for tileable material maps. Test generated maps under new illumination and label them as synthetic. Diffuse reflection remains a light-transport calculation.
