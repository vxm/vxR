"""Grow foreground Mandelbrot terraces and weather the Garden Harvest wall."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parent.parent

# grid, X, Z, height above the plinth, rotation, pitch count.
RIDGES = [
    ('tile200', 3.318, -1.996, .53, 25, 132),
    ('tile201', 3.318, -2.760, .37, -46, 103),
    ('tile211', 2.554, -2.760, .22, 109, 95),
    ('tile221', 1.790, -2.760, .47, -113, 141),
    ('tile021', -1.790, -2.760, .32, -28, 116),
    ('tile011', -2.554, -2.760, .44, 49, 136),
]


def ridge(name, x, z, height, roll, resolution):
    base = -.606
    paint = '8 23 33' if name in ('tile211', 'tile200', 'tile011') else '5 42 58'
    block = f'''node
{{
name = "{name}"
type = "vxGrid"
active = "true"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 {x} -0.318 {z} 1]
    size = 0.764
    resolution = {resolution}
    fill = "cave"
    roomMin = -10 {base} -10
    roomMax = 10 15 10
    mouthRadius = 0
    skylightRadius = 0
    color = {paint}
    shader = "paint"
    bevelRadius = {0.11*.764/resolution}
    studs = 1
    grounded = 1
}}'''

    def section(index, axis, center, width, depth, angle, trap, relief, bands, cut=False):
        return f'''

node
{{
name = "{name}_section{index}"
type = "vxFractal"
active = "true"
    grid = "{name}"
    axis = "{axis}"
    center = {' '.join(f'{v:.7f}' for v in center)}
    width = {width}
    depth = {depth}
    roll = {angle}
    iterations = 82
    bands = {bands}
    orbitRelief = {relief}
    trapRadius = {trap}
    noiseRelief = {0 if cut else .72}
    terraces = 28
    growth = {1 if axis == 'y' else -1}
    operation = "{'subtract' if cut else 'add'}"
    layerPalette = "23 23 9 9 9 9 12 12 12 15 15"
}}'''

    # The smaller fans meet the main ridge at different heights.
    sign = 1 if roll > 0 else -1
    for i, (dx,dz,w,ratio,turn,trap) in enumerate([
            (0,.045,.94,1,roll,.92),
            (.186*sign,-.117,.54,.55,roll+80,.55),
            (-.179*sign,-.167,.398,.72,roll-113,1.22),
            (.025,-.226,.37,.37,roll+147,.82)]):
        depth = ratio*height+.016
        block += section(i, 'y', (x+dx,base-.016+depth/2,z+dz), w,
                         depth, turn, trap, .72, 3)
    # A shadow pocket at the front and a smaller side cut through the peak.
    block += section(4, 'z', (x+.02*sign,base+.36*height,z-.14),
                     .53*height, .59, roll*.3, .08, .26, 5, True)
    block += section(5, 'x', (x-.06*sign,base+.64*height,z+.033),
                     .39*height, .65, roll-22, .24, .33, 4, True)
    return block


def generate():
    scene = (ROOT/'garden_fog_bank.vx').read_text()
    for spec in RIDGES:
        tile = spec[0]
        pattern = rf'node\s*\{{\s*name = "{tile}"[^}}]+}}\s*node\s*\{{\s*name = "{tile}_relief"[^}}]+}}'
        scene, count = re.subn(pattern, ridge(*spec), scene)
        assert count == 1
    scene = scene.replace('color = 12 24 32\n    shader = "limewash"',
                          'color = 13 32 49\n    shader = "limewash"')
    start = scene.index('    roughness =', scene.index('name = "limewash"'))
    end = scene.index('}', start)
    scene = scene[:start]+'''    roughness = 0.79
    roughnessVariation = 0.085
    roughnessScale = 0.13
    albedoVariation = 0.36
    albedoScale = 0.177
    albedoOctaves = 5
    albedoColor = 29 46 54
    albedoSeed = 73
    bumpStrength = 0.061
    bumpScale = 0.021
    bumpOctaves = 4
'''+scene[end:]
    (ROOT/'garden_fog_tide.vx').write_text(scene)


if __name__ == '__main__':
    generate()
