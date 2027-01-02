# Sun Court · following 58 bright pixels

The [follow-up on the foreground and shaded sand](sand-bed.md) uses the six-sample revision here as its starting point. Keep the original frames when reproducing the comparison.

The lower camera looks across windblown sand toward the fallen Venus. In the first two-sample frame, 58 of 8,294,400 pixels carried **24.94%** of summed scene-linear luminance. Changing exposure or denoising can hide this. Both leave the underlying sampling problem unresolved.

## What to look at

- [Full 4K comparison](../scenes/brutalist/compare.html#paths) shows the original at two samples per pixel and the revision at six. Drag the divider across the sand below the cheek and the bright copper on the chest.
- [Matched two-sample control](../scenes/brutalist/compare.html#path-control) isolates the estimator changes. [Two versus six](../scenes/brutalist/compare.html#path-samples) holds the revised code fixed. All three PNGs are denoised.
- [Brightest grain](../scenes/brutalist/compare.html#path-sand) shows the same patch in the 4K frames. Open the raw inspector below the viewer, select point 1 and press **Highlight**. Hover to read all three linear RGB triples. The exposure slider affects only the inspector display.
- The [per-pixel table](scree-paths.csv) includes 2, 6 and independently seeded 2,048 sample estimates at the original 58 coordinates. The 2,048-sample runs and the original six-sample run are sparse replays. All coordinates start at the upper left, with the first pixel at (0, 0).

## Fixed conditions

The `bank` scene (`scree-bank-rgb.vx`, scene fingerprint `af31ea4d7c4260e5`) uses the Garden 44i spherical lens, 51 mm sensor, 3 mm seven-blade stop, gain 385 and the same focus on the cheek. One Kloofendal HDR sky illuminates the statue, packed grains and 142 concrete fragments. Air falls from 55 °C at the sand toward 28 °C with a 1 cm scale height. These frames use RGB transport with heated air evaluated at 550 nm. The spectral mineral solver is a separate experiment.

Each full frame uses a 3840 × 2160 box-filtered film, BVH, ten path bounces, path-addressed sampling, seed 271828 and a release build with fast math disabled. Seed matching preserves the camera draws. New proposals and changed survival decisions can still change individual paths. Measurements use the unfiltered binary64 `.npy` files. The denoised EXR and PNG are for viewing. Luminance here is `Y = 0.2126729 R + 0.7151522 G + 0.0721750 B`. The threshold of 100 is in scene units and is used only to count pixels after rendering.

## Full-frame results

| RGB64 run | Workers | Render time | Mean Y | Peak Y | Pixels above 100 | Their share of Y | Original 58 still above 100 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Original, 2 samples | 4 | 21m 20s | 0.06100 | 54,036.78 | 58 | 24.94% | 58 |
| Revised, 2 samples | 8 | 17m 14s | 0.05282 | 4,345.71 | 71 | 4.69% | 27 |
| Revised, 6 samples | 8 | 37m 32s | 0.05421 | 9,635.31 | 39 | 5.17% | 5 |

All three raw arrays were finite. Replaying each of the original 58 pixels reproduced every RGB64 channel bit for bit in each frame. The other 44 and 34 threshold crossings in the revised frames were also replayed exactly. Times are measured render wall times. Different worker counts and concurrent work rule out a speed comparison.

At equal sample counts the revised estimator spread the solar contribution across more pixels. Six samples reduced the threshold count but two newly sampled paths raised the peak and luminance share relative to the revised two-sample frame. These two pixels alone contribute 3.24% of all Y in the six-sample frame.

* **(3070, 1343)** reached Y 9,635.31. Sample 3 left a grain after an isotropic scatter for which the single-sphere guide produced no proposal. It escaped through a pore to the disk.
* **(2723, 1339)** reached Y 4,951.35. Sample 4 scattered outside the proposal cap, left the grain, crossed a second grain and escaped to the disk.

At seed 819119, separate 2,048-sample replays of these two locations gave Y 0.259 and 0.246. A low-sample maximum is a poor guide to exposure. The next experiment should cover paths that cross multiple grains and escapes near the critical angle.

In the six-sample PNG, the warm band below the face separates more clearly from the small dark pebbles and the shaded ripples are easier to see. The denoised sand is still soft and a dark irregular line in front of Venus is visible in both versions. Its origin needs a separate geometry and shading check. The raw inspector exposes the intensity of individual outliers that the PNG conceals.

## Where the light came from

We selected each original pixel's brighter camera sample. The event names in the table describe what was seen along that sample. Nested paths can contribute several terms to the pixel.

| Event | Pixels | Share of Y in the selected 58 | Observation |
|---|---:|---:|---|
| sun | 6 | 89.89% | A path through pore air reached the HDR solar disk. |
| halo | 10 | 2.68% | A pore exit saw a bright sky texel outside the disk (incident Y above 1). |
| rough | 39 | 7.13% | Rough mineral exits had large weighted subsurface contributions. |
| glint | 3 | 0.30% | Directly visible metal highlights on Venus persisted under independent sampling. |

At **(3115, 1320)** the camera rejected the first sample. The second entered the dune. On internal leg 60 it scattered inside quartz. On leg 61 it entered air, on leg 62 it reflected from the next grain and on leg 64 it left through a pore toward the sun. These are internal medium steps within one path bounce. The old survival rule had raised the path weight to 8.6714 before pigment attenuation. The lens weight was 0.94997. The resulting two-sample Y was 54,036.78.

In the revised replay, the weight at the reflecting interface was 2.0193. The Fresnel split sent 34.535% to the reflected path and continued the transmitted path with 65.465%. The pixel still reached 4,345.71 at two samples and 1,448.79 at six. It is still a very noisy estimate.

| Pixel | Original 2 | Revised 2 | Original 6 | Revised 6 | Original 2,048 | Revised 2,048 |
|---|---:|---:|---:|---:|---:|---:|
| 3115, 1320 | 54,036.78 | 4,345.71 | 18,012.27 | 1,448.79 | 0.532 | 0.372 |
| 1637, 934 | 28,355.64 | 44.48 | 9,451.95 | 14.90 | 0.470 | 0.402 |
| 1173, 1430 | 26,830.93 | 26.49 | 8,943.99 | 9.32 | 0.287 | 0.262 |
| 2456, 1059 | 120.49 | 120.49 | 59.28 | 59.28 | 23.528 | 23.548 |

With seed 819119, the three adjacent metal highlights stayed between Y 22.54 and 23.55 under both implementations. All other selected locations were below 1 at 2,048 samples. Selection on unusually bright original estimates biases this comparison. Even at 2,048 samples individual estimates can miss rare connections.

## Checks away from the original peaks

The [seed results](scree-seeds.csv) use three regular 8 × 8 grids selected by position. With i and j running from 0 to 7, the left sunlit patch (`west`) uses (765 + 22i, 955 + 15j), the right one (`east`) uses (2810 + 38i, 1280 + 10j) and the shaded foreground uses (1780 + 61i, 1500 + 23j). Every coordinate gets the full stated sample budget through `vxr_replay --means`. The first pass used six seeds at 256 samples. We then tested eight new seeds at 1,024 samples and repeated the shade test with another 16 seeds.

| At 1,024 samples per pixel | Seeds | Original mean Y | Revised mean Y | Original SD | Revised SD |
|---|---:|---:|---:|---:|---:|
| Left sunlit patch | 8 | 0.395225 | 0.325357 | 0.309187 | 0.035789 |
| Right sunlit patch | 8 | 0.318238 | 0.301351 | 0.262984 | 0.033727 |
| Shaded foreground | 24 | 0.047707 | 0.048597 | 0.001137 | 0.000935 |

SD is the sample standard deviation of the 64-pixel patch mean across seeds. It fell by factors of 8.6 and 7.8 in these two sunlit patches. One unusually bright seed dominates each original estimate. The left and right mean differences are smaller than their paired standard errors of 0.1013 and 0.0959. The shade difference of +0.000890 (+1.87%) exceeds its paired standard error of 0.000237. The follow-up alone gave +0.000759. These figures describe the sampled regions. Rare paths can make both means and uncertainty estimates unstable, and the shade shift needs further investigation.

On the first eight shade seeds, the original mean was 0.047292. With the tighter disk test and separate exit streams it was 0.047221. Adding the new survival rule gave 0.047767. Enabling the guide and pore split as well gave 0.048444. These diagnostic builds used the same coordinates and camera draws. A higher-budget reference with an independently validated estimator is needed to separate differences in rare-path coverage from bias.

## Changes to the estimator

1. [Long walks](../headers/SandSampling.h) use a survival ceiling of `((k+64)/(k+65))²` from leg 16 onward. Outside the guide cap the largest throughput channel also bounds survival. Surviving paths divide by the actual probability. In a lossless walk the reciprocal grows quadratically instead of exponentially. The expected number of steps stays finite.
2. At eligible isotropic scatters, a spherical grain model solves Snell's law backwards to propose directions near the sun. The mixture retains isotropic support. Both components receive the same phase divided by mixture density in the incident solid angle. [Real intersections](../source/Subsurface.cpp), Fresnel, absorption, contacts and visibility still determine whether the path contributes.
3. At an air-to-grain encounter with a reflected direction near the sun, a short visibility search can identify an open exit. Evaluate that branch with Fresnel weight F and continue transmission with 1 − F. Blocked or inconclusive searches fall back to regular Fresnel sampling.
4. Repeated exits from a walk get separate random streams for their lighting estimates. The solar-disk density test now allows only binary64 roundoff at the sampled boundary. The boundary change alone left the original 58 replayed means unchanged. No path energy is clipped or discarded based on brightness.

The first revision still assigned too little survival probability to paths aimed toward the sun. At (1046, 1012), the guide reduced the weight to 0.004654. Roulette immediately used that number as the survival probability, so the rare survivor returned to unit weight just before seeing the disk. This is a variance problem. The final sampler keeps the length limit alone for positive weights inside the cap until the next scatter. In matched two-sample replays, Y at (1046, 1012) fell from 22,799 to 108 and at (912, 928) from 11,584 to 269.

The quartz tests check a uniform furnace, a concentrated angular patch, a normal-incidence pore reflection (4% for index 1.5), nested random streams, guided survival and 4,080 survival decisions. The heated-air tests check the solar disk boundary. A 192 × 108 smoke test gave identical binary64 arrays with one and three workers.

## Reproduce

Run from the checkout root with the [Sun Court assets](../README.md#sun-court-with-broken-concrete). The comparison expects the historical `scree-4k` run (renderer source at `435d699`) and its original scene. Keep those files in place. The current renderer produces the revised runs. Use a new output stem if repeating a run.

```sh
cmake --build build/quartz-check -j 2 --target vxR vxr_replay vxr_quartz_test vxr_heat_test
build/quartz-check/vxr_quartz_test
build/quartz-check/vxr_heat_test
p=images/brutalist/heat
mkdir -p "$p/paths"
for spp in 2 6; do
    name=scree-guided-${spp}spp-4k
    build/quartz-check/vxR -r -scene "$p/scree-bank-rgb.vx" --accel bvh --seed 271828 \
        --rng path --threads 8 --quiet --res 3840x2160 --samples "$spp" \
        --out "brutalist/heat/$name.png" --stats-out "$p/$name.json" --checkpoint "$p/$name.vxcp"
    build/quartz-check/vxr_replay "$p/scree-bank-rgb.vx" tools/scree-58.xy "$spp" 271828 \
        "$p/paths/replay-$spp.txt" 2
done
build/quartz-check/vxr_replay "$p/scree-bank-rgb.vx" tools/scree-58.xy 2048 819119 \
    "$p/paths/check-means.txt" 2 --means
python3 -B tools/compare_scree_paths.py "$p/scree-guided-2spp-4k" "$p/scree-guided-6spp-4k" \
    --csv "$p/scree-58.csv" > "$p/scree-paths.json"
python3 -B tools/inspect_scree.py
```

[Replay](../tools/replay_scree.cpp) runs the renderer's pixel loop at the original 4K film coordinates. It takes a scene, a whitespace-separated list of x y pairs, sample count, seed, fresh output path and scene build worker count. The actual replay is serial. Only the replay target compiles event recording. Use `--means` for longer runs. Given all three matching trace files, append `--traces original.txt revised-2.txt revised-6.txt` to the comparison command to check every replayed RGB64 mean bit for bit. Replaying the revised estimator cannot recreate the original trace.

Logs are depth-first. Each row gives x, y, sample, bounce, event, three channels, two event-specific numbers and the object name where known. `sample` is the camera contribution with lens weight in the first extra column. `mean` is the final pixel. `roulette` records the pre-decision weight, leg and survival probability. `guide` gives the compensated weight, density relative to isotropic and mixture probability. `split` gives pre-split throughput, F and 1 − F. `poreSun` and `poreSky` give incoming radiance. `body` gives the weighted contribution at the exit. Adding all event rows would double-count light.
