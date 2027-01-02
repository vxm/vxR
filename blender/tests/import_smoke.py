import sys
from pathlib import Path
import bpy
root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "blender"))
import vxm
vxm.register()
bpy.context.scene.vxm.scene_file = str(root / "scenes/ggx_materials.vx")
assert bpy.ops.vxm.import_scene() == {'FINISHED'}
group = bpy.data.collections["vxM • ggx_materials.vx"]
assert len(group.objects) == 8
sphere = group.objects["ceramic_1_sphere"]
assert tuple(sphere.color) == (4/256, 53/256, 96/256, 1)
assert (sphere.location - __import__('mathutils').Vector((3, -1.7, .8))).length < 1e-5
bpy.context.scene.vxm.scene_file = str(root / "scenes/reef.vx")
assert bpy.ops.vxm.import_scene() == {'FINISHED'}
group = bpy.data.collections["vxM • reef.vx"]
assert len(group.objects) == 3
assert all(obj.type == "MESH" and len(obj.data.polygons) > 0 for obj in group.objects)
print("Geometry import smoke test passed")
from mathutils import Vector
obj = group.objects["tide0"]
first = obj.matrix_world @ obj.data.vertices[0].co
assert (first - Vector((-4, 4, 2.1341249729))).length < 1e-4, first
