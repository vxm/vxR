"""Create matched close and wide Garden views under the original HDR sky.

Run python3 tools/garden_tiger.py to generate original, stripes, raven, lucy,
the deeper raven at four grid resolutions, celadon glazes and two low fog
studies in images/tiger. Files ending in _garden keep the original wide camera.
"""
from math import cos, exp, radians, sin, sqrt
import os
import re

from instance_garden import GROUND, ROOT, node

SOURCE = ROOT / "scenes/garden/instances/garden_pebbles_stress.vx"
OUT = ROOT / "images/tiger"
SIZE = 1.4384
ORIGINAL_SEAT = GROUND + 2 * SIZE / 84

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

# Lift the entrance arch slightly to clear the beak at the deeper position.
# A smaller skylight farther back admits direct sun across the upper feathers.
DEEP_OPENING = (
    OPENING[0],
    (OPENING[1][0], (.150, .161, .200), 0),
    ((2.022, -.380, -2.944), (.056, .055, .039), 0),
)


def camera(eye, target, focal, lens, focus=None):
    dx, dy, dz = (a-b for a, b in zip(target, eye))
    length = sqrt(dx*dx + dy*dy + dz*dz)
    flat = sqrt(dx*dx + dz*dz)
    forward = (dx/length, dy/length, dz/length)
    right = (dz/flat, 0, -dx/flat)
    up = (-dx*dy/(flat*length), flat/length, -dz*dy/(flat*length))
    row = lambda sign: [(a+sign*b)*sqrt(.5) for a, b in zip(forward, right)] + [0]
    placement = row(1) + list(up) + [0] + row(-1) + list(eye) + [1]
    return node("persp", "Camera", transform=" ".join(map(str, placement)), thinLens=1,
                focusDistance=length-.12 if focus is None else focus, lensSize=lens,
                horizontalAperture=1.2332671535, verticalAperture=1.8, focalLength=focal, pixelRadius=1)


def set_camera(scene, view):
    result, n = re.subn(r'\nnode\n\{\nname = "persp"\ntype = "vxCamera"[^}]*\}\n', view, scene)
    if n != 1:
        raise ValueError("Expected one Garden camera")
    return result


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


def sculpture(mesh, scale, yaw, x, z, min_y, shader, color, seat=ORIGINAL_SEAT):
    y = seat - scale * min_y
    c, s = scale*cos(radians(yaw)), scale*sin(radians(yaw))
    matrix = f"{c} 0 {-s} 0 0 {scale} 0 0 {s} 0 {c} 0 {x} {y} {z} 1"
    path = os.path.relpath(ROOT / "geometry" / f"{mesh}.ply", OUT)
    return node("inner_sculpture", "Geometry", filePath=path, transform=matrix,
                smoothAngle=48, shader=shader, color=color)


def raven(x, z, seat=ORIGINAL_SEAT):
    return sculpture("raven_skull", .16, -137, x, z, .022738, "sun", (216, 153, 65), seat)


def deeper_raven(scene, resolution):
    cell = SIZE / resolution
    grid, count = re.subn(
        r'(name = "tiger_blocks"\ntype = "vxGrid"[^}]*?resolution = )84(\n[^}]*?bevelRadius = )[^\n]+',
        rf'\g<1>{resolution}\g<2>{.165 * cell}', scene)
    assert count == 1
    # The scan's sloping floor spans several layers at higher resolutions.
    # Voxelize a level patch in the same grid, snapping its top to a cell face.
    seat = GROUND + round((ORIGINAL_SEAT - GROUND) / cell) * cell
    x, z = 2.070, -2.833
    shelf = node("raven_seat", "GridGeometry", grid="tiger_blocks", filePath="seat.ply",
                 transform=f"1 0 0 0 0 1 0 0 0 0 1 0 {x} {seat - cell / 2} {z} 1")
    # Offset from the center of the circular foot to the PLY origin at yaw -137°.
    bird = raven(x - .00744157, z - .00287676, seat)
    return grid + shelf + cuts("opening", DEEP_OPENING) + bird


def celadon(scene, pattern=None, variation=.16, strength=.70):
    """Paint just the tiger, preserving the other grids and the light paths."""
    fields = f"\n    blockVariation = {variation}"
    if pattern:
        fields += f'\n    circlePattern = "{pattern}"\n    circleStrength = {strength}'
    painted, count = re.subn(r'(name = "tiger_blocks"\ntype = "vxGrid"[^}]*?)\n\}',
                             r'\1' + fields + '\n}', scene)
    assert count == 1
    return painted


def amphora(scene):
    """Replace the left 22³ relief and all six of its grid writers."""
    court, n = re.subn(r'\nnode\n\{\nname = "tile200(?:_section\d+)?"[^}]*\}\n', '', scene)
    if n != 7 or 'grid = "tile200"' in court:
        raise ValueError("Unexpected left Garden tile")
    glaze = node("honey_glaze", "Shader", brdf="ggx", roughness=.355, ior=1.49,
                 roughnessVariation=.065, roughnessScale=.02, albedoVariation=.31,
                 albedoScale=.047, albedoSeed=29, albedoColor=(214, 150, 97),
                 bumpStrength=.022, bumpScale=.0045, curvatureStrength=.45,
                 curvatureScale=.018, edgeColor=(222, 174, 111), cavityColor=(86, 37, 12),
                 curvatureRoughness=.21)
    # The scanned foot starts at y=0. Leave space on both sides of the handles.
    c, s = .66 * cos(radians(19)), .66 * sin(radians(19))
    transform = f"{c} 0 {-s} 0 0 0.66 0 0 {s} 0 {c} 0 3.295 {GROUND} -2.012 1"
    path = os.path.relpath(SOURCE.parent.parent / "vase.ply", OUT)
    vase = node("left_companion", "Geometry", filePath=path, transform=transform,
                smoothAngle=52, shader="honey_glaze", color=(148, 92, 44))
    return court + glaze + vase


def mist(x, d, z):
    """Three winding banks with clear pockets and a thin lifted crest.

    d is the vertical coordinate in the 0.36-unit reference volume.
    The scene bounds compress this field into a shallow layer at floor level.
    """
    ripple = .15*sin(3.6*x+4*z) + .08*cos(3.4*z-5*x)
    f = z + ripple
    a = exp(-((f+3.03-.33*sin(1.9*x))/.31)**2)
    b = exp(-((f+1.38+.43*sin(2.6*x+.9*z))/.53)**2)
    c = exp(-((f-1.22-.68*cos(1.5*x-2.2*z))/.9)**2)
    h = .025 + .083*a + .113*b + .14*c
    swirls = 1 + .28*sin(2.7*x+2.1*z+11*d) + .16*sin(8*x-3*z+14*d)
    floor = exp(-(d/(h*swirls))**2)
    wisp = exp(-((d-h*swirls*1.14)/(.018+h*.28))**2)
    fade = max(0., min(1., (z+4.2)/.65, (3.9-z)/.7, (4.2-abs(x))/.6, (.36-d)/.06))
    return fade * (.14+.86*a+.78*b+.59*c) * (.75*floor+.58*wisp)


def write_garden(scene):
    low = scene.replace("boundsMin = -4.2 -0.7 -3.4", "boundsMin = -4.2 -0.7 -4.7")
    low = low.replace("boundsMax = 4.2 2.9 3.9", "boundsMax = 4.2 -0.36 3.9\n    density = 5.8")
    if low.count("boundsMin = -4.2 -0.7 -4.7") != 1 or low.count("density = 5.8") != 1:
        raise ValueError("Unexpected Garden volume")
    view = camera((.55, 1.66, -10.45), (-.242, .694, 0.), 2.85, .016, 10.1883757292)
    nx, ny, nz = 128, 32, 120
    density = OUT / "garden-wisps.txt"
    with density.open("w", encoding="ascii") as out:
        for k in range(nz):
            for j in range(ny):
                row = (mist(-4.2+8.4*(i+.5)/nx, .36*(j+.5)/ny, -4.2+8.1*(k+.5)/nz)
                       for i in range(nx))
                print(*row, file=out)
    volume = node("ground_mist", "Volume", boundsMin=(-4.2, GROUND, -4.2),
                  boundsMax=(4.2, -.565, 3.9), density=62, absorption=(.003,)*3,
                  scattering=(.158,)*3, anisotropy=.4, scatterOrders=8,
                  resolution=(nx, ny, nz), densityFile=density.name)
    silk, n = re.subn(r'\nnode\n\{\nname = "ground_mist"\ntype = "vxVolume"[^}]*\}\n',
                      volume, set_camera(scene, view))
    if n != 1:
        raise ValueError("Expected one Garden volume")
    for name, content in (("ground", low), ("centered", set_camera(low, view)), ("silk", silk)):
        path = OUT / f"garden-{name}.vx"
        path.write_text(content)
        print(path)


def write(name, scene):
    close = set_camera(scene, camera((1.60, .208, -5.20), (2.07, -.35, -2.91), 3.33, .0035))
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
    write("raven", hollow + raven(2.011187, -2.981372))
    write("lucy", hollow + sculpture("lucyTop_2", .19, 6, 2.012884, -3.004914,
                                     .003273, "ivory", (236, 217, 181)))
    (OUT / "seat.ply").write_text("""ply
format ascii 1.0
element vertex 4
property double x
property double y
property double z
element face 2
property list uchar int vertex_indices
end_header
-0.108 0 -0.108
-0.108 0 0.108
0.108 0 0.108
0.108 0 -0.108
3 0 1 2
3 0 2 3
""")
    for resolution in (84, 128, 168, 224):
        write(f"raven-{resolution}", deeper_raven(scene, resolution))
    detail = deeper_raven(scene, 224)
    write("raven-variation", celadon(detail))
    for pattern in ("rings", "disk", "rim"):
        write("raven-" + pattern, celadon(detail, pattern))
    write("raven-glaze", celadon(detail, "rings", variation=.25, strength=1))
    court = amphora(celadon(detail, "rings"))
    write("raven-amphora", court)
    write_garden(court)


if __name__ == "__main__":
    main()
