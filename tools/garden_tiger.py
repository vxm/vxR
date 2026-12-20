"""Create matched close and wide Garden views under the original HDR sky.

Run python3 tools/garden_tiger.py to generate original, stripes, raven and
lucy in images/tiger. Files ending in _garden keep the original wide camera.
"""
from math import cos, radians, sin, sqrt
import os
import re

from instance_garden import ROOT, node

SOURCE = ROOT / "scenes/garden/instances/garden_pebbles_stress.vx"
OUT = ROOT / "images/tiger"

# World-space ellipsoids measured on the 84³ tiger. Fan the cuts out over the
# curved flank, leaving ribs of the original glazed shell between them.
STRIPES = (
    ((1.813, -.179, -2.918), (.032, .088, .075), -32),
    ((1.918, -.167, -2.890), (.035, .126, .076), -25),
    ((2.019, -.158, -2.884), (.032, .142, .076), -16),
    ((2.120, -.166, -2.930), (.035, .122, .083), -3),
    ((2.221, -.188, -2.925), (.033, .147, .088), 11),
)

# Two overlapping openings through the plinth face the cameras. The third
# opens the roof to the bright part of the sky. Keep the two bottom rows.
OPENING = (
    ((2.004, -.538, -3.102), (.155, .133, .215), 0),
    ((1.966, -.484, -3.270), (.150, .148, .200), 0),
    ((2.005, -.421, -3.073), (.116, .098, .126), 0),
)


def close_camera():
    eye = (1.60, .208, -5.20)
    target = (2.07, -.35, -2.91)
    dx, dy, dz = (a-b for a, b in zip(target, eye))
    length = sqrt(dx*dx + dy*dy + dz*dz)
    flat = sqrt(dx*dx + dz*dz)
    forward = (dx/length, dy/length, dz/length)
    right = (dz/flat, 0, -dx/flat)
    up = (-dx*dy/(flat*length), flat/length, -dz*dy/(flat*length))
    row = lambda sign: [(a+sign*b)*sqrt(.5) for a, b in zip(forward, right)] + [0]
    placement = row(1) + list(up) + [0] + row(-1) + list(eye) + [1]
    return node("persp", "Camera", transform=" ".join(map(str, placement)), thinLens=1,
                focusDistance=length-.12, lensSize=.0035, horizontalAperture=1.2332671535,
                verticalAperture=1.8, focalLength=3.33, pixelRadius=1)


def source():
    def relative(m):
        return m[1] + os.path.relpath(SOURCE.parent/m[2], OUT) + '"'
    return re.sub(r'((?:filePath|densityFile|imagePath|albedoMap|roughnessMap) = ")([^"]+)"',
                  relative, SOURCE.read_text())


def cuts(prefix, ellipsoids):
    return "".join(node(f"{prefix}_{i}", "GridCut", grid="tiger_blocks",
                        center=center, radii=radii, roll=roll)
                   for i, (center, radii, roll) in enumerate(ellipsoids))


def striped(scene):
    # Fill the enclosed cells with ochre before the cuts expose the core.
    scene, count = re.subn(r'(name = "tiger_blocks"\ntype = "vxGrid"[^}]*?)\n\}',
                           r'\1\n    interiorPalette = 4\n}', scene)
    assert count == 1
    return scene + cuts("stripe", STRIPES)


def sculpture(mesh, scale, yaw, x, z, min_y, shader, color):
    # Rest the lowest PLY vertex on the top face of voxel layer 1.
    y = -.7 + 2 * (1.4384 / 84) - scale * min_y
    c, s = scale*cos(radians(yaw)), scale*sin(radians(yaw))
    matrix = f"{c} 0 {-s} 0 0 {scale} 0 0 {s} 0 {c} 0 {x} {y} {z} 1"
    path = os.path.relpath(ROOT / "geometry" / f"{mesh}.ply", OUT)
    return node("inner_sculpture", "Geometry", filePath=path, transform=matrix,
                smoothAngle=48, shader=shader, color=color)


def write(name, scene):
    close, n = re.subn(r'\nnode\n\{\nname = "persp"\ntype = "vxCamera"[^}]*\}\n', close_camera(), scene)
    assert n == 1
    for suffix, content in (("", close), ("_garden", scene)):
        path = OUT / (name + suffix + ".vx")
        path.write_text(content)
        print(path)


def main():
    OUT.mkdir(exist_ok=True, parents=True)
    scene = source()
    write("original", scene)
    write("stripes", striped(scene))
    hollow = scene + cuts("opening", OPENING)
    write("raven", hollow + sculpture("raven_skull", .16, -137, 2.011187, -2.981372,
                                      .022738, "sun", (216, 153, 65)))
    write("lucy", hollow + sculpture("lucyTop_2", .19, 6, 2.012884, -3.004914,
                                     .003273, "ivory", (236, 217, 181)))


if __name__ == "__main__":
    main()
