# The Lunar Court

The [variants](variants/) include three portrait cameras ([porcelain](variants/porcelain.vx), [copper](variants/copper.vx) and [eclipse](variants/eclipse.vx)), a [neutral color reference](variants/neutral.vx) for Primary Court and the [exact 180° rotation](variants/half-turn.vx) with square studded floor panels. Each file resolves assets relative to its own directory.

## Daylight Court

[Daylight Court](../daylight_court.vx) keeps the low view, sculpture arrangement and 24 grids of Studded Court. A single Pretoria Gardens HDR dome at 132 degrees illuminates the scene through the lattice. The two area lights are removed. The camera uses a thin lens focused on the central platform.

The rabbit and amber sphere use heterogeneous wax with forward scattering. The closed rabbit is derived from [the bundled scan](../bun_zipper.ply). Each of its five open boundary loops was capped by joining the reversed boundary edges to their loop centroid. The original triangles are unchanged. The measured gold, copper and bronze materials combine anisotropic GGX with the existing isotropic multiple-scattering approximation. Darker stone and lacquer on the side plinths keep the pale center distinct.

Set the sky path to your local `pretoria_gardens_4k.exr`. The scene uses four local meshes under `geometry/` that are excluded from Git, namely `dogs.ply`, `dancing_faun_low.ply`, `tiger_snake.ply` and `tennyson_1.ply`.

```sh
mkdir -p images/daylight
./build/vxR -r -scene scenes/daylight_court.vx --threads 16 --accel bvh --seed 271828 --quiet --res 960x540 --samples 24 --out "$PWD/images/daylight/preview.jpg"
./build/vxR -r -scene scenes/daylight_court.vx --threads 16 --accel bvh --seed 271828 --quiet --res 3840x2160 --samples 128 --out "$PWD/images/daylight/court_4k.png"
```

## Atelier Court

The [left vessel](../atelier_left.vx) and [right vessel](../atelier_right.vx) variants retain the Daylight Court camera position, focal length, focus distance and single Pretoria Gardens HDR sky. Both enlarge the glass sphere from radius 0.307 to 0.435 and the amber sphere from 0.124 to 0.227, with resized stands. A gold-rimmed vessel assembled from the four [Verdigris](../verdigris/README.md) urn meshes sits on the floor close to the camera. The names follow the side of the finished image.

| Setting | Left vessel | Right vessel |
| --- | ---: | ---: |
| Lens radius | 0.0175 | 0.016 |
| Bunny mean free path in world units | 0.0014 | 0.00085 |
| Samples per pixel | 192 | 256 |

Both rabbits retain heterogeneous subsurface scattering and rough dielectric boundaries. The right variant adds subtle curvature variation in the wax and finer micro-bumps. These compositions change several settings together. For an isolated comparison start from [the earlier rough boundary scene](../daylight_court_rough.vx), change only the beeswax mean free path (0.0032, 0.0014 or 0.0006) and compare 128 and 384 samples with the seed fixed. Leave the amber material unchanged.

Use the same external meshes and sky as Daylight Court. The scene files specify the 4K resolution and sample counts.

```sh
mkdir -p images/atelier
for side in left right; do
  ./build/vxR -r -scene "scenes/atelier_$side.vx" --threads 16 --accel bvh --seed 271828 --quiet --out "$PWD/images/atelier/atelier_$side.png"
done
```

## Studded Court

[Studded Court](../studded_court.vx) keeps the low camera and assets of The Court Gallery. The tiger turns 158 degrees around Y and the faun turns 92 degrees in the opposite direction. Each foreground corner has five six-by-six studded plates inset into the floor. Their stepped edges leave the center aisle clear.

```sh
./build/vxR -r -scene scenes/studded_court.vx --threads 16 --accel bvh --seed 271828 --quiet --res 1280x720 --samples 22 --out studded_court/preview.jpg
./build/vxR -r -scene scenes/studded_court.vx --threads 16 --accel bvh --seed 271828 --quiet --stats --out studded_court/court.png
```

## The Court Gallery

The [low-angle view](../court_gallery.vx) keeps the colored grids from Primary Court. The camera height drops from 5.37 to 1.66 scene units. A focal length of 3.12 gives a horizontal field of view of about 44 degrees. The dogs and Tennyson bust sit on separate plinths beside the colored walls. Six gold rings surround the suspended copper sphere.

This scene also needs the local files `geometry/dogs.ply` and `geometry/tennyson_1.ply`. The rings use `armillary.ply`, a separate mesh from the original nine parts.

```sh
./build/vxR -r -scene scenes/court_gallery.vx --threads 16 --accel bvh --seed 271828 --quiet --res 896x504 --samples 18 --out court_gallery/preview.jpg
./build/vxR -r -scene scenes/court_gallery.vx --threads 16 --accel bvh --seed 271828 --quiet --stats --out court_gallery/gallery.png
```

## Primary Court

[Primary Court](../primary_court.vx) adds three 51³ lattice grids to the Sculpture Garden. The blue and red walls run along the sides, with a dark grille behind the dial. The overhead grid admits daylight. Both area lights are white. The walls and matching side plinths reflect blue and red, while the top of the rabbit's stand reflects green. All five surfaces use the same opaque GGX paint.

To isolate the color transfer, set only the `color` of `wing2`, `wing0`, `harbour`, `terrace` and `table` to `100 100 100` in a copy. Keep the seed and lighting fixed. The Sculpture Garden assets below are required.

```sh
./build/vxR -r -scene scenes/primary_court.vx --threads 16 --accel bvh --seed 271828 --quiet --res 960x540 --samples 24 --out primary_court/prism.jpg
./build/vxR -r -scene scenes/primary_court.vx --threads 16 --accel bvh --seed 271828 --quiet --stats --out primary_court/primary.png
```

## Sculpture Garden

The [revised composition](../lunar_sculpture_garden.vx) leaves the rabbit mesh unadorned. A copper dancing faun and a pale tiger flank the dial. A rotated overhead lattice casts diagonal shadows across the floor and sculptures. The carved voxel shell now surrounds the small foreground gold sphere.

This version also needs `geometry/dancing_faun_low.ply` and `geometry/tiger_snake.ply`. Both are local assets excluded from Git. It uses the same Pretoria panorama as the original.

```sh
./build/vxR -r -scene scenes/lunar_sculpture_garden.vx --accel bvh --seed 271828 --threads 16 --quiet --out lunar_sculpture_garden/garden.png
```

## Original composition

The [scene](../lunar_court.vx) pairs two castings of the same rabbit. The central figure uses the smooth Stanford bunny mesh. The copper figure on the left voxelizes it at 35 cells per side. On the right a carved shell reveals a gold sphere. Two perforated screens and an overhead lattice shape the daylight.

## Render

The `sky` node reads `../../../r-export/pretoria_gardens_4k.exr` relative to the scene file. This daylight panorama lives outside the repository. If it is elsewhere on your machine, set `imagePath` to its location. Keep `gamma = 1` for linear HDR. The dome uses the full range of the image, with a warm area light on the copper and a cooler fill on the glass.

Run from the project root. The first command previews the 16∶9 composition. The second renders the native 3840 × 2160 frame with 160 samples per pixel and ray depth 4.

```sh
./build/vxR -r -scene scenes/lunar_court.vx --accel bvh --seed 271828 --threads 16 --quiet --res 1120x630 --samples 32 --out lunar_court/preview.jpg
./build/vxR -r -scene scenes/lunar_court.vx --accel bvh --seed 271828 --threads 16 --quiet --stats --out lunar_court/the-lunar-court.png
```

The output folder is `images/lunar_court/`. The unfiltered `.npy` master preserves the binary64 light transport result. The linear float32 EXR and display image use a separate denoised copy. The camera focuses just in front of the main figure. Keep the aspect ratio when overriding the resolution.

## Where to look

| Cells per side | Grid nodes | Construction |
| --- | --- | --- |
| 10, 23 | `harbour`, `terrace` | Two heights of studded jade plinth cut with the cave room bounds |
| 11 | `portal0`, `portal2` | Solid box foundations for the outer columns |
| 15 | `almanac` | Carved red plate beneath the gold ball |
| 19 | `eclipse` | Sphere with noise carved through to the gold core |
| 32 | `dust` | Default ground and scattered voxels around the amber bead |
| 35 | `echo` | Copper casting from `bun_zipper.ply` |
| 54 | `retable` | Thin wall cut from a larger volume behind the dial |
| 85 | `canopy` | Overhead `lattice.ply` casting a pattern across the floor |
| 91 | `lace0`, `lace2` | Two voxelizations of the open fretwork |

The floor is an analytic plane. Beveled, capped cylinders form the stands and columns. The eyes, hour markers, glass and planets are analytic spheres. The dark eye inlays and copper nose are separate parts. Move `eye0`, `eye1` and `cameo` with `rabbit` if changing the pose.

The `sun`, `rose` and `alloy` shaders use the gold, copper and bronze conductor profiles. Procedural color, roughness, micro-bumps and curvature vary the finishes. The bronze includes a dielectric patina. The clear sphere uses reflection and refraction, and the small amber bead uses subsurface scattering.

## Edit the ornament

The scene loads the supplied ASCII PLY files directly. To change the pattern, edit [make_meshes.py](make_meshes.py) and regenerate the nine custom parts into a separate directory for comparison.

```sh
python3 scenes/lunar_court/make_meshes.py build/lunar_court
```

The generator uses the Python standard library. The two existing meshes `bun_zipper.ply` and `lattice.ply` are independent of it.
