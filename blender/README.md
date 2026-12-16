# vxM Blender bridge

This independent Blender extension launches the existing vxR executable. The renderer has no Blender dependency.

Install the `vxm` folder as an extension or add its parent to Blender's Python path and register `vxm`. Select vxM in Render Properties and choose the vxR executable and an existing single-frame .vx scene. Configure samples and threads, then render with F12.

Choose either the scene camera or the active Blender camera in Render Properties. The Blender camera supports perspective projection with zero shift and depth of field disabled. Blender coordinates map (X, Y, Z) to vxR (X, Z, −Y). The bridge uses the materials from the vxR scene. Each render loads the scene again. Persistent grids, full timeline integration and native Blender geometry are future work. EXR transfer uses float32 while vxR performs its calculations and accumulation in binary64. The temporary RGB64 master is discarded after the render.

Tested with Blender 5.4 Alpha. The bridge can be tested without installing it using the included headless smoke test.

Set RGB64 master to an absolute NPY path to retain the raw binary64 result. Animation renders append the Blender frame number. Each frame starts a separate vxR process.

## Import scene geometry

In Render Properties select a .vx scene, then click **Import Scene Geometry** in the vxM panel. Supported active `vxGeometry` and `vxGridGeometry` PLY meshes, spheres and cylinders are added to a new collection. The scene's Y-up coordinates are converted to Blender's Z-up coordinates. Importing again creates another collection.

Grid meshes show their original triangle surfaces. The voxelized grid, carved volume and fractal voxels are not imported. Materials and lights are not recreated. The imported objects are editable references for composition, and edits do not yet change the vxR scene used by F12. Spheres and cylinders are viewport meshes that approximate the analytic shapes.

## Scene options

Click **Load Scene Options** in Render Properties to load the nodes from the selected .vx file. Select a node to inspect and edit its attributes. Values use vxR syntax, including quotes around strings, spaces between vector components and brackets around matrices. The add button lets you enter optional or future vxR attributes. The X button removes an attribute. The renderer validates its own values when it builds the scene.

Blender stores your edits in the .blend file and applies them to a temporary scene for F12. The source .vx file remains unchanged. If the source changes on disk, reload the options before rendering. Reloading replaces the edits stored in Blender. Scene resolution and samples are overridden by the Blender render size and vxM Samples control. Selecting the Blender camera also overrides the vxCamera node.

The panel also exposes acceleration choices, multiple importance sampling, denoising, thread count and the seed. Existing node attributes include material, fractal, grid, light, image and camera settings. Attributes absent from a scene must be added by name. This is a general scene-value editor rather than a fully typed editor, and it does not add new nodes or translate Blender geometry edits back to vxR.
