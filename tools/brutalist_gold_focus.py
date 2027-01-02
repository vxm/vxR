"""Gold in Sand. An exterior block casts onto the court through the roof slots."""
from math import cos, exp, radians, sin
import re
import struct

from brutalist_formwork import Mesh, OUT, node


def place(scale, yaw, roll, pitch, pivot, centre):
    """Uniform scale and rigid rotations about an object-space mounting point."""
    def rotate(x, y, z):
        for a, plane in rotations:
            c, s = cos(a), sin(a)
            if plane == 'x':
                y, z = c*y - s*z, s*y + c*z
            elif plane == 'y':
                x, z = c*x + s*z, c*z - s*x
            else:
                x, y = c*x - s*y, s*x + c*y
        return x*scale, y*scale, z*scale
    rotations = [(radians(pitch), 'x'), (radians(yaw), 'y'), (radians(roll), 'z')]
    origin = [a-b for a, b in zip(centre, rotate(0, pivot, 0))]
    m = [*rotate(1, 0, 0), 0, *rotate(0, 1, 0), 0, *rotate(0, 0, 1), 0, *origin, 1]
    return '[' + ' '.join(format(v, '.16g') for v in m) + ']'


def drift():
    """A low windward mound supports the scan. Preserve the existing ripples."""
    with (OUT / 'drifts.vxh').open('rb') as f:
        header = f.readline()
        assert header == b'VXH1 481 801\n'
        bed = bytearray(f.read())
    for j in range(161):
        z = j/16 - 10
        for i in range(120, 361):
            x = i/16 - 15
            # Fade to the unchanged bed outside a tilted elliptical footprint.
            r2 = ((x+.35-.28*(z+7.48))/2.06)**2 + ((z+7.48)/1.89)**2
            if r2 < 9:
                pos = 8*(481*j+i)
                y, = struct.unpack_from('<d', bed, pos)
                y += .78 * exp(-.92*r2) * (1-r2/9)**2
                struct.pack_into('<d', bed, pos, y)
    (OUT / 'gold-bank.vxh').write_bytes(header + bed)


def exterior():
    """Stepped concrete tower. The front parapet is about 32 m from the court."""
    mesh = Mesh()
    # S runs outward towards the sun. U runs along the facade.
    def toward_sun(u, y, s):
        return (.55*u - .8351646544245033*s, y, -.8351646544245033*u - .55*s)

    def box(u0, u1, y0, y1, front, back, point=toward_sun):
        a, b, c, d = [point(u, y0, s) for u, s in
                      [(u0, front), (u1, front), (u1, back), (u0, back)]]
        e, f, g, h = [point(u, y1, s) for u, s in
                      [(u0, front), (u1, front), (u1, back), (u0, back)]]
        for face in [(a, b, c, d), (e, h, g, f), (a, e, f, b),
                     (c, g, h, d), (a, d, h, e), (b, f, g, c)]:
            mesh.face(*reversed(face))

    box(-9, -2.27, -2, 39.1, 32, 41)
    box(-2.26, 2, -2, 30.77, 32, 42)
    box(2.01, 9, -2, 31.46, 32, 42)
    for level in range(1, 9):
        h = level*3.4
        box(-8.9, 8.9, h, h+.23, 31.20, 32.03)
    # A second wing behind the court is visible through the upper light well.
    def rear(u, y, s):
        return -u, y, s
    box(-3.6, 5, 0, 18, 49, 58, rear)
    box(1.2, 4, 18, 19.2, 51, 55, rear)
    for floor in range(1, 6):
        y = floor*3.6
        box(-3.82, 5.22, y-.31, y, 47.95, 49.02, rear)
    for x in range(-5, 4, 2):
        box(-x-.22, -x, 0, 18, 48.23, 49.04, rear)
    mesh.save('court-tower.ply')
    return (node('tower_concrete', 'Shader', brdf='ggx', roughness=.79, diffuseSigma=.35,
                 albedoVariation=.27, albedoScale=1.2, albedoOctaves=6, albedoSeed=56)
            + node('outer_tower', 'Geometry', filePath='court-tower.ply',
                   shader='tower_concrete', color=(96, 91, 83)))


def edit(scene, name, **fields):
    start = scene.index(f'name = "{name}"\n')
    end = scene.index('\n}', start)
    block = scene[start:end]
    for key, value in fields.items():
        block, count = re.subn(rf'(?m)^(    {key} = ).*$', lambda m: m[1]+str(value), block)
        if count != 1:
            raise ValueError(f'Check {name}.{key}')
    return scene[:start]+block+scene[end:]


def build():
    scene = (OUT / 'relics.vx').read_text()
    scene = edit(scene, 'persp', lensFile='"../../data/lenses/court-178i.lens"',
                 sensorWidthMM=204, stopDiameterMM=24, stopZMM=22.16, sensorGain=98.6)
    drift()
    scene = edit(scene, 'sand', filePath='"gold-bank.vxh"')
    scene = edit(scene, 'juno', transform=place(1.78, 241, 28, -4, .5, (-.16, 1.63, -7.365)))
    scene = edit(scene, 'venus', transform=place(2.08, 177, -10, 4, 1.9836685, (-1.6, 1.23, 2.5)))
    scene = edit(scene, 'dancing_dogs', transform=place(1.2, 188, -23, 7, .5, (-4.4, .89, -1.981)))
    return scene


def main():
    # Saved-camera axial hits from Studio at the centres of (379,111)
    # and (113,250) in the 640 x 360 scouting gate. See test_physicalcontrols.
    base = edit(build(), 'persp', focusDistance='13.965566921245248')
    tower = exterior()
    sky = {
        'venus': ('kloofendal_48d_partly_cloudy_puresky_8k.exr', 181),
        'pretoria': ('pretoria_gardens_4k.exr', 182.7436),
        'sunflowers': ('sunflowers_puresky_8k.exr', 182.8933),
    }
    for name, (filename, yaw) in sky.items():
        s = edit(base, 'sky', imagePath=f'"../../../../HDRI/{filename}"')
        s = edit(s, 'sunlight', yaw=yaw)
        (OUT / f'gold-{name}.vx').write_text(s + tower)
        if name == 'venus':
            (OUT / 'gold-open.vx').write_text(s)
            (OUT / 'gold-juno.vx').write_text(edit(s+tower, 'persp', focusDistance='5.7911783512948025'))


if __name__ == '__main__':
    main()
