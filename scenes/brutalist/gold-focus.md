# Gold in Sand · Anamorphic focus study

Open [Juno](scope-juno.vx) or [Venus](scope-venus.vx) in Studio. The two scenes differ only in `focusDistance`. The golden head of Juno rests on a foreground drift and tilts toward the stairs. The copper Venus and the Colima dogs lean on different axes. See the [Juno](../garden/companion-credits.txt), [Colima](../garden/scan-credits.txt) and [Venus](../garden/venus-credit.txt) scan credits.

## Shadows and skies

Kloofendal supplies all of the light. The closer roof edges and the parapet of a stepped tower about 32 m from the court occlude parts of the finite solar disk at different distances from the sculptures. The rear wing about 60 m from the camera is visible through a ceiling opening. Both are geometry in [court-tower.ply](court-tower.ply). Leave dome MIS enabled.

Compare [open sky](scope-open.vx) with [the tower](scope-venus.vx) to see the effect of removing both wings. [Pretoria](scope-pretoria.vx) and [Sunflowers](scope-sunflowers.vx) retain the same exposure, geometry and Venus focus. The panoramas rotate to match the horizontal bearing of the sun. Solar elevation, irradiance, color and the visible background can all change. The three sky files are local EXRs named in the scenes under `~/Documents/HDRI`.

The oak changes only five overhead spans. Its 34 beams have worn edges and mapped end grain, knots, roughness and long grain. The wall marks are thin geometric strokes of lime-colored paint. They break at the joints and circular tie sockets. Terrain slope and correlated wind-aligned noise control the quartz, amber and dark pigment map over the displaced sand. This is an appearance model. It does not simulate mineral deposition.

## Camera

The [original study](relics.vx) leads to a [concrete court](gold-venus.vx), then a [timber court](timber-venus.vx) with a spherical [Court 178i](../../data/lenses/court-178i.lens) camera. The latter scales the geometric dimensions of [Garden 44i](../../data/lenses/garden-44i.lens) by four. Use [the timber queue](../../queues/timber-focus.queue) to revisit that spherical camera.

The final pair uses the [anamorphic design](../../data/lenses/README.md) with a 5× larger optical assembly, 145 mm gate, 17.5 mm rear stop with seven curved blades and fixed gain 360. The model scales actual glass dimensions, including the moving cylindrical doublet. One scene unit stays one metre. The glass paths use Fresnel transmission, refraction and absorption at 587.5618 nm. Both scenes use RGB transport and leave optional ghosts off. This experimental design has no commercial calibration.

The camera moved 1.35 m back along its optical axis for both shots. The focus marks on the scans stay fixed. Studio first picked them at pixel indices (113, 250) and (379, 111) from the 640 × 360 Court scout at 14.42524 m. The headless regression repeats both picks, then transfers each hit to the new camera.

| Focus | Axial depth | Central squeeze (approx.) | Relative corner throughput (approx.) |
| --- | ---: | ---: | ---: |
| Juno | 7.14118 m | 1.393× | 34% |
| Venus | 15.31557 m | 1.413× | 29% |

The sensor integrates rectangular film areas with a fixed 1.4× ratio for native square-pixel viewing. The 3840 × 2160 images already include that expansion. Focus moves the sensor and the front doublet. Both framing and squeeze vary slightly. Avoid using the pixel difference between A and B as a pure measure of defocus.

## Render and review

From the repository root, run the [serial queue](../../queues/anamorphic-focus.queue). Keep the same executable, state directory, assets and scene paths for recovery. These jobs use two workers, 64 fixed samples per pixel, ten bounces, path-addressed RNG and seed 271828. The build shown here also bounds the TinyEXR thread pool.

~~~sh
cmake -S . -B build-court -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_CXX_FLAGS=-DTINYEXR_MAX_THREADS=2 '-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O3 -DNDEBUG'
cmake --build build-court -j 2 --target vxR
mkdir -p images/brutalist/anamorphic-focus
build-court/vxR --queue queues/anamorphic-focus.queue --threads 2 --resume
~~~

Each job produces a display PNG, a denoised scene-linear float32 EXR, an unfiltered scene-linear float64 RGB NPY, a statistics file and a per-pixel checkpoint. Use Studio’s **Render → Inspect RGB64** to measure the NPY masters. To create comparison views and the optional print from existing files, these macOS commands require libpng and pkg-config.

~~~sh
clang++ -std=c++17 -O2 -fno-fast-math -ffp-contract=off -Iheaders -Ieditor \
  -isystem third_party/stb -Ithird_party/tinyexr tools/gold_focus_review.cpp \
  source/TripletLens.cpp source/Vector.cpp source/Ggx.cpp editor/ABPixels.cpp \
  -Wl,-dead_strip -o build-court/gold_focus_review
clang++ -std=c++17 -O2 -fno-fast-math -ffp-contract=off -Ieditor -Ithird_party/tinyexr \
  $(pkg-config --cflags libpng) -DTINYEXR_MAX_THREADS=2 tools/court_print.cpp \
  editor/ABPixels.cpp source/tinyexr_impl.cpp -lz $(pkg-config --libs libpng) -o build-court/court_print
dir=images/brutalist/anamorphic-focus
build-court/gold_focus_review "$dir"
build-court/court_print "$dir/juno-4k.exr" "$dir/juno-print.png"
build-court/court_print "$dir/venus-4k.exr" "$dir/venus-print.png"
~~~

Run [gold_focus_review](../../tools/gold_focus_review.cpp) without arguments for the lens measurements alone. It solves for the pupil centroid at each mark and estimates X and Y RMS spread using 131,072 pupil samples. Local axis derivatives approximate the projection into display pixels. The estimates omit cross-axis coupling, diffraction, pixel integration, path noise and denoising. They describe geometric optics independently of the rendered images.

| Focus | Film distance (mm) | Juno RMS X / Y (px) | Venus RMS X / Y (px) |
| --- | ---: | ---: | ---: |
| Juno | 183.969 | 0.39 / 0.29 | 1.51 / 1.70 |
| Venus | 179.979 | 1.22 / 1.63 | 0.31 / 0.21 |

Open the [linked comparison](gold-focus.html) after generating its local files. Use the slider or switch between A and B. The unfiltered preview applies Studio’s zero-EV display transform to the RGB64 samples. In `raw-details.png` the left column focuses on Juno and the right column on Venus. The two rows show the head and the figure at native scale. Each crop centres on its own projected mark without resampling.

The optional [16-bit SDR print](../../tools/court_print.cpp) applies a gentler toe and highlight compression to linear luminance. It rolls saturated highlights toward neutral and encodes sRGB once. Use the EXR or NPY directly as input. The print is a viewing interpretation, separate from the render, with no added local light, blur, sharpening or grain.

To regenerate the court scenes from the original study, run these in order. Save any manual edits to the generated scenes and meshes first.

~~~sh
python3 -B tools/brutalist_gold_focus.py
python3 -B tools/brutalist_timber_court.py
python3 -B tools/brutalist_anamorphic.py
~~~
