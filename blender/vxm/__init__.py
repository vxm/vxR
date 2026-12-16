"""Blender bridge for the standalone vxR renderer."""
import os
import math
import numpy as np
import shutil
import re
import subprocess
import tempfile
import time
import bpy
from bpy.props import StringProperty, IntProperty, BoolProperty, PointerProperty, EnumProperty, CollectionProperty


_DEFAULT_EXECUTABLE = "/Users/mblanc/Documents/GitHub/vxR/build/vxR"


class VXMAttribute(bpy.types.PropertyGroup):
    key: StringProperty(name="Attribute")
    value: StringProperty(name="Value")


class VXMNode(bpy.types.PropertyGroup):
    node_name: StringProperty()
    node_type: StringProperty()
    attributes: CollectionProperty(type=VXMAttribute)




class VXMSettings(bpy.types.PropertyGroup):
    scene_nodes: CollectionProperty(type=VXMNode)
    scene_index: IntProperty(default=0, min=0)
    scene_hash: StringProperty()
    accel: EnumProperty(name="Acceleration", items=[("bvh", "BVH", ""), ("broadphase", "Broadphase", "")], default="bvh")
    mesh_accel: EnumProperty(name="Mesh acceleration", items=[("bvh", "BVH", ""), ("csr", "CSR grid", ""), ("ref", "Reference", "")], default="bvh")
    grid_accel: EnumProperty(name="Grid traversal", items=[("optimized", "Occupancy hierarchy", ""), ("ref", "Reference", "")], default="optimized")
    mis: BoolProperty(name="Multiple importance sampling", default=True)
    executable: StringProperty(name="vxR executable", subtype="FILE_PATH",
                               default=_DEFAULT_EXECUTABLE if os.path.isfile(_DEFAULT_EXECUTABLE) else "")
    scene_file: StringProperty(name="vxR scene", subtype="FILE_PATH")
    samples: IntProperty(name="Samples", default=16, min=1)
    threads: IntProperty(name="Threads", default=4, min=1, max=1024)
    seed: IntProperty(name="Seed", default=271828, min=0)
    camera_source: EnumProperty(name="Camera", items=[("SCENE", "vxR scene", "Use the camera in the vxR scene"), ("BLENDER", "Blender", "Use the active Blender camera")], default="SCENE")
    master_path: StringProperty(name="RGB64 master", description="Optional path for raw linear RGB64 NPY", subtype="FILE_PATH")
    denoise: BoolProperty(name="Denoise", default=False)


def blender_camera_scene(content, depsgraph, width, height):
    from mathutils import Vector
    scene = depsgraph.scene
    obj = scene.camera
    if not obj:
        raise RuntimeError("Select an active Blender camera")
    obj = obj.evaluated_get(depsgraph)
    camera = obj.data
    if camera.type != 'PERSP' or camera.shift_x or camera.shift_y or camera.dof.use_dof:
        raise RuntimeError("Blender camera currently supports perspective, zero lens shift and no depth of field")
    world = obj.matrix_world
    def to_vxr(v):
        return Vector((v.x, v.z, -v.y))
    right = to_vxr(world.to_quaternion() @ Vector((1, 0, 0)))
    up = to_vxr(world.to_quaternion() @ Vector((0, 1, 0)))
    forward = to_vxr(world.to_quaternion() @ Vector((0, 0, -1)))
    origin = to_vxr(world.translation)
    # Camera.cpp rotates local XZ by 45 degrees and swaps film axes.
    k = math.sqrt(0.5)
    axis_x = (forward - up) * k
    axis_y = -right
    axis_z = (forward + up) * k
    matrix = [*axis_x, 0, *axis_y, 0, *axis_z, 0, *origin, 1]
    ratio = width * scene.render.pixel_aspect_x / (height * scene.render.pixel_aspect_y)
    fit = camera.sensor_fit
    if fit == 'AUTO':
        fit = 'HORIZONTAL' if ratio >= 1 else 'VERTICAL'
    sensor = camera.sensor_width if fit == 'HORIZONTAL' else camera.sensor_height
    tangent = sensor / (2 * camera.lens)
    # vxR swaps film axes in its camera space.
    tx = tangent if fit == 'HORIZONTAL' else tangent * ratio
    ty = tangent / ratio if fit == 'HORIZONTAL' else tangent
    node = f"""
node
{{
name = "blender_camera"
type = "vxCamera"
active = "true"
    transform = [ {' '.join(format(float(x), '.17g') for x in matrix)} ]
    focusDistance = 10
    lensSize = 0
    horizontalAperture = {2 * math.atan(tx):.17g}
    verticalAperture = {2 * math.atan(ty):.17g}
    focalLength = 1
    pixelRadius = 1
}}
"""
    pattern = r'node\s*\{[^{}]*type\s*=\s*"vxCamera"[^{}]*\}'
    content, count = re.subn(pattern, lambda _: node, content, count=1, flags=re.S)
    if count != 1 or re.search(pattern, content[content.find(node) + len(node):], re.S):
        raise RuntimeError("Blender camera requires exactly one vxCamera node")
    return content


class VXMEngine(bpy.types.RenderEngine):
    bl_idname = "VXM"
    bl_label = "vxM"
    bl_use_preview = False

    def render(self, depsgraph):
        settings = depsgraph.scene.vxm
        executable = bpy.path.abspath(settings.executable)
        scene_file = bpy.path.abspath(settings.scene_file)
        try:
            if not os.path.isfile(executable) or not os.access(executable, os.X_OK):
                raise RuntimeError("Choose an executable vxR binary in Render Properties")
            if not os.path.isfile(scene_file):
                raise RuntimeError("Choose an existing vxR scene in Render Properties")
            with open(scene_file, encoding="utf-8") as source:
                content = source.read()
            from .scene_options import apply
            content = apply(content, settings)
            width, height = self.resolution_x, self.resolution_y
            if settings.camera_source == "BLENDER":
                content = blender_camera_scene(content, depsgraph, width, height)
            clocks = re.findall(r'node\s*\{[^{}]*type\s*=\s*"vxClock"[^{}]*\}', content, re.S)
            for clock in clocks:
                start = re.search(r'\bstart\s*=\s*([\d.]+)', clock)
                end = re.search(r'\bend\s*=\s*([\d.]+)', clock)
                if not start or not end or float(end.group(1)) - float(start.group(1)) != 1 or "dollyStart" in clock:
                    raise RuntimeError("This first bridge supports single-frame scenes without dolly animation")
            with tempfile.TemporaryDirectory(prefix="vxm-blender-") as directory:
                display = os.path.join(directory, "frame.png")
                logpath = os.path.join(directory, "render.log")
                if settings.camera_source == "BLENDER" or settings.scene_hash:
                    # Resolve original asset paths before writing the temporary scene.
                    base = os.path.dirname(scene_file)
                    content = re.sub(r'((?:imagePath|filePath)\s*=\s*")([^"]+)(")',
                                     lambda m: m[1] + os.path.abspath(os.path.join(base, m[2])) + m[3], content)
                    temporary_scene = os.path.join(directory, "camera.vx")
                    with open(temporary_scene, "w", encoding="utf-8") as output:
                        output.write(content)
                    scene_file = temporary_scene
                command = [executable, "-r", "-scene", scene_file, "--out", display,
                           "--res", f"{width}x{height}", "--samples", str(settings.samples),
                           "--threads", str(settings.threads), "--seed", str(settings.seed),
                           "--accel", settings.accel, "--quiet"]
                if not settings.mis:
                    command.append("--no-mis")
                if not settings.denoise:
                    command.append("--no-denoise")
                with open(logpath, "w+", encoding="utf-8") as log:
                    environment = os.environ.copy()
                    environment["VXR_MESH"] = settings.mesh_accel
                    environment["VXR_GRID"] = settings.grid_accel
                    proc = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT, env=environment)
                    while proc.poll() is None:
                        if self.test_break():
                            proc.terminate()
                            try:
                                proc.wait(timeout=5)
                            except subprocess.TimeoutExpired:
                                proc.kill()
                                proc.wait()
                            return
                        time.sleep(0.2)
                    if proc.returncode:
                        log.seek(0)
                        raise RuntimeError("vxR failed: " + log.read()[-3000:])
                exr = os.path.join(directory, "frame.exr")
                if not os.path.isfile(exr):
                    raise RuntimeError("vxR did not produce the expected EXR")
                if settings.master_path:
                    master = bpy.path.abspath(settings.master_path)
                    if self.is_animation:
                        stem, ext = os.path.splitext(master)
                        master = f"{stem}.{depsgraph.scene.frame_current:04d}{ext or '.npy'}"
                    shutil.copyfile(os.path.join(directory, "frame.npy"), master)
                result = self.begin_result(0, 0, width, height)
                try:
                    image = bpy.data.images.load(exr, check_existing=False)
                    try:
                        if tuple(image.size) != (width, height):
                            raise RuntimeError("vxR returned an image with unexpected dimensions")
                        pixels = np.empty(width * height * 4, dtype=np.float32)
                        image.pixels.foreach_get(pixels)
                        result.layers[0].passes["Combined"].rect = pixels.reshape(-1, 4)
                    finally:
                        bpy.data.images.remove(image)
                finally:
                    self.end_result(result)
        except (OSError, RuntimeError, ValueError) as error:
            self.report({'ERROR'}, str(error))
            raise


class VXMImportScene(bpy.types.Operator):
    bl_idname = "vxm.import_scene"
    bl_label = "Import Scene Geometry"
    bl_description = "Import supported scene geometry as editable Blender objects"
    bl_options = {'REGISTER', 'UNDO'}

    def execute(self, context):
        from .import_scene import import_scene
        try:
            count = import_scene(context, bpy.path.abspath(context.scene.vxm.scene_file))
        except (OSError, ValueError, KeyError, RuntimeError) as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        self.report({'INFO'}, f"Imported {count} objects")
        return {'FINISHED'}


class VXMLoadOptions(bpy.types.Operator):
    bl_idname = "vxm.load_options"
    bl_label = "Load Scene Options"
    bl_description = "Load the scene nodes and their attributes into Blender"

    def execute(self, context):
        from .scene_options import load
        settings = context.scene.vxm
        try:
            with open(bpy.path.abspath(settings.scene_file), encoding="utf-8") as source:
                load(source.read(), settings)
        except (OSError, ValueError) as error:
            self.report({'ERROR'}, str(error))
            return {'CANCELLED'}
        self.report({'INFO'}, f"Loaded {len(settings.scene_nodes)} nodes")
        return {'FINISHED'}


class VXMAddAttribute(bpy.types.Operator):
    bl_idname = "vxm.add_attribute"
    bl_label = "Add Attribute"

    def execute(self, context):
        settings = context.scene.vxm
        if settings.scene_index >= len(settings.scene_nodes):
            return {'CANCELLED'}
        settings.scene_nodes[settings.scene_index].attributes.add()
        return {'FINISHED'}


class VXMRemoveAttribute(bpy.types.Operator):
    bl_idname = "vxm.remove_attribute"
    bl_label = "Remove Added Attribute"
    index: IntProperty()

    def execute(self, context):
        node = context.scene.vxm.scene_nodes[context.scene.vxm.scene_index]
        node.attributes.remove(self.index)
        return {'FINISHED'}


class VXM_UL_nodes(bpy.types.UIList):
    def draw_item(self, context, layout, data, item, icon, active_data, active_propname, index):
        layout.label(text=item.node_name + "  •  " + item.node_type, icon='NODE')


class VXMPanel(bpy.types.Panel):
    bl_label = "vxM"
    bl_idname = "RENDER_PT_vxm"
    bl_space_type = 'PROPERTIES'
    bl_region_type = 'WINDOW'
    bl_context = "render"
    COMPAT_ENGINES = {'VXM'}

    def draw(self, context):
        layout = self.layout
        settings = context.scene.vxm
        for prop in ("executable", "scene_file", "camera_source", "samples", "threads", "seed", "denoise", "mis", "accel", "mesh_accel", "grid_accel", "master_path"):
            layout.prop(settings, prop)
        layout.operator("vxm.import_scene", icon="IMPORT")
        layout.operator("vxm.load_options", icon="FILE_REFRESH")
        if settings.scene_nodes:
            layout.template_list("VXM_UL_nodes", "", settings, "scene_nodes", settings, "scene_index", rows=5)
            if settings.scene_index < len(settings.scene_nodes):
                node = settings.scene_nodes[settings.scene_index]
                for index, attribute in enumerate(node.attributes):
                    row = layout.row(align=True)
                    if attribute.key in ("name", "type"):
                        row.label(text=attribute.key)
                        row.label(text=attribute.value)
                    else:
                        row.prop(attribute, "key", text="")
                        row.prop(attribute, "value", text="")
                        op = row.operator("vxm.remove_attribute", text="", icon="X")
                        op.index = index
                layout.operator("vxm.add_attribute", icon="ADD")


classes = (VXMAttribute, VXMNode, VXMSettings, VXMEngine, VXMImportScene, VXMLoadOptions, VXMAddAttribute, VXMRemoveAttribute, VXM_UL_nodes, VXMPanel)


def register():
    for cls in classes:
        bpy.utils.register_class(cls)
    bpy.types.Scene.vxm = PointerProperty(type=VXMSettings)


def unregister():
    del bpy.types.Scene.vxm
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)


if __name__ == "__main__":
    register()
