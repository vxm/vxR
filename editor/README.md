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
3. Drag the green **Move** arrow up to lift Venus out of the sand. Press **E** and drag the green ring to turn her around world Y. For precise edits, type a coordinate in the inspector and press Return or Tab. The position fields show the object origin in world units. **Active** controls whether vxR loads the node.
4. Orbit and dolly to inspect your changes. **Set Camera** writes the viewport pose to the active camera. Its focus distance and lens settings remain unchanged. **Camera** goes back to the stored pose.
5. **Render Preview** renders the current document from its scene camera, including unsaved changes. **Save** writes to the open file atomically. If the file changed externally, use **Save a Copy** to preserve both versions.

| Control | Action |
| --- | --- |
| Click / drag away from a handle | Select a visible surface / orbit |
| ⌘ click in the viewport or scene list | Add or remove a geometry from the selection |
| Shift-click in the list | Select a range of geometries |
| ⌘A in the viewport | Select the editable geometries matching the scene filter |
| ⌘G | Name the current selection and add it to **Saved Groups** |
| Q | Select without showing handles |
| W | Move along world X, Y or Z. Drag the white center in the view plane. |
| E | Rotate around a world axis by dragging its ring |
| R | Scale along a local axis for one mesh or a world axis for a group. Drag the white center right or up to enlarge uniformly, left or down to shrink. |
| Shift while dragging a handle | Snap the change to 0.1 scene units, 15° or 0.1× |
| Esc during a drag | Cancel the edit |
| S | Toggle **Solo** to isolate the selection in OpenGL |
| Shift-drag away from a handle or right-drag | Pan |
| Scroll | Dolly toward or away from the pivot |
| Option-drag | Translate the selected object in the view plane |
| F / C | Frame the selection / return to the scene camera |
| ⌘I | Reference an ASCII PLY mesh at the camera focus point in its original units |
| ⌘D | Duplicate with a unique name at the same position. Move the copy to separate it. |
| ⇧⌘D | Create a linked mesh instance and switch to Move |
| ⌘Z / ⇧⌘Z | Undo / redo a scene edit |
| ⌘O / ⌘S / ⇧⌘S | Open / save / save a copy |
| ⌘R | Start or stop a preview |

## Transform handles

Use the toolbar or press **Q W E R** with the viewport or scene list focused. X is red, Y green and Z blue. Grab an axis by its label, line or tip. During a drag, the active handle turns yellow and the viewport displays the change. Release to commit one undoable edit. **Solo** follows geometry selected in the list and clears when you select a non-drawable node. The full scene stays active for **Render Preview** and saving.

Meshes, mesh instances and height fields support all three tools. Rotation and scale use the center of the local bounding box, including for the inspector buttons. A mesh with an offset origin can therefore change its position fields while turning in place. Press **F** if the pivot is outside the view. Editing a mesh instance changes only that instance.

Spheres and grid bounds use the center scale handle to edit radius and size respectively. Cylinders use X or Z for radius, Y for height and the center for both. These primitives support translation and scaling. Moving a grid does not move separate carving nodes. Use the inspector for planes.

### Editing several objects

Select Venus, then ⌘ click the stairs. The inspector shows the selection and its shared pivot. Click a member name to inspect just that object, or **−** to remove it from the selection. In the viewport, ⌘ click picks through the gizmo. Shift-click also toggles a surface away from the handles. **Frame** and **Solo** work on the entire selection.

Move, rotate and scale operate on all selected placements in one undo step. Each object contributes its transformed bounding-box center once to the shared pivot. Rotation turns the objects and their positions around this point. Scale changes their sizes and spacing. Groups containing a sphere, cylinder or grid use uniform scale. Those primitives move around the pivot during rotation and retain their fixed orientations. Planes, inactive geometry, missing meshes and hidden prototypes are excluded from group transforms.

### Saving and recalling groups

1. Select one or more objects. Press **⌘G** or click **＋ New** in **Saved Groups** below the scene list.
2. Enter a unique name, click **Create Group** and save the scene with **⌘S**.
3. Reopen the file and click the group name. Studio clears the scene filter and selects the available members. **W**, **E**, **R**, **Frame** and **Solo** now work on that selection.

Groups can overlap. Try [Copper Court](examples/Copper-Court.vx) with **Copper trio** for the original statue and both instances, or **Linked pair** for the instances alone. These are saved selections. Objects retain independent transforms, and clicking an individual object still selects it separately.

Use **•••** beside a group to rename it, replace its members with the current selection or delete the group. Changing the selection alone leaves membership intact. Deleting a group keeps all its objects. Deleting an object in Studio removes it from every group and drops any groups left empty. Undo restores those memberships together with the object.

Studio saves memberships by unique node name in versioned `// vxRStudio.group v1` comments below the two required scene header lines. The renderer ignores those comments. Reordering nodes is safe. External tools that strip comments or rename nodes can break groups. Studio skips unavailable or ambiguous members on recall and retains their references until you replace membership.

### Linked mesh instances

Select a mesh and click **＋ Instance**. The new object starts at the same position, so drag an arrow to separate it. The original mesh stays independent. Studio creates or reuses an invisible `vxGeometry` prototype, then adds a `vxInstance` referencing it. Creating both nodes takes one undo step. Repeat **＋ Instance** on a placement to reuse its prototype and any per-placement material overrides. New instances from a prototype start at identity. Emissive meshes must remain standalone.

**Show Prototype** on an inheriting placement opens the shared source. **Select Instances** on a prototype or placement selects all drawable placements that reference it. Each has its own transform. Editing the shared mesh or its default material affects inheriting placements.

**Save** stores transforms, prototype references and named groups in the regular `.vx` file. **Save a Copy** rebases relative asset paths and keeps the selection. After reopening a scene, click a saved group to recall it or use **Select Instances** for all current placements of a prototype.

## Inspector

The scene list searches names and types, including inactive nodes. Text fields use scene syntax with quoted strings, space-separated numbers and bracketed 4 × 4 matrices. **＋ Attribute** accepts a line such as `roughnessVariation = 0.1`. The inspector checks value syntax and shape. Semantic constraints are still checked by vxR. Name and type are read-only. Removing or disabling a referenced node can leave unresolved references.

## Viewing and rendering

The **Solid** and **Wire** views draw triangle meshes, shared mesh instances, VXH1 height fields, spheres, cylinders and finite plane proxies. Grids appear as bounds. Volumes, voxel occupancy, engraving, individual lights, image textures and procedural material details remain editable through their nodes but are omitted from the viewport. Mesh preview supports ASCII triangles and quads, with limits of four million input vertices and four million triangles per PLY or four million samples per height field. Missing or unsupported mesh assets are counted in the status bar. Reload a scene to refresh externally modified assets.

The viewport uses approximate materials and a directional key that rotates with dome yaw. Spherical lenses use first-order framing. GPU preview buffers use floats. Document transforms and camera math use doubles. Editing one field preserves the other source text, including comments, inactive nodes, precision and line endings.

To see HDR illumination, bounce light and traced optics, build the main renderer at `build/vxR` using the [repository instructions](../README.md). The preview button runs a single-frame, single-settings scene at 640 × 360, 16 samples per pixel, seed 271828 and two workers. Each run writes a unique folder under `images/editor/` containing the scene snapshot, log, display PNG, float32 EXR and unfiltered float64 RGB NPY. **Reveal Files** opens that folder. Sun Court uses the local Kloofendal 8K EXR specified in its scene file. Sequence rendering stays in the main renderer.

The [Studio A/B testing roadmap](../ROADMAP.md#vxr-studio-and-ab-testing) describes planned side-by-side experiments, starting with the two linked statues in [Copper Court](examples/Copper-Court.vx). Today you can render each variant separately and inspect its files through **Reveal Files**.

## Tests

~~~sh
ctest --test-dir editor/build --output-on-failure
find scenes -name '*.vx' -print0 | xargs -0 editor/build/test_document
editor/build/vxRStudio.app/Contents/MacOS/vxRStudio scenes/brutalist/court.vx --smoke editor/build/check.png
~~~

The optional smoke test needs a desktop session and a fresh PNG and VX destination. It opens the scene, writes a translated test copy beside the requested PNG, checks that undo restores the input bytes, captures the OpenGL viewport and exits. The original scene is left alone.
