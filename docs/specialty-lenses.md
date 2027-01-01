# Three camera studies without rendering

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
