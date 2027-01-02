"""Weathered timber roof for Sun Court. Geometry in metres, Y up.

Run with python3 -B tools/brutalist_timbers.py to rebuild the timber assets.
Call timbers() to get the remaining gallery filename and the two scene nodes.
"""
from math import atan2, cos, exp, hypot, pi, sin, tau
from random import Random

from brutalist_formwork import Mesh, OUT, node

# Atlas left: long grain wrapping around the beam. Right: sawn end grain.
LONG, SIZE = 1152, 256
WIDTH = LONG + SIZE


def roof_bays():
    """Keep the existing quads, including UVs, on every non-beam box."""
    header, body = (OUT / 'gallery.ply').read_text().split('end_header\n')
    lines = body.splitlines()
    count = int(header.split('element vertex ')[1].splitlines()[0])
    assert count % 24 == 0 and len(lines) == count + count//2
    vertices, faces, bays = [], [], []
    for first in range(0, count, 24):
        block = lines[first:first+24]
        xyz = list(zip(*(map(float, p.split()[:3]) for p in block)))
        x, y, z = ((min(a), max(a)) for a in xyz)
        if x == (-8.1, 7.6) and y == (9.42, 10.72):
            bays.append((*x, *y, *z))
            continue
        shift = first - len(vertices)
        vertices.extend(block)
        start = count + first//2
        for f in lines[start:start+12]:
            corners = [int(v) for v in f.split()[1:]]
            assert len(corners) == 3 and all(first <= v < first+24 for v in corners)
            faces.append('3 ' + ' '.join(str(v-shift) for v in corners))
    if len(bays) != 5:
        raise ValueError('Check the transverse roof dimensions in gallery.ply')
    header = header.replace(f'element vertex {count}', f'element vertex {len(vertices)}')
    header = header.replace(f'element face {count//2}', f'element face {len(faces)}')
    (OUT / 'timber-shell.ply').write_text(header + 'end_header\n' +
                                         '\n'.join(vertices+faces) + '\n')
    return bays


def timber_maps():
    """Long checks, knots and weathering affect both pigment and roughness."""
    rng = Random(8405)
    rgb, rough = bytearray(), bytearray()
    # Periodic courses avoid a discontinuity along the back of the timber.
    latewood = [rng.uniform(-12, 11) for _ in range(SIZE)]
    checks = [(rng.randrange(60, LONG-60), rng.random()*SIZE, rng.uniform(32, 185))
              for _ in range(42)]
    knots = [(rng.randrange(20, LONG-20), rng.random()*SIZE, rng.uniform(3, 9))
             for _ in range(17)]
    for i in range(SIZE):
        near = [(x, (i-y+128) % SIZE-128, r) for x, y, r in knots
                if abs((i-y+128) % SIZE-128) < r*3]
        splits = [(x, (i-y+128) % SIZE-128, r) for x, y, r in checks
                  if abs((i-y+128) % SIZE-128) < 10]
        for j in range(WIDTH):
            grain = rng.uniform(-7, 7)
            if j < LONG:
                # Bend the earlywood bands around branch knots.
                a = i*tau/SIZE
                warp = 2.2*sin(.018*j + 3*a) + 1.6*cos(.047*j-a) + .6*sin(.145*j+6*a)
                fissure = knot = 0.
                for x, dy, r in splits:
                    d = abs(j-x)/r
                    if d < 1 and abs(dy+warp+.2*grain) < 1.8*(1-d):
                        fissure = max(fissure, 67*(1-d*d))
                for x, dy, r in near:
                    if abs(j-x) < 9*r:
                        d = hypot((j-x)*.48, dy)/r
                        warp += dy * 1.9 * exp(-.5*d*d)
                        knot += exp(-d*d)*(54 + 14*sin(23*d))
                g = i+warp
                wash = .5 + .26*sin(.013*j+4*a) + .22*sin(.007*j+9*a)
                band = 10*cos(.53*g) + 7*sin(.23*g) - 24*max(0, cos(1.77*g))**6
                band += latewood[int(g) % SIZE]
                wear = fissure + knot
            else:
                x, y = j-LONG-134, i-118
                r = hypot(x, y) + 1.9*sin(y*.1) + .8*cos(x*.22)
                angle = atan2(y, x)
                wear = 73 if r>39 and abs(sin(4*angle+.18*sin(.1*r))) < .047 else 0
                wash = .26
                band = 11*cos(.49*r) - 26*max(0, cos(1.35*r))**6 - 10
            tone = grain + band + 38*(wash-.5) - wear
            # vxR decodes the albedo PPM as sRGB and roughness as linear.
            for channel in (178-10*wash, 138+7*wash, 100+26*wash):
                rgb.append(round(max(16, min(248, channel+tone))))
            rough.extend([round(min(244, max(132, 179+28*wash+grain-.4*band+.35*wear)))]*3)
    header = f'P6\n{WIDTH} {SIZE}\n255\n'.encode('ascii')
    (OUT / 'timber-oak.ppm').write_bytes(header+rgb)
    (OUT / 'timber-oak-rough.ppm').write_bytes(header+rough)


def member(mesh, rng, x0, x1, y0, y1, z0, z1, sag):
    """A slightly bowed, square-hewn pile with worn arrises and sawn ends."""
    width, height = z1-z0, y1-y0
    length = x1-x0
    u0, v0 = rng.uniform(12, LONG-12-52*length), rng.random()
    bevel = rng.uniform(.043, .077)
    previous = None
    for step in range(13):
        t = step/12
        x = x0 + length*t
        ring = []
        for dy, dz in [(1, 1), (0, 1), (0, 0), (1, 0)]:
            # Traverse counterclockwise in Y/Z, starting at the upper back.
            r = bevel*rng.uniform(.70, 1.25)
            y = y0 + height*dy - sag*sin(pi*t)
            z = z0 + width*dz + rng.uniform(-.009, .009)
            a, b = (1-2*dy)*r, (1-2*dz)*r
            lo, hi = (y+a, z), (y, z+b)
            if dy == dz:
                lo, hi = hi, lo
            ring.extend([lo, (y+.24*a, z+.24*b), hi])
        if step in (0, 12):
            cap = [(x, y, z, (LONG+SIZE*(.05+.90*(z-z0)/width))/WIDTH,
                    .11+.83*(y-y0)/height) for y,z in ring]
            # Fan about the centre, so even worn corners stay triangulated.
            centre = (x, (y0+y1)/2, (z0+z1)/2, (LONG+SIZE/2)/WIDTH, .525)
            for a, b in zip(cap, cap[1:]+cap[:1]):
                if step:
                    mesh.face(centre, a, b)
                else:
                    mesh.face(centre, b, a)
        arc = [0.]
        for (y,z), (p,q) in zip(ring, ring[1:]+ring[:1]):
            arc.append(arc[-1] + hypot(y-p, z-q))
        current = [(x, y, z, (u0+52*(x-x0))/WIDTH, v0+d/arc[-1])
                   for (y,z), d in zip(ring+ring[:1], arc)]
        if previous:
            for i in range(len(ring)):
                mesh.face(previous[i], previous[i+1], current[i+1], current[i])
        previous = current


def timbers():
    bays = roof_bays()
    timber_maps()
    rng = Random(1903)
    mesh = Mesh()
    for x0, x1, y0, y1, z0, z1 in bays:
        count = round((z1-z0)/.69)
        pitch = (z1-z0)/count
        for n in range(count):
            mid = (y0+y1)/2 + rng.uniform(-.06, .06)
            # Both courses share the same bow, bearing along their full span.
            sag = rng.uniform(.016, .057)
            for low, high in ((y0, mid), (mid-.001, y1)):
                member(mesh, rng, x0, x1, low, high,
                       z0+n*pitch+.013, z0+(n+1)*pitch-.013, sag)
    mesh.save('timber-piles.ply')
    shader = node('weathered_oak', 'Shader', brdf='ggx', ior=1.48,
                  multipleScattering=1, diffuseSigma=.38, roughness=.75,
                  albedoMap='timber-oak.ppm', roughnessMap='timber-oak-rough.ppm',
                  textureFilter='anisotropic', albedoScale=.64, albedoVariation=.21,
                  albedoSeed=102, bumpScale=.046, bumpStrength=.068, bumpSeed=704)
    wood = node('timber_roof', 'Geometry', filePath='timber-piles.ply',
                shader='weathered_oak', color=(245, 242, 236))
    return 'timber-shell.ply', shader+wood


if __name__ == '__main__':
    print(timbers()[1])
