"""Generate a Garden Court variant with carved rosettes and two turned vessels."""
from math import sin, cos, tau
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT.parent / "lunar_court"))
from make_meshes import Mesh


def surface(mesh, rings, segments=192):
    start = len(mesh.vertices)
    for j, ring in enumerate(rings):
        mesh.vertices.extend(ring(tau*i/segments) for i in range(segments))
        if j:
            for i in range(segments):
                a = start + (j-1)*segments + i
                b = start + (j-1)*segments + (i+1) % segments
                mesh.faces.extend([(a, a+segments, b), (b, a+segments, b+segments)])


def flower(petals):
    # A continuous relief with interleaved lobes, a raised centre and a square border.
    mesh = Mesh()
    def ring(r):
        def point(t):
            x, z = r*cos(t), r*sin(t)
            d = max(abs(x), abs(z))
            lobe = (.5+.5*cos(petals*t+6*r))**2
            h = .112*sin(r*tau/.64)**2*lobe + .022*cos(35*r)**2
            if r > .32:
                h = .025 + .022*cos(2*petals*t)**2
            if d > .35:
                h = .052
            return x, h, z
        return point
    surface(mesh, (ring(i*.006) for i in range(93)))
    mesh.save(ROOT / f"relief{petals}.ply")


def vessel(name, profile, flutes):
    mesh = Mesh()
    def ring(r, y, amplitude):
        def point(t):
            radius = r + amplitude*cos(flutes*t + 6*y)
            return radius*cos(t), y, radius*sin(t)
        return point
    surface(mesh, (ring(*row) for row in profile))
    mesh.save(ROOT / f"{name}.ply")


def tile(match):
    block = match.group()
    name = re.search(r'name = "(.*?)"', block)[1]
    matrix = re.search(r'transform = \[(.*?)\]', block)[1].split()
    height = float(re.search(r'roomMin = -10 (\S+)', block)[1])
    cells = 72 if name.endswith("1") else 60
    step = .764/cells
    base = -.7 + round((height+.7)/step)*step
    matrix[-3] = f"{base-step*.6:.8f}"
    petals = 8 if name.endswith("1") else 5
    block = re.sub(r'resolution = \d+', f'resolution = {cells}', block)
    block = re.sub(r'bevelRadius = \S+', f'bevelRadius = {.12*step}', block)
    block = block.replace("studs = 1", "studs = 1\n    fillColumns = 1")
    return block + f'''

node
{{
name = "{name}_relief"
type = "vxGridGeometry"
active = "true"
    grid = "{name}"
    transform = [{' '.join(matrix)}]
    filePath = "garden/relief{petals}.ply"
}}'''


def object_node(name, x, z, shader, color):
    return f'''

node
{{
name = "{name}"
type = "vxGeometry"
active = "true"
    filePath = "garden/{name}.ply"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 {x} -0.7 {z} 1]
    smoothAngle = 48
    shader = "{shader}"
    color = {color}
}}
'''


if __name__ == "__main__":
    for count in (5, 8):
        flower(count)
    vessel("bud", [(0,0,0),(.12,0,0),(.14,.025,0),(.12,.05,0),
                   (.17,.11,.01),(.185,.19,.016),(.16,.26,.014),(.08,.34,.006),
                   (.052,.39,0),(.052,.47,0),(.072,.49,0),(.07,.5,0),
                   (.044,.5,0),(.04,.39,0),(0,.33,0)], 16)
    vessel("cup", [(0,0,0),(.115,0,0),(.125,.025,0),(.11,.04,0),
                   (.19,.085,.008),(.238,.155,.012),(.25,.21,.008),
                   (.25,.225,0),(.24,.23,0),(.227,.21,0),(.2,.15,0),
                   (.135,.095,0),(0,.075,0)], 24)
    original = (ROOT.parent / "garden_depth.vx").read_text()
    scene = re.sub(r'name = "tile\d+"[^}]+}', tile, original)
    scene += object_node("bud", 1.09, -3.14, "satin_copper", "200 92 44")
    scene += object_node("cup", -.92, -2.05, "veined_marble", "242 230 214")
    (ROOT.parent / "garden_relief.vx").write_text(scene)
