"""Make the quartz Garden and optional Z-only tiger framing studies."""
import argparse
from math import cos, sin, radians, hypot, isfinite
import re

import numpy as np

from garden_open import open_court
from garden_crystal import OUT, replace_node
from garden_tiger import camera, sculpture, set_camera
from instance_garden import IDENTITY, node


def edit(scene, name, modify):
    block = r'\nnode\n\{\nname = "' + re.escape(name) + r'"\n[^}]*\}\n'
    scene, n = re.subn(block, lambda m: modify(m[0]), scene)
    if n != 1:
        raise ValueError(name)
    return scene


def numbers(values):
    return " ".join(map(str, values))


def place(x, y, z):
    return f"1 0 0 0 0 1 0 0 0 0 1 0 {x} {y} {z} 1"


def new_position(block, target):
    return re.sub(r"(transform = \[(?:[^ ]+ ){12})[^\]]+",
                  lambda m: m[1] + numbers(target) + " 1", block)


def stand(name, x, z, base, h, radius, shader, color, bevel):
    return node(name, "Cylinder", transform=place(x, base+h/2, z),
                radius=radius, height=h, shader=shader, color=color, bevelRadius=bevel)


ICE = (208, 229, 243)
GILT = (219, 150, 61)


def tiger(scene, x, z, height):
    # Scale every participant about the old floor contact. The landing,
    # skylight, two openings and bird remain registered to the same voxels.
    old = np.array((2.07, -.7, -2.91))
    new = np.array((x, -.7 + height, z))

    def transform(block):
        def attribute(m):
            key = m[1]
            data = np.fromstring(m[2].strip('[]'), sep=' ')
            if key == 'transform':
                matrix = data.reshape(4, 4)
                if 'type = "vxGrid"' not in block:
                    matrix[:3, :3] *= 2
                matrix[3, :3] = new + 2 * (matrix[3, :3] - old)
                return key + ' = [' + numbers(data) + ']'
            return key + ' = ' + numbers(new + 2 * (data - old) if key == 'center' else 2 * data)
        return re.sub(r'(transform|size|bevelRadius|center|radii) = ([^\n]+)', attribute, block)

    for name in ('tiger_blocks', 'tiger_scan', 'raven_seat', 'inner_sculpture',
                 'opening_0', 'opening_1', 'opening_2'):
        scene = edit(scene, name, transform)
    scene += stand("tiger_shoe", x, z, -.7, .055, 1.26, "onyx", (6,8,12), .015)
    scene += stand("tiger_gilt", x, z, -.645, .017, 1.217, "sun", GILT, .004)
    scene += stand("tiger_stone", x, z, -.628, height-.072, 1.238, "lazurite", ICE, .023)
    return scene


def ambers(scene, placements):
    # A single shared solid. Its source coordinates include the first
    # stone's original floor position. Rotate and scale about that contact.
    prototype = node("resin_pebble", "Geometry", prototype=1, transform=IDENTITY,
                     shader="resin", color=(255,255,255), filePath="amber.ply",
                     glassAbsorption=(.42,4.52,18.2))
    scene = replace_node(scene, "amber", prototype)
    for i,(x,z,scale,angle) in enumerate(placements):
        s, c = scale*sin(radians(angle)), scale*cos(radians(angle))
        tx, tz = x-.42*c+3.49*s, z+.42*s+3.49*c
        ty = -.699999*(1-scale)
        matrix = f"{c} 0 {-s} 0 0 {scale} 0 0 {s} 0 {c} 0 {tx} {ty} {tz} 1"
        scene += node(f"amber_{i}", "Instance", source="resin_pebble", transform=matrix)
    return scene


def quartz(tiger_forward=0.0):
    scene = (OUT / "court-selective.vx").read_text()
    scene = set_camera(scene, camera((.55,1.66,-10.45),(-.084,.476,0),2.58,.016,10.1883757292))
    stone = node("lazurite", "Shader", brdf="ggx", ior=1.53, roughness=.248,
                 roughnessVariation=.049, roughnessScale=.018, bumpStrength=.012, bumpScale=.003,
                 subsurfaceMeanFreePath=.013, roughBoundary=1, subsurfaceGuides=1,
                 subsurfaceDensityVariation=.85, subsurfaceAbsorptionVariation=.19,
                 subsurfaceScale=.135, subsurfaceSeed=128, subsurfaceAnisotropy=.29,
                 subsurfaceVeinStretch=1.8, subsurfaceVeinWidth=.225,
                 subsurfaceVeinColor=(251,177,194))
    scene = replace_node(scene, "lazurite", stone)
    for name in ("azure_base","azure_column","azure_cap","blue_plinth"):
        scene = edit(scene, name, lambda b: re.sub('color = .*', 'color = '+numbers(ICE), b))
    jade = sculpture("lucyTop_2", .75, 300, .827, -1.298, .003273, "nephrite",
                     (128,219,157), seat=.144).replace('"inner_sculpture"', '"jade_lucy"')
    scene = replace_node(scene, "jade_lucy", jade)
    # The camera is on the negative Z side. Keep the original gravel layout
    # for the comparison, including the patch exposed behind the plinth.
    x,z = 2.30,-3.18
    scene = tiger(scene, x, z - tiger_forward, .32)
    # Give the painted sphere its own narrow pedestal behind the larger cat.
    # Its original floor tile would intersect the new tiger plinth.
    for name in ("tile210", "tile210_relief"):
        scene = replace_node(scene, name, "")
    for name, y in (("ember",1.415),("seed_ring",.9505),("oyster",.8950292307692307)):
        scene = edit(scene, name, lambda b: new_position(b, (2.88,y+.15,-1.34)))
    scene += stand("ember_column", 2.88, -1.34, -.7, 1.7000584615384615,
                   .18, "onyx", (12,21,23),.014)
    scene = edit(scene, "raptor", lambda b: new_position(b, (.84,-.7,-2.87)))
    stones = [(.42,-3.49,1,0), (.072,-3.60,.63,35), (.235,-3.81,.39,-32),
              (-.65,-3.30,.78,-26),(-.91,-3.49,.46,12),(-.59,-3.56,.39,78)]
    scene = ambers(scene, stones)
    # Clear gravel underneath the new plinth and the amber.
    seats = [(x,z,1.26),(2.88,-1.34,.18)] + [(a,b,.253*s) for a,b,s,_ in stones]
    def keep(m):
        matrix = re.search(r'transform = \[([^\]]+)', m[0])[1].split()
        px, _, pz = map(float, matrix[12:15])
        if any(hypot(px-a, pz-b) < r+float(matrix[5]) for a,b,r in seats):
            return ""
        return m[0]
    return open_court(re.sub(r'\nnode\n\{\nname = "river\d+"\n[^}]*\}\n', keep, scene))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tiger-forward", type=float, default=0.0, metavar="DISTANCE",
                        help="Move the tiger, raven and stand toward the camera along −Z in scene units")
    args = parser.parse_args()
    if not isfinite(args.tiger_forward) or args.tiger_forward < 0:
        parser.error("Expected a finite, nonnegative distance")
    suffix = f"-forward-{args.tiger_forward:g}" if args.tiger_forward else ""
    path = OUT / f"quartz{suffix}.vx"
    path.write_text(quartz(args.tiger_forward))
    print(path)
