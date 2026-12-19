"""Generate Garden Harvest absorption and single-scattering studies. Run with python3 -B."""
from math import exp, fsum, hypot, isclose, sin
from pathlib import Path

HERE = Path(__file__).resolve().parent
LOW = (-4.2, -0.7, -0.3)
HIGH = (4.2, 4.1, 3.9)
SIZE = (42, 56, 16)
ABSORPTION = (.066, .047, .032)
CAMERA = (.55, 1.66, -10.45)
WALL = (1.8, 1.66, 4.5)


def density(x, y, z):
    # A low, gently folded bank and a second crest farther back. Sample
    # at cell centers so changes with depth break up the layer boundaries.
    low = .19 + .34*sin(1.6*x + .82*z) + .17*sin(2.4*z - .77*x)
    high = 1.53 + .32*sin(.96*x - 1.18*z)
    near = exp(-((y-low)/.57)**2) * (1 + .31*sin(2.2*x - 1.26*z))
    far = exp(-((y-high)/.72)**2) * (1 + .4*sin(1.07*x + 1.61*z))
    taper = min(1., max(0., (3.65-y)/1.58))
    return taper * (.25 + 1.58*near + .86*far)


def coordinate(axis, index):
    return LOW[axis] + (HIGH[axis]-LOW[axis]) * index/SIZE[axis]


def reference_column(cells):
    """Integral of density on the camera-to-plaster sightline through the box."""
    nx, ny, nz = SIZE
    x0, y, z0 = CAMERA
    x1, _, z1 = WALL
    row = int(ny*(y-LOW[1])/(HIGH[1]-LOW[1]))
    slope = (x1-x0)/(z1-z0)
    # Split each z slice at every x plane and sum exact segment lengths.
    segments = []
    for k in range(nz):
        for i in range(nx):
            start = max(coordinate(2, k), z0+(coordinate(0, i)-x0)/slope)
            end = min(coordinate(2, k+1), z0+(coordinate(0, i+1)-x0)/slope)
            if end > start:
                segments.append((end-start)*cells[(k*ny+row)*nx+i])
    return fsum(segments)*hypot(1, slope)


def grid():
    nx, ny, nz = SIZE
    samples = [density(coordinate(0, i+.5), coordinate(1, j+.5), coordinate(2, k+.5))
               for k in range(nz) for j in range(ny) for i in range(nx)]
    length = reference_column([1.] * len(samples))
    scale = length/reference_column(samples)
    cells = [v*scale for v in samples]
    if not isclose(reference_column(cells), length, rel_tol=1e-14):
        raise ValueError("The two absorption studies have different optical depths")
    return cells


def vector(values):
    return ' '.join(map(str, values))


def ground_bank(base):
    # Thin folds along the floor crossing a broader, slowly varying layer.
    lo, hi = (-4.2, -.7, -3.4), (4.2, 2.9, 3.9)
    nx, ny, nz = 64, 64, 40
    def center(i, n, axis):
        return lo[axis] + (hi[axis]-lo[axis])*(i+.5)/n
    def bank(x, y, z):
        front = max(0., min(1., (z+3.4)/1.6))
        crest = -.09+.26*sin(1.65*x+1.9*z)+.13*sin(2.4*x-1.5*z)
        ribbon = exp(-((y-crest)/.25)**2)
        floor = exp(-((y+.42)/.54)**2)
        veil = exp(-((y-.75-.36*sin(x+.72*z))/1.03)**2)
        return front*max(0., min(1., (2.9-y)/.7))*(
            .18*veil + .6*floor + ribbon*(1.05+.52*sin(1.46*x-1.64*z)))
    with (HERE/'fog_bank.txt').open('w', encoding='ascii') as out:
        for k in range(nz):
            for j in range(ny):
                row = (bank(center(i,nx,0),center(j,ny,1),center(k,nz,2)) for i in range(nx))
                out.write(vector(row)+'\n')
    (HERE.parent/'garden_fog_bank.vx').write_text(base + f'''
node
{{
name = "ground_mist"
type = "vxVolume"
active = "true"
    boundsMin = {vector(lo)}
    boundsMax = {vector(hi)}
    absorption = 0.003 0.003 0.003
    scattering = 0.158 0.158 0.158
    anisotropy = 0.40
    resolution = {nx} {ny} {nz}
    densityFile = "garden/fog_bank.txt"
}}
''')


def generate():
    base = (HERE.parent/'garden_harvest_rough.vx').read_text()
    ground_bank(base)
    volume = f'''
node
{{
name = "garden_mist"
type = "vxVolume"
active = "true"
    boundsMin = {vector(LOW)}
    boundsMax = {vector(HIGH)}
    absorption = {vector(ABSORPTION)}
    density = 1
'''
    (HERE.parent/'garden_fog_uniform.vx').write_text(base + volume + '}\n')
    cells = grid()
    nx = SIZE[0]
    with (HERE/'fog_density.txt').open('w', encoding='ascii') as out:
        for start in range(0, len(cells), nx):
            out.write(vector(cells[start:start+nx])+'\n')
    field = f'''    resolution = {vector(SIZE)}
    densityFile = "garden/fog_density.txt"
}}
'''
    (HERE.parent/'garden_fog_grid.vx').write_text(base + volume + field)
    mist = volume.replace(f'    absorption = {vector(ABSORPTION)}', '''    absorption = 0.002 0.002 0.002
    scattering = 0.090 0.090 0.090
    anisotropy = 0.55''')
    (HERE.parent/'garden_fog_mist.vx').write_text(base + mist + field)
    print(f"{len(cells)} cells, matched density integral {reference_column(cells):.12g}")
    print("Reference RGB transmittance", [exp(-c*reference_column(cells)) for c in ABSORPTION])


if __name__ == '__main__':
    generate()
