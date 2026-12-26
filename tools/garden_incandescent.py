"""Generate the Garden at night, the softer mesh emitter and lights-out controls."""
import os
import re

from bunny_cap import repair
from instance_garden import ROOT, node

SOURCE = ROOT / "scenes/garden/instances/garden_pebbles_stress.vx"
OUT = ROOT / "images/incandescent"


def night():
    def relative(m):
        return m[1] + os.path.relpath(SOURCE.parent / m[2], OUT) + '"'

    scene = re.sub(r'\nnode\n\{[^}]*?type = "vx(?:Image|Dome|Volume)"[^}]*\}', '',
                   SOURCE.read_text())
    if re.search(r'type = "vx(?:\w*Light|Dome|Volume)"|\bemission\s*=', scene):
        raise ValueError("Unexpected light source in Garden")
    scene = re.sub(r'((?:filePath|albedoMap|roughnessMap) = ")([^"]+)"', relative, scene)
    ceramic = node("porcelain", "Shader", brdf="ggx", roughness=.45, ior=1.5)
    scene, count = re.subn(r'\nnode\n\{\nname = "beeswax"[^}]*\}', ceramic, scene)
    if count != 1 or scene.count('shader = "beeswax"') != 1:
        raise ValueError("Expected a single wax bunny")
    before = 'color = 247 239 224\n    shader = "beeswax"'
    if scene.count(before) != 1:
        raise ValueError("Unexpected rabbit material")
    return scene.replace(before, 'color = 143 124 112\n    shader = "porcelain"')


def reflector(scene):
    """An optional matte white bounce card just outside camera left."""
    (OUT / "bounce.ply").write_text("""ply
format ascii 1.0
element vertex 4
property double x
property double y
property double z
element face 2
property list uchar int vertex_indices
end_header
2.97 -0.69 -5.95
4.48 -0.69 -2.20
3.93 3.30 -2.20
2.42 3.30 -5.95
3 0 1 2
3 0 2 3
""")
    material = node("matte_panel", "Shader", brdf="ggx", roughness=.92, ior=1.45)
    panel = node("bounce_board", "Geometry", transform="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1",
                 filePath="bounce.ply", color=(210, 210, 210), shader="matte_panel")
    return scene + material + panel


def main():
    OUT.mkdir(exist_ok=True, parents=True)
    control = night()
    (OUT / "off.vx").write_text(control)
    # Keep the same geometry and reflection in every version. Linear RGB
    # is specified after the skin at normal incidence, in scene units.
    for name, emission, depth in (
        ("uniform", "6 2.7 1", None),
        ("bunny", "14.5 8 3.9", "1.5 2.05 2.65"),
    ):
        warm = f'shader = "porcelain"\n    emission = {emission}'
        if depth is not None:
            warm += f"\n    emissionOpticalDepth = {depth}"
        scene = control.replace('shader = "porcelain"', warm)
        (OUT / f"{name}.vx").write_text(scene)

    # Three concave underside caps on the original scan have overlapping
    # triangles. Keep the original for the before image and retriangulate
    # only those closures for the interior light integration.
    source = ROOT / "scenes/lunar_court/rabbit_closed.ply"
    repaired = OUT / "rabbit-emitter.ply"
    repair(source, repaired)
    soft = control.replace(os.path.relpath(source, OUT), repaired.name)
    soft = soft.replace("pixelSamples = 192", "pixelSamples = 192\n    meshLightSamples = 4")
    if soft.count(repaired.name) != 1 or soft.count("meshLightSamples = 4") != 1:
        raise ValueError("Unexpected Garden render settings or mesh")
    (OUT / "soft-off.vx").write_text(soft)
    light = """shader = "porcelain"
    emission = 0.93 0.15 0.018
    interiorEmission = 6.5 4.4 2.58
    emissionMeanFreePath = 0.28
    emissionCurvatureScale = 0.14"""
    soft = soft.replace('shader = "porcelain"', light)
    (OUT / "bunny-soft.vx").write_text(soft)
    for depth in (8, 12):
        if soft.count("rayDepth = 4\n") != 1:
            raise ValueError("Expected a single four-bounce render setting")
        variant = soft.replace("rayDepth = 4\n", f"rayDepth = {depth}\n")
        (OUT / f"bunny-depth{depth}.vx").write_text(variant)
        if depth == 8:
            (OUT / "card.vx").write_text(reflector(variant))
            # Keep the same interior light and average power per channel.
            for name, angular in (("facing", "emissionFacing = 0.86 0.77 0.99"),
                                  ("thermal", "emissionLayer = 3200 2200 0.8")):
                shaped = variant.replace("    interiorEmission", f"    {angular}\n    interiorEmission")
                (OUT / f"bunny-{name}.vx").write_text(shaped)


if __name__ == "__main__":
    main()
