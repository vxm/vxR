# Verdigris

Render from the repository root with the existing vxR executable.

```sh
./build/vxR -r -scene scenes/cinder.vx --accel bvh --threads 16 --seed 271828 --out verdigris/cinder.png
./build/vxR -r -scene scenes/basalt.vx --accel bvh --threads 16 --seed 271828 --out verdigris/basalt.png
```

The scenes use external lakeside_sunrise_4k.exr and kloofendal_48d_partly_cloudy_puresky_8k.exr maps. Adjust imagePath relative to the scene if needed. For proofs add `--res 800x450 --samples 12`.

The urn uses four complementary triangle groups sharing an origin. Exposed copper and trim use vxR conductor profiles. The oxide and patina use artist-selected GGX settings. The patch boundaries follow a procedural field sampled on mesh faces. The basalt mesh is Y-up and rests at local Y = −0.94. Use the stone shader from basalt.vx to reproduce its charcoal finish.

The included PLYs work directly with vxR. To regenerate the assets run Blender in background mode with `--factory-startup --python scenes/verdigris/build.py`. This replaces the generated meshes.

## 8K lens studies

Use the same render commands with scenes/sunlit.vx or scenes/lip.vx and a distinct output name. Both request 7680 × 4320 at 64 samples per pixel. The optional vxCamera setting `thinLens = 1` samples a uniform circular pupil. Lens size is the pupil radius in scene units. Focus distance is measured along the optical axis to a flat plane. Omit thinLens for the original ray construction.

Sunlit uses a 5.6 unit focus distance and 0.073 radius. Lip uses 3.13 and 0.037. With the historical swapped film axes, horizontal field of view is twice atan(tan(verticalAperture / 2) / focalLength). These are idealized optics without lens-specific aberrations.
