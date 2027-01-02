"""Remnants of white mineral paint across the Sun Court bays, in metres."""
from math import cos, hypot, pi, sin, tau
from random import Random

from brutalist_formwork import Mesh, node


def on_facing(points):
    """Keep the complete facet on one panel, clear of chamfers and tie sockets."""
    z, y = zip(*points)
    u0, u1 = min(z)+3.54, max(z)+3.54
    bay = int(u0//4.8)
    if not 0 <= bay < 7:
        return False
    u0, u1 = u0-4.8*bay, u1-4.8*bay
    v0, v1 = min(y), max(y)
    width, height = 2.17, 1.2
    if not (0 <= u0 < u1 <= 2*width and 0 <= v0 < v1 <= 12):
        return False
    a, b = (u0//width)*width, (v0//height)*height
    if u0-a < .017 or u1-a > width-.017 or v0-b < .017 or v1-b > height-.017:
        return False
    for i in range(3):
        u = a+(i+.5)*width/3
        for j in range(2):
            v = b+(j+.5)*height/2
            if hypot(max(u0-u, u-u1, 0), max(v0-v, v-v1, 0)) < .034:
                return False
    return True


def chalk():
    rng = Random(7339)
    paint = Mesh()

    def facet(layer, *points):
        # Leave air between the old paint and the foreground head.
        points = [(z, y+.86) for z, y in points]
        if on_facing(points):
            # Separate overlapping swipes by a few micrometres to avoid
            # coincident faces. The deposit stands less than 0.5 mm proud.
            x = 7.555 - .00023 - layer*.000005
            paint.face(*[(x, y, z) for z, y in points])

    def swipe(layer, diameter, a, b, c, d):
        # Follow a cubic gesture in the wall's (Z,Y) plane. Independently
        # erode the two outer bristle tracks to leave a broken, dry edge.
        def point(t):
            s = 1-t
            return tuple(s**3*p + 3*s*s*t*q + 3*s*t*t*r + t**3*w
                         for p, q, r, w in zip(a, b, c, d))

        steps = int(sum(hypot(p[0]-q[0], p[1]-q[1])
                        for p, q in ((a, b), (b, c), (c, d)))/.018)
        previous = None
        for k in range(steps+1):
            t = k/steps
            z, y = point(t)
            p, q = point(t-.001), point(t+.001)
            dz, dy = q[0]-p[0], q[1]-p[1]
            radius = diameter*(.09+.41*sin(pi*t)**.47)*(1+.15*sin(25*t+layer))
            offsets = (-rng.uniform(.72, 1.18), -.53, .45, rng.uniform(.69, 1.14))
            cross = [(z-w*dy*radius/hypot(dz, dy), y+w*dz*radius/hypot(dz, dy))
                     for w in offsets]
            if previous:
                for band, erosion in enumerate((.30, .045, .38)):
                    if rng.random() > erosion:
                        facet(layer, previous[band], cross[band],
                              cross[band+1], previous[band+1])
            if rng.random() < .105:
                # Fine paint spatter and occasional gravity trails.
                z += rng.uniform(-.14, .14)
                y += rng.uniform(-.11, .11)
                r = rng.uniform(.003, .012)
                facet(layer+7, *[(z+r*cos(i*tau/6), y+r*sin(i*tau/6)) for i in range(6)])
            previous = cross

    # Loose, overlapping sweeps with neither lettering nor an emblem.
    swipe(0, .097, (-2.27, 2.46), (-1.52, 3.83), (.65, 3.95), (.48, 3.13))
    swipe(1, .069, (.49, 3.17), (.28, 2.48), (-2.15, 2.37), (-1.85, 1.83))
    swipe(2, .052, (-1.78, 2.97), (-.4, 3.99), (.47, 3.19), (-.71, 2.16))
    swipe(3, .088, (-1.73, 2.14), (-1.3, 2.97), (-.44, 2.85), (.64, 2.53))
    swipe(4, .024, (-1.51, 2.07), (-.67, 2.64), (.19, 2.73), (.54, 2.39))
    swipe(5, .081, (-.18, 1.69), (-.39, 2.25), (-1.92, 2.48), (-1.5, 3.82))
    swipe(6, .037, (-.88, 2.07), (-2.02, 2.26), (-2.21, 3.5), (-.08, 3.86))
    for i, (z, y, length) in enumerate([(-1.78, 3, .14), (-.92, 2.74, .16),
                                        (-.88, 2.73, .08), (.46, 3.25, .25)]):
        r = rng.uniform(.003, .007)
        facet(i+15, (z-r, y-length), (z+r, y-length), (z+r, y), (z-r, y))

    # A brush dragged almost dry along the next bay. Interrupt the long
    # marks at the panel joints, just as on the nearer wall.
    swipe(20, .137, (1.39, 3.49), (2.88, 2.96), (3.2, 4.88), (5.07, 4.08))
    swipe(21, .074, (1.94, 3.64), (2.29, 3.83), (4.45, 4.52), (4.74, 3.73))
    swipe(22, .032, (2.48, 3.17), (4.39, 4.7), (4.18, 4.22), (5.28, 3.92))
    swipe(23, .103, (2.59, 4.36), (3.76, 3.34), (4.29, 3.85), (4.6, 2.22))
    swipe(24, .041, (3.38, 3.87), (4.45, 3.65), (3.91, 2.42), (5.33, 1.99))
    # Lighter trailing fragments, displaced vertically and spaced unevenly.
    swipe(25, .089, (.8, 1.86), (1.28, 2.1), (1.62, .92), (3.19, 1.55))
    swipe(26, .046, (1.31, 1.23), (1.88, .98), (2.86, 1.8), (3.55, 1.5))
    swipe(27, .12, (6.07, 3.61), (7.41, 1.22), (6.74, 4.11), (8.81, 4.86))
    swipe(28, .052, (6.67, 2.32), (8.38, 1.57), (7.31, 4.06), (9.77, 4.58))
    swipe(29, .082, (6.93, 3.14), (8.15, 2.81), (7.51, 2.1), (9.19, 3.06))
    swipe(30, .029, (6.35, 2.26), (6.79, 2.02), (8.2, 4.97), (7.94, 3.62))
    swipe(31, .141, (10.88, 4.25), (12.96, 2.8), (11.44, 4.55), (14.6, 3.18))
    for i in range(8):
        z, y = rng.uniform(6.18, 7.35), rng.uniform(2.3, 3.52)
        swipe(32+i, rng.uniform(.04, .12), (z, y), (z+.06, y+.15),
              (z+.54, y+.17), (z+rng.uniform(.7, 1.7), y+rng.uniform(.1, .95)))
    swipe(40, .065, (-2.94, 4.47), (-2.54, 4.12), (-2.48, 4.82), (-1.27, 4.38))
    swipe(41, .033, (-2.5, 4.61), (-1.46, 4.54), (-1.76, 4.05), (-.75, 4.19))

    paint.save('chalk-paint.ply')
    return (node('limewash', 'Shader', brdf='ggx', roughness=.84, ior=1.49,
                 multipleScattering=1, diffuseSigma=.46, roughnessVariation=.1,
                 roughnessScale=.046, albedoVariation=.72, albedoScale=.074,
                 albedoColor=(54, 54, 48), albedoOctaves=5, albedoSeed=74,
                 bumpStrength=.086, bumpScale=.028, bumpSeed=74)
            + node('wall_gesture', 'Geometry', filePath='chalk-paint.ply',
                   shader='limewash', color=(182, 179, 161)))


if __name__ == '__main__':
    print(chalk(), end='')
