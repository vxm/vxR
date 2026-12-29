"""Rebuild the weathered Gusts still without touching the original Sun Court views."""
import numpy as np

import brutalist as base


def field(rng, shape):
    """Smooth periodic value noise, sampled at texel centres."""
    h, w = shape

    def sample(nx, ny):
        a = rng.standard_normal((ny, nx))
        x = (np.arange(w)+.5) * nx/w
        y = (np.arange(h)+.5) * ny/h
        i, j = x.astype(int), y.astype(int)
        u, v = x-i, y-j
        u, v = u*u*(3-2*u), v*v*(3-2*v)
        row = (1-u)*a[:, i] + u*a[:, (i+1) % nx]
        return (1-v[:, None])*row[j, :] + v[:, None]*row[(j+1) % ny, :]

    return sample


def sand():
    # Sample the original banks and crossing wave trains at twice the density.
    x, z = np.meshgrid(np.linspace(-15, 15, 961), np.linspace(-10, 40, 1601))
    heights = base.dunes(x, z, gusts=True)
    noise = field(np.random.default_rng(817), x.shape)
    drift = .85*noise(15, 30) + .27*noise(51, 93)
    phase = 31*x + 14*z + 3.6*drift + .45*noise(122, 156)
    # Wind scours some areas smooth, with finer ridges in the sheltered patches.
    strength = np.clip(.6 + .38*noise(23, 40) + .17*noise(62, 90), 0, 1)
    secondary = np.sin(phase) + .15*np.sin(2*phase-.8)
    heights += .0058*strength*secondary + .0021*noise(175, 275) + .0009*noise(390, 648)
    base.write_ground(base.OUT / 'wind.vxh', heights, 1/32)


def concrete_maps(directory=None, plugs=True):
    # Same 9.6 x 4.8 m formwork module as the original. Recesses, washed
    # streaks and exposed aggregate share one mask for pigment and roughness.
    rng = np.random.default_rng(803)
    w, h = 1536, 768
    x, y = np.meshgrid((np.arange(w)+.5)*9.6/w, (np.arange(h)+.5)*4.8/h)
    noise = field(rng, x.shape)
    grit = rng.standard_normal(x.shape)
    coarse = noise(18, 10)
    patches = noise(53, 34) + .5*noise(170, 92)
    wash = np.maximum(0, noise(78, 4) + .7*noise(266, 9))
    dx = abs((x+1.2) % 2.4 - 1.2)
    dy = abs((y+.6) % 1.2 - .6)
    joint = np.minimum(dx, dy)
    rim = np.exp(-(joint/.085)**2)
    pits = np.clip(.70*patches + .41*coarse + .39*grit + .85*rim - 1.03, 0, 1)
    run = np.exp(-(y % 1.2)/.42)*wash
    plug = np.hypot(x % .8-.4, y % .6-.3)
    tone = (208 + 6*coarse + 7*patches + 9*grit + 5*noise(280, 10)
            + rng.normal(0, 6, (4,4))[(y/1.2).astype(int), (x/2.4).astype(int)]
            - 10*wash - 16*run - 42*pits - 96*(rng.random(x.shape) < .024+.09*pits)
            - 67*np.exp(-(joint/.010)**2) - 10*rim)
    if plugs:
        tone = tone - 99*(plug < .027) - 23*(plug < .018)
    rough = np.clip(.735 + .15*pits + .054*rim + .03*grit - .036*run, .48, .97)
    for name, values in [('scoured', tone), ('scoured-rough', 255*rough)]:
        with ((directory or base.OUT) / (name+'.ppm')).open('wb') as out:
            out.write(f'P6\n{w} {h}\n255\n'.encode('ascii'))
            out.write(np.repeat(np.clip(values, 12, 252).astype(np.uint8), 3).tobytes())


class Worn(base.Concrete):
    """Cut material away from the exposed arrises of the stair and vertical fins."""

    def __init__(self):
        super().__init__()
        self.rng = np.random.default_rng(2047)

    def chips(self, length):
        positions = np.linspace(0, length, int(length/.047)+1)
        loss = np.zeros_like(positions)
        for centre in self.rng.uniform(0, length, int(1.45*length)):
            width = self.rng.uniform(.035, .16)
            loss += self.rng.uniform(.015, .061)*np.maximum(0, 1-abs(positions-centre)/width)
        return positions, np.minimum(.074, loss*self.rng.uniform(.55, 1.12, len(positions)))

    def tread(self, x0, x1, top, near, far):
        # Keep each tread's contact with its neighbours flat. Vary the depth
        # and angle of the nose independently between the two end caps.
        positions, loss = self.chips(x1-x0)
        previous = None
        for x, chip in zip(x0+positions, loss):
            ring = [(x, -1, near), (x, top-.016-chip, near),
                    (x, top, near+.016+chip*self.rng.uniform(.48, 1.21)),
                    (x, top, far), (x, -1, far)]
            if previous is None:
                self.face(ring[::-1], (2,1))
            else:
                for i in range(5):
                    j = (i+1) % 5
                    self.face([previous[i], previous[j], ring[j], ring[i]],
                              (0, 2 if i in (1,2,4) else 1))
            previous = ring
        self.face(previous, (2,1))

    def box(self, x0, x1, y0, y1, z0, z1):
        if y1-y0 < 8 or min(x1-x0, z1-z0) > 1 or z0 > 17:
            return super().box(x0, x1, y0, y1, z0, z1)
        positions, a = self.chips(y1-y0)
        _, b = self.chips(y1-y0)
        previous = None
        for y, c, d in zip(y0+positions, .012+a, .012+b):
            # Both corners facing the centre of the hall are exposed.
            ring = [(x0+c,y,z0), (x1-d,y,z0), (x1,y,z0+d),
                    (x1,y,z1), (x0,y,z1), (x0,y,z0+c)]
            if previous is None:
                self.face(ring, (0,2))
            else:
                for i in range(6):
                    j = (i+1) % 6
                    self.face([previous[i], ring[i], ring[j], previous[j]],
                              (0 if i in (0,3) else 2, 1))
            previous = ring
        self.face(previous[::-1], (0,2))

    def write(self, name, color):
        if name == "gallery":
            return ""
        return super().write("worn-"+name, color)


def main():
    sand()
    concrete_maps()
    base.hall(Worn)
    scene = (base.OUT / 'gusts.vx').read_text()
    edits = {
        'gusts.vxh': 'wind.vxh', 'stair.ply': 'worn-stair.ply', 'piers.ply': 'worn-piers.ply',
        'albedoMap = "cast.ppm"': 'albedoMap = "scoured.ppm"\n    roughnessMap = "scoured-rough.ppm"',
        'bumpStrength = 0.045': 'bumpStrength = 0.089',
        'bumpScale = 0.042': 'bumpScale = 0.029',
        'sandGrainSize = 0.0021': 'sandGrainSize = 0.0015\n    bumpStrength = 0.056\n    bumpScale = 0.023\n    bumpSeed = 473',
        'sandRelief = 0.34': 'sandRelief = 0.385',
        'resolution = 640 360': 'resolution = 3840 2160',
        'pixelSamples = 64': 'pixelSamples = 256',
    }
    for old, new in edits.items():
        if scene.count(old) != 1:
            raise ValueError(f'Check Gusts setting {old}')
        scene = scene.replace(old, new)
    (base.OUT / 'weathered.vx').write_text(scene)
    copper = 'conductor = "copper"'
    if scene.count(copper) != 1:
        raise ValueError('Expected one copper material on Venus')
    for name, amount in [('age-54', .54), ('aged', .625), ('age-77', .77)]:
        finish = scene.replace(copper, f'{copper}\n    copperPatina = {amount}')
        (base.OUT / f'{name}.vx').write_text(finish)
        if name == 'aged':
            measured = finish.replace(f'copperPatina = {amount}',
                                      f'copperPatina = {amount}\n    patinaSpectrum = "usgs"')
            (base.OUT / 'measured.vx').write_text(measured)


if __name__ == "__main__":
    main()
