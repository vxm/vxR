import sys
from pathlib import Path
import bpy
root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "blender"))
import vxm
from vxm.scene_options import apply
vxm.register()
settings = bpy.context.scene.vxm
settings.executable = str(root / "build/vxR")
settings.scene_file = str(root / "scenes/ggx_materials.vx")
settings.samples = 4
scene = bpy.context.scene
scene.render.engine = "VXM"
scene.render.resolution_x = 80
scene.render.resolution_y = 45
scene.render.resolution_percentage = 100
scene.render.filepath = "/private/tmp/vxm-before.png"
bpy.ops.render.render(write_still=True)
assert bpy.ops.vxm.load_options() == {'FINISHED'}
source = Path(settings.scene_file).read_text()
assert apply(source, settings) == source
node = next(n for n in settings.scene_nodes if n.node_name == "ceramic_1_sphere")
color = next(a for a in node.attributes if a.key == "color")
color.value = "255 0 0"
new = node.attributes.add()
new.key = "testCustomAttribute"
new.value = "42"
changed = apply(source, settings)
assert "color = 255 0 0" in changed and "testCustomAttribute = 42" in changed
settings.mis = False
scene.render.filepath = "/private/tmp/vxm-after.png"
bpy.ops.render.render(write_still=True)
assert Path("/private/tmp/vxm-after.png").read_bytes() != Path("/private/tmp/vxm-before.png").read_bytes()
try:
    apply(source + "\n# changed", settings)
    raise AssertionError("Stale scene accepted")
except ValueError:
    pass
print("Options rendered and stale scene rejected")
