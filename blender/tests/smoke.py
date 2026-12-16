import sys, bpy
from pathlib import Path
root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "blender"))
import vxm
vxm.register()
scene = bpy.context.scene
scene.render.engine = "VXM"
scene.vxm.executable = str(root / "build/vxR")
scene.vxm.scene_file = str(root / "scenes/ggx_materials.vx")
scene.vxm.samples = 2
scene.render.resolution_x = 80
scene.render.resolution_y = 45
scene.render.resolution_percentage = 100
scene.render.filepath = "/private/tmp/vxm-smoke.png"
bpy.ops.render.render(write_still=True)
scene.vxm.camera_source = "BLENDER"
scene.camera.location = (0, -12, 9)
scene.camera.rotation_euler = (1.0, 0, 0)
bpy.ops.render.render(write_still=True)
print("VXM_SMOKE_SUCCESS", bpy.data.images.get("Render Result").size[:])
