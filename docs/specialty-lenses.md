# Specialty lens studies

The [optical test](../tools/test_specialty_lenses.cpp) uses the original [Garden](../scenes/garden_glass/quartz-triplet.vx) and [Fallen Quartz](../scenes/brutalist/fallen-quartz.vx) scene files. From the repository root, build and run it with

```sh
cmake -S . -B build/quartz-check -DCMAKE_BUILD_TYPE=Release
cmake --build build/quartz-check --target vxr_specialty_test -j 2
./build/quartz-check/vxr_specialty_test
```

The default run reads scene transforms and selected mesh vertices. It traces camera optics without lighting or image generation. To also write three complete scene variants and verify their camera nodes, give it a fresh output directory.

```sh
./build/quartz-check/vxr_specialty_test --write-scenes build/lens-studies
```

The exporter preserves geometry, placements and lighting, rebases asset paths, sets two workers and enables spectral transport. It leaves existing output files alone. The scenes still depend on the original local meshes and HDR panoramas. The [optical designs](../data/lenses/README.md) use circular rear stops for these studies. Each preset sets a fixed gain for unit axial throughput at 587.5618 nm. The optional two-reflection ghost branch is tested separately and stays off in the exported cameras. The exporter reloads each camera and checks a world-space ray against the prescription at 450, 550 and 650 nm.

## What the tests measure

Each spot uses 48 × 48 deterministic samples of the pupil at a single sensor point. Radiometric weights include Fresnel losses and absorption in glass. Blocked paths contribute zero to throughput. The reported radii are weighted RMS spreads **on a subject plane in millimetres**. They describe geometric rays, with diffraction and sensor integration left out. Near-corner throughput is relative to the axis at 99% of both positive gate half-extents.

| Scene variant | Gate width | Stop | Focus from rear stop | Near-corner throughput |
|---|---:|---:|---:|---:|
| `quartz-triplet-anamorphic.vx` | 30 mm | 3 mm | 843.92 mm | 64.4% |
| `quartz-triplet-splitDiopter.vx` | 30 mm | 3 mm | 832.09 mm | 71.2% |
| `fallen-quartz-probe.vx` | 6 mm | 1.4 mm | 242.00 mm | 97.7% |

**Garden panorama.** Keep the original eye and axis. Set the focus depth from vertex 1330 of the closed rabbit scan. Near the axis a millimetre of horizontal sensor displacement spans 1.368 times as much subject width as the equivalent vertical displacement. Use this ratio as an initial horizontal expansion for viewing. At the depth of the tiger's tunnel, the defocused central bundle has horizontal and vertical RMS spreads of 0.310 and 0.424 mm. At half horizontal field, changing from 450 to 650 nm shifts the centroid on the focus plane by 0.024 mm.

**Garden split.** Aim between that rabbit landmark and the centre of the tiger's front opening (`opening_1`). The 0.897 D attachment is rotated 139.61° to place the tunnel behind the glass and the bunny in the open half. Tracing the two fields to each depth gives the following separation.

| Field | Near plane at 495.17 mm | Far plane at 832.09 mm |
|---|---:|---:|
| Covered, tiger | 0.031 mm | 0.957 mm |
| Open, rabbit | 0.554 mm | 0.064 mm |

Rotating the attachment another 180° spoils both intended foci. A separate axial test moves the edge 4 mm off axis so all ten surfaces are present. It checks direct transmission and each of the 45 double-reflection paths against the normal-incidence Fresnel products and extra glass thicknesses.

**Quartz probe.** The axis points at the centroid of the exposed triangle joining vertices 12, 13 and 14 of `stone1869`. The front vertex lies 26.83 mm from that plane. Local magnification is 0.189×. Refocusing to the depth of vertex 12 on `stone1942` shortens the sensor gap by 0.255 mm and increases the field span on the original plane by 0.62%. The separate [quartz test](../tools/test_quartz.cpp) checks the dunes and neighbouring placements. All 128 centre-field rays at each of 450, 550 and 650 nm reached the intended chip. These tests leave housing collisions, full-frame visibility and the appearance under the HDR sky unverified.

## A sunlit quartz grain on Venus

The [Sun Court generator](../tools/brutalist_scree.py) can reuse the probe prescription exported above. The original floor chips lie in deep shade. For this second shot the camera moves to `grain684`, by a deposit on the bronze. It keeps the probe's 242 mm focus, 6 mm gate, 1.4 mm stop and sensor gain. The target follows the grain's local Y axis to a point near its exposed surface. The scene includes the same roof, broken concrete, 10,020 instances, heated air and HDR sky as the lower wide shot. The housing is absent, so the probe cannot cast a shadow.

After generating `build/lens-studies/fallen-quartz-probe.vx` above, run this small spectral test from the repository root.

```sh
cmake --build build/quartz-check --target vxR -j 2
python3 -B tools/brutalist_scree.py --out build/sun-court \
  --probe-camera build/lens-studies/fallen-quartz-probe.vx
mkdir -p images/brutalist/heat
./build/quartz-check/vxR -r -scene build/sun-court/scree-grain.vx --accel bvh --rng path \
  --seed 271828 --threads 2 --quiet --res 320x180 --samples 48 \
  --out brutalist/heat/grain684-spectral.png --stats-out images/brutalist/heat/grain684-spectral.json
```

In the first 48-sample test the center chip had visible edge highlights. The adjacent gravel looked too rounded and the exposed metal lacked fine surface detail. In the 57,600 raw pixels, median linear Y was 0.102 and two pixels exceeded 100. The maximum was 376.65. Both extremes lay near the top margin of the image. The signed RGB projection can also yield negative components at low sampling. Repeat with independent seeds and record the bright paths before attributing these colors to dispersion. This small test checks framing and exposure. It does not establish convergence.
