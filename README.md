# vxR

vxR is an offline CPU ray tracer written in C++17. A scene is a text file of nodes: camera, lights, shaders, primitives, and render settings. The renderer shades each pixel with multiple samples and writes a display image plus a linear OpenEXR.

Two accelerators sit on top of each other. The scene accelerator visits whole objects: `broadphase` (the default, a flat list) or `bvh` (a bounding-volume hierarchy). Each triangle mesh then has its own accelerator, chosen with `VXR_MESH`: `bvh` (the default closest-hit triangle tree), `csr` (the cell grid), or `ref` (the older grid walk). A uniform voxel grid is also a geometry of its own, and a mesh can be voxelized into one.

An example render with depth of field: [sample image](https://drive.google.com/file/d/1jfJt2YT7y5JY8lYSBpWuf-h_S-4QZdX-/view?usp=sharing). Next realism work is listed in the [render quality roadmap](ROADMAP.md).

## What it renders

- **Voxel grid.** A uniform grid of active voxels. Resolution and size come from the scene. Without a `fill` attribute the grid builds a ground and a random sprinkle below `y = -0.57`. `fill = "sphere"` builds a ball of voxels around the grid center instead.
- **Primitives.** Spheres, finite cylinders, and planes.
- **Environment dome.** An image mapped on a sphere. `imageNode` is the visible background. `lightImageNode` is what missed rays and global-illumination samples read. `intensity` scales that light image only. `lightClamp` caps the brightest channel of one light sample so an HDR sun disk does not burn a few random hits; `0` leaves the sample unclamped. A small bright disk in that light image is also a sun: each shaded point traces one shadow ray toward it, and the light is the disk's integrated color after `intensity` and `lightClamp`. A wide bright sky is left to the hemisphere samples.
- **Meshes.** ASCII PLY files, either as triangle meshes or voxelized into a grid (`vxGridGeometry`). The per-mesh triangle BVH (default) is written beside the PLY as `<file>.<16 hex>.mbvh`. The hex is a hash of the transform. The cache is reused when the file size, modification time, transform, and builder version still match. `VXR_MESH=csr` and `VXR_MESH=ref` skip that tree.
- **Camera.** A perspective camera with focal length, film apertures, focus distance, and lens size for thin-lens depth of field. The node's 4x4 is Maya-style camera-to-world (translation in the last row); rays are built in camera space and then transformed. Optional `glow` and `glowSpread` trace a second ray from the same point on the lens, scattered by `glowSpread` radians, and add `glow` times its radiance. The color is still the double-precision sample, so a bright source blooms and a dim surface does not. The display image is the first time that energy is folded into 8 bits.
- **Lights.** Area, point, sphere, sun, directional, ambient, and image-based lights, with shadow rays. A dome can light the scene on its own.
- **Shading.** Diffuse response, glossy reflection, refraction (index 1.5), a one-hit subsurface scatter, and cosine-weighted hemisphere global illumination. Each lobe is a probability: a sample takes that ray when a random draw falls under the coefficient. Ray depth and samples per pixel are set in the scene. Shading is evaluated across a thread per column stride.
- **Output.** The sample buffer stays linear. After sampling, Intel Open Image Denoise filters that plate using the first-hit surface color and the world normal. A closed lens with no pixel jitter treats those features as clean; a lens or pixel radius prefilters them first. `--no-denoise` skips the filter. A `.exr` beside the picture stores the linear plate as 32-bit float. The `.jpg` or `.png` is a display grade of that plate: luminance runs through a filmic shoulder so a bright sun keeps its hue, then sRGB, then a dither into 8 bits. Default file is `image.0000001.jpg` in the working directory.

## Build

Requires CMake 3.16 or newer, a C++17 compiler, and zlib (OpenEXR is read with TinyEXR).

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Release builds compile with `-O3`, `-ffast-math`, and `-march=native`. On x86_64 they also enable SSE2 and SSSE3. Link-time optimization is turned on when the compiler supports it.

## Usage

```
./build/vxR -r -scene scenes/demo.vx
```

| Argument | Effect |
| --- | --- |
| `-r -scene <file.vx>` | Render the scene. `-r` must come first. |
| `--accel <name>` | Scene accelerator: `broadphase` (default) or `bvh`. |
| `--seed <n>` | Same image for any thread count. Each pixel is seeded from `n` and its index. |
| `--threads <n>` | Render threads. The default is `min(cores, 6)`. |
| `--res <W>x<H>` | Override the scene resolution. |
| `--samples <n>` | Override `pixelSamples`. |
| `--out <file.jpg>` | Output path. The default is `image.NNNNNNN.jpg`. |
| `--stats` | Print ray counts, timings, and sanity checks. |
| `--stats-out <file>` | Write those counters as JSON. Implies `--stats`. |
| `--quiet` | Skip the per-ray debug print. |
| `-at`, `-allTests` | Run the accelerator, grid, transform, and math unit tests. |
| `-help`, `--help` | Print the short help text. |

`VXR_MESH` selects the per-mesh accelerator: `bvh` (default), `csr`, or `ref`. `VXR_AT_SKIP_SCENES=1` skips scene files inside `-at`. `VXR_AT_SKIP_GRIDS=1` skips the voxel-grid cases. `VXR_AT_RAYS=N` caps the rays those tests cast.

`scenes/demo.vx` is the fuller example. `scenes/single.vx` is a smaller one. `scenes/cam_identity.vx`, `cam_orbit.vx`, `cam_roll.vx`, `cam_translated.vx`, and `obj_*.vx` are cheap 320x180 checks of camera and object 4x4s. `scenes/juan_kloofendal.vx` lights a mesh from an OpenEXR sky, with `intensity` and `lightClamp` on the dome. `scenes/bg_kloofendal.vx`, `scenes/bg_dof.vx`, `scenes/bg_panther.vx`, and `scenes/bg_statue.vx` are smaller setups of the same kind. The Kloofendal scenes point at a local `.exr` outside this repository; change `imagePath` before rendering them. Other paths inside a scene, including PLY and image files, are resolved relative to the scene file.

## Scene file

A `.vx` file is an ASCII list of `node` blocks. Each node has a `name`, a `type`, an `active` flag, and type-specific attributes. Inactive nodes are ignored. Several `vxRenderSettings` nodes can sit in one file; only the active ones are rendered.

Common types:

| Type | Role |
| --- | --- |
| `vxClock` | Frame range (`start`, `end`, `step`). |
| `vxRenderSettings` | Resolution, `pixelSamples`, `rayDepth`, `giMultiplier`. |
| `vxCamera` | Transform, focus, lens, and apertures. |
| `vxShader` | Diffuse, reflection, refraction, subsurface, and GI coefficients. A coefficient of `0` never fires that lobe. |
| `vxGrid` | Voxel resolution, size, and shader. Optional `fill`: `sphere` is a ball, `cave` fills the grid and clears `roomMin`..`roomMax`, a capsule of `mouthRadius` out through `mouth`, and a vertical shaft of `skylightRadius`. Optional `noiseScale`, `noiseCarve`, and `noiseAdd` eat holes out of the solid and grow lumps onto it. |
| `vxGridGeometry` | PLY file voxelized into the grid. |
| `vxGeometry` | PLY triangle mesh. |
| `vxSphere`, `vxCylinder`, `vxPlane` | Analytic primitives. |
| `vxDome` | Environment. `imageNode` is the background, `lightImageNode` is the light. Optional `intensity` and `lightClamp`. A compact bright disk in the light image casts shadows. |
| `vxAreaLight`, `vxPointLight`, `vxSphereLight`, `vxSunLight`, `vxDirectLight`, `vxAmbientLight`, `vxIBLight` | Lights. |
| `vxImage` | Image for a dome or an image-based light. `.exr` is read as linear HDR. JPEG, PNG, and the other formats stb_image supports are read as 8-bit. `gamma` and `gain` are applied when the image is sampled; use `gamma = 1.0` for an EXR sky. |

## Background

vxR started in 2002 as a personal renderer, after an attempt to implement subsurface scattering inside a shader network that did not expose enough render data. It has stayed a study project for C++ and rendering math. The scatter it ships now is one stored hit inside the surface, not a full random walk.
