"""Build the timber variation of Gold in Sand from the matched camera pair."""
from array import array
from functools import lru_cache
from math import floor, sin
import sys

from brutalist_gold_focus import OUT, edit


@lru_cache(maxsize=32768)
def lattice(i, j, seed):
    # A stable signed value per cell, independent of Python's hash seed.
    n = (i*393241 + j*608471 + seed*104729) & 0xffffffff
    n = ((n ^ (n >> 16))*0x7feb352d) & 0xffffffff
    n = ((n ^ (n >> 15))*0x846ca68b) & 0xffffffff
    return ((n ^ (n >> 16)) / 2147483648.) - 1.


def smooth(t):
    t = min(1., max(t, 0.))
    return t*t*(3-2*t)


def noise(u, v, seed):
    x, y = floor(u), floor(v)
    a, b = smooth(u-x), smooth(v-y)
    return ((1-b)*((1-a)*lattice(x, y, seed) + a*lattice(x+1, y, seed)) +
            b*((1-a)*lattice(x, y+1, seed) + a*lattice(x+1, y+1, seed)))


def encode(channel):
    # vxR decodes pigment maps from sRGB before mip generation.
    return round(255*(1.055*channel**(1/2.4)-.055))


def deposits():
    """Generate a pigment map in terrain UVs. No camera, sun or shadow input."""
    with (OUT / 'gold-bank.vxh').open('rb') as f:
        if f.readline() != b'VXH1 481 801\n':
            raise ValueError('Expected the 30 x 50 m Gold in Sand bed')
        h = array('d')
        h.fromfile(f, 481*801)
    if sys.byteorder != 'little':
        h.byteswap()
    data = bytearray(b'P6\n480 800\n255\n')
    # One texel per 62.5 mm terrain cell. The quartz BRDF still resolves
    # individual 2.1 mm grain cells. V=0 is at the bottom of the PPM.
    for j in reversed(range(800)):
        z = (j+.5)/16 - 10
        for i in range(480):
            x = (i+.5)/16 - 15
            k = j*481+i
            dz = 8*(h[k+481]+h[k+482]-h[k]-h[k+1])
            dx = 8*(h[k+1]+h[k+482]-h[k]-h[k+481])
            # Irregular streaks of denser, darker minerals lie on sheltered
            # slopes, with paler patches and finer wind-aligned striations.
            bend = noise(x*.39, z*.44, 48)
            along, across = x-.38*z, z+.38*x+.62*bend+.13*sin(1.6*x+.3*z)
            sheet = noise(along*.33, across*1.27, 81)
            streak = noise(along*1.1, across*5.1, 17)
            heavy = smooth(.28+.78*sheet+.27*streak-.65*dz+.22*dx)
            pale = smooth(.36+.77*bend-.38*sheet)
            light = (.91, .78, .52)
            amber = (.75, .47, .225)
            iron = (.26, .173, .123)
            for a, b, c in zip(amber, light, iron):
                data.append(encode((a+(b-a)*pale)*(1-heavy)+c*heavy))
    (OUT / 'timber-deposits.ppm').write_bytes(data)


def sand(base):
    base = edit(base, 'sand', color='224 206 161')
    base = edit(base, 'quartz', albedoVariation=.23, albedoScale=.15,
                albedoColor='80 49 24', sandQuartzFraction=.18)
    tag = '    sandSeed = 319\n'
    if base.count(tag) != 1:
        raise ValueError('Check the Gold in Sand shader')
    return base.replace(tag, tag+'    albedoMap = "timber-deposits.ppm"\n    textureFilter = "anisotropic"\n')


def main():
    from brutalist_timbers import timbers
    from brutalist_chalk import chalk
    deposits()
    gallery, beams = timbers()
    paint = chalk()
    for shot in ('juno', 'venus', 'pretoria', 'sunflowers', 'open'):
        base = (OUT / f'gold-{shot}.vx').read_text()
        scene = edit(sand(base), 'gallery', filePath=f'"{gallery}"')
        (OUT / f'timber-{shot}.vx').write_text(scene + beams + paint)


if __name__ == '__main__':
    main()
