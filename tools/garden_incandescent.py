"""Generate the Garden at night and a matching lights-out control."""
import os
import re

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


if __name__ == "__main__":
    main()
