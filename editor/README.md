# vxR Studio

A macOS OpenGL editor for existing vxR ASCII scenes. The app has its own CMake project and links AppKit, OpenGL and QuartzCore. The renderer has no editor dependency. **Render Preview** runs an already built copy of vxR as a separate process.

## Launch

From the repository root on macOS with CMake and the Apple command line tools installed, run

~~~sh
cmake -S editor -B editor/build -DCMAKE_BUILD_TYPE=Release
cmake --build editor/build -j 2
open editor/build/vxRStudio.app
~~~

You can also double-click [Launch.command](Launch.command) in Finder. It builds the editor and opens the app. The initial file is [Sun Court](../scenes/brutalist/court.vx). To start with another scene, pass a path to the executable.

~~~sh
editor/build/vxRStudio.app/Contents/MacOS/vxRStudio scenes/ggx_conductors.vx
~~~

The app expects this checkout to remain at its build location. If macOS requests access to the folder containing your scenes, use the system dialog. **Open** lets you select a scene if the initial file is unavailable.

## First edit

1. Choose **Save a Copy** to open a working copy. The editor rewrites relative mesh, height, density, image, lens and texture references when changing folders. Assets stay in place.
2. Click Venus in the viewport. Change her shader using the menu in the inspector or click **Edit Shader** to change the material shared by objects that reference it.
3. Change a coordinate or a field and press Return or Tab. The three position fields are in world units. The rotation buttons turn around world Y at the object origin. The scale buttons multiply all three basis vectors. **Active** controls whether vxR loads the node.
4. Orbit and dolly to inspect your changes. **Use View as Camera** writes the viewport pose to the active camera. Its focus distance and lens settings remain unchanged. **Camera** goes back to the stored pose.
5. **Render Preview** renders the current document from its scene camera, including unsaved changes. **Save** writes to the open file atomically. If the file changed externally, use **Save a Copy** to preserve both versions.

| Control | Action |
| --- | --- |
| Click / drag | Select a visible surface / orbit |
| Shift-drag or right-drag | Pan |
| Scroll | Dolly toward or away from the pivot |
| Option-drag | Translate the selected object in the view plane |
| F / C in the viewport | Frame the selection / return to the scene camera |
| ⌘I | Reference an ASCII PLY mesh at the camera focus point in its original units |
| ⌘D | Duplicate with a unique name at the same position. Move the copy to separate it. |
| ⌘Z / ⇧⌘Z | Undo / redo a scene edit |
| ⌘O / ⌘S / ⇧⌘S | Open / save / save a copy |
| ⌘R | Start or stop a preview |

The scene list searches names and types, including inactive nodes. Text fields use scene syntax with quoted strings, space-separated numbers and bracketed 4 × 4 matrices. **＋ Attribute** accepts a line such as `roughnessVariation = 0.1`. The inspector checks value syntax and shape. Semantic constraints are still checked by vxR. Name and type are read-only. Removing or disabling a referenced node can leave unresolved references.

## Viewing and rendering

The **Solid** and **Wire** views draw triangle meshes, shared mesh instances, VXH1 height fields, spheres, cylinders and finite plane proxies. Grids appear as bounds. Volumes, voxel occupancy, engraving, individual lights, image textures and procedural material details remain editable through their nodes but are omitted from the viewport. Mesh preview supports ASCII triangles and quads, with limits of four million input vertices and four million triangles per PLY or four million samples per height field. Missing or unsupported mesh assets are counted in the status bar. Reload a scene to refresh externally modified assets.

The viewport uses approximate materials and a directional key that rotates with dome yaw. Spherical lenses use first-order framing. GPU preview buffers use floats. Document transforms and camera math use doubles. Editing one field preserves the other source text, including comments, inactive nodes, precision and line endings.

To see HDR illumination, bounce light and traced optics, build the main renderer at `build/vxR` using the [repository instructions](../README.md). The preview button runs a single-frame, single-settings scene at 640 × 360, 16 samples per pixel, seed 271828 and two workers. Each run writes a unique folder under `images/editor/` containing the scene snapshot, log, display PNG, float32 EXR and unfiltered float64 RGB NPY. **Reveal Files** opens that folder. Sun Court uses the local Kloofendal 8K EXR specified in its scene file. Sequence rendering stays in the main renderer.

## Tests

~~~sh
ctest --test-dir editor/build --output-on-failure
find scenes -name '*.vx' -print0 | xargs -0 editor/build/test_document
editor/build/vxRStudio.app/Contents/MacOS/vxRStudio scenes/brutalist/court.vx --smoke editor/build/check.png
~~~

The optional smoke test needs a desktop session and a fresh PNG and VX destination. It opens the scene, writes a translated test copy beside the requested PNG, checks that undo restores the input bytes, captures the OpenGL viewport and exits. The original scene is left alone.
