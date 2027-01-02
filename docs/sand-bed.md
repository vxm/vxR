# Sun Court · a seam in the sand

Follow the narrow band of sunlight below the folds of Venus. [Drag across the junction](../scenes/brutalist/compare.html#bed-line) at equal sampling. In the earlier image a black line runs across both light and shade. The corrected image retains the small stones and wind ripples on either side.

## Where the light went

The `sand` and `drifts` height fields intersect here. The line followed the crossing of the two fields to within one pixel on five scanlines. Near (1648, 1550) the vertical separation was about 0.028 mm, well inside one 0.155 mm grain radius. Light entering the top field could hit a buried triangle almost immediately. Treating the other field as an opaque bed killed those paths.

[The revised traversal](../source/MeshInstance.cpp) follows the connected intervals inside the combined terrain. It uses the first real exit facet for the surface hit and its normal. The largest field supplies the grain and procedural shading coordinates throughout. This applies to translated VXH fields sharing the same shader and tint without albedo or roughness maps. Solid obstacles, gaps and incompatible supports remain barriers. The camera still sees the original triangles. No extra light, geometry smoothing or exposure adjustment was used.

The [raw line probes](sand-bed-pixels.csv) use 2,048 samples per point with seed 271828. Pixel (1648, 1550) went from Y 0.003750 to 0.058149. The two outer points changed from 0.048834 and 0.059621 to 0.046318 and 0.061684. The unusually deep trough disappeared. That is a local geometry correction. A separate [Snell solver change](../headers/SandSampling.h) also covers near-critical inward directions that the old solar proposal missed. The proposal still traces the actual neighbouring grains and weights both proposal branches by their mixture density.

## How to read the images

- [Full 4K before and after](../scenes/brutalist/compare.html#bed) changes both the code and the number of samples. [Matched six-sample frames](../scenes/brutalist/compare.html#bed-control) isolate the code changes. [Six versus twelve](../scenes/brutalist/compare.html#bed-samples) holds the new code fixed.
- [Shaded foreground](../scenes/brutalist/compare.html#bed-shade) shows the region below Venus. The viewer links to the raw inspector. Points 1–9 cross the seam. Points 10–73 cover the same 8 × 8 grid as the [original study](scree-paths.md#checks-away-from-the-original-peaks). The inspector reads unfiltered 41 × 41 RGB64 crops from the full renders. The centre labels also report longer sparse runs.
- The 3840 × 2160 scene `scree-bank-rgb.vx` has fingerprint `af31ea4d7c4260e5`. All frames use the Garden 44i camera, one Kloofendal HDR sky, heated air at 550 nm in RGB mode, BVH, ten bounces, path-addressed seed 271828 and a box filter. Fast math and light clamping are off. PNG and EXR are denoised previews. The source for all measurements is the binary64 RGB film before denoising and tone mapping. Y uses the [same weights as the previous study](scree-paths.md#fixed-conditions).

| Full frame | Workers | Wall time | Mean Y | Peak Y | Pixels over Y 100 | Share of total Y |
|---|---:|---:|---:|---:|---:|---:|
| Before, 6 spp | 8 | 37m 32s | 0.054211 | 9,635.31 | 39 | 5.17% |
| Corrected, 6 spp | 7 | 54m 37s | 0.053598 | 5,318.29 | 43 | 3.69% |
| Corrected, 12 spp | 8 | 2h 03m 14s | 0.052904 | 2,659.17 | 27 | 1.95% |

The dark line is absent at both sampling budgets. The twelve-sample image separates the warm stones below the face from their shadows, though the denoised ripples remain soft. The brightest raw paths still have a disproportionate effect. All 73 sampled RGB triples per frame matched their sparse replays bit for bit, and all 219 inspector crops matched the corresponding arrays.

These times include different worker counts and competing jobs. They describe these renders only. The threshold of 100 is a diagnostic on the completed arrays. All bright events remain in the means.

## Why the original shade measurement changed

The original +1.87% compared a guided sampler with the legacy sampler on the old terrain, across 24 seeds at 1,024 samples per pixel. At the same coordinates, a [fresh pilot](sand-bed-pilot.csv) with 16 seeds at 1,024 samples gave +0.39% for those same two versions. In that pilot a single sample in the corrected renderer at (1841, 1523), seed 4082176, sample 404, reached Y 1,315. The path hit the drifts twice and a Fresnel reflection with weight 0.08164 reached the solar disk through a pore. The sample alone contributed about 0.00125 to the corrected pilot mean. It is included in the results. The pilot's `joined` columns are an intermediate build with shared packing before unifying procedural surface coordinates.

The [higher-budget check](sand-bed-seeds.csv) uses 16 further seeds, 64 fixed points and 4,096 samples per point. That gives 4,194,304 camera samples per method. Coordinates start at the upper left, with x = 1780 + 61i and y = 1500 + 23j for i, j from 0 to 7. These are sparse measurements at the 4K film coordinates. Each row in the CSV is one seed's average over the grid. The paired standard error is the sample standard deviation of the 16 differences divided by four.

| Comparison | First Y | Second Y | Relative difference | Paired standard error in Y |
|---|---:|---:|---:|---:|
| Before vs legacy, both on old terrain | 0.048594 | 0.048168 | +0.883% | 0.000191 |
| Corrected vs legacy | 0.048402 | 0.048168 | +0.485% | 0.000219 |
| Corrected vs before | 0.048402 | 0.048594 | −0.395% | 0.000090 |
| Corrected vs isotropic control, both on joined terrain | 0.048402 | 0.048098 | +0.631% | 0.000122 |
| Corrected vs narrow control, both on joined terrain | 0.048402 | 0.048464 | −0.128% | 0.000142 |

The corrected versus legacy result includes a change to the physical bed. The controls use identical corrected geometry. Both sample one Fresnel branch and defer roulette until internal leg 192. `--reference` uses isotropic directions for grain scattering. `--narrow-reference` samples a solar cone of one quarter the production solid angle at twice the mixture probability. These are cross-checks using shared transport code and paired seeds. Neither is ground truth.

To isolate sunlight reaching the sky through a pore, repeat each run with `--exclude-pore-sun` and subtract. Only the replay target supports this switch. It removes the terminal sky contribution after a matched pore exit inside a cone of 25 solar solid angles around the sun. This includes nearby bright sky. Other paths, including rough mineral exits, still contribute. The test never changes the sampling probabilities or the production output.

| Part of the corrected and isotropic runs | Corrected Y | Isotropic Y | Difference | Paired standard error in Y |
|---|---:|---:|---:|---:|
| Sun and nearby sky reached through pores | 0.000480 | 0.000166 | +0.000314 | 0.000109 |
| All remaining light | 0.047922 | 0.047932 | −0.000011 | 0.000063 |

The first component accounts for the observed discrepancy to within a small residual of the opposite sign. Two seeds provide about 90% of the isotropic control's pore-sun contribution. For everything else the paired change is −0.022%. The narrower guided control differs by less than half a paired standard error on the full signal. The evidence points to rare solar paths and sensitivity to the seed set. It does not establish zero bias or convergence. A global correction would darken legitimate sunlight. The next useful test is a proposal that follows refraction through more than one grain, with another held-out set of seeds.

## Reproduction

Keep the previous `scree-guided-6spp-4k` render and its JSON file. Commit `23ec572` contains the earlier code and [the original commands](scree-paths.md). The terrain, optical settings and seed must match. Prepare the `bank` scene using the [Sun Court instructions](../README.md#height-fields-and-sun-court). From the repository root with a configured Release build and NumPy, run the following commands.

```sh
cmake --build build/quartz-check -j 2 --target vxR vxr_replay vxr_quartz_test
build/quartz-check/vxr_quartz_test
p=images/brutalist/heat
for spp in 6 12; do
    name=scree-bed-${spp}spp-4k
    build/quartz-check/vxR -r -scene "$p/scree-bank-rgb.vx" --accel bvh --seed 271828 \
        --rng path --threads 8 --quiet --res 3840x2160 --samples "$spp" \
        --out "brutalist/heat/$name.png" --stats-out "$p/$name.json" --checkpoint "$p/$name.vxcp"
done
python3 -B tools/compare_sand_bed.py > "$p/scree-bed-results.json"
```

The [comparison tool](../tools/compare_sand_bed.py) checks the scene fingerprint, render statistics, raw dimensions and precision. By default it reads the archived sparse results and creates `images/brutalist/heat/scree-bed-inspector.html`. To repeat the current sparse measurements and controls, add `--probe build/quartz-check/vxr_replay`. This additional serial test traces about 21 million camera samples. It can take several hours.
