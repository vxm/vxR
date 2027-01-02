"""Build Sun Court Formwork and Gold in Sand in metres, Y up.

Run python3 tools/brutalist_formwork.py after the original Sun Court and
scoured concrete maps exist. Uses the original Sun Court camera and dome.
"""
from math import cos, hypot, radians, sin, tau

from instance_garden import ROOT, node

OUT = ROOT / 'scenes/brutalist'


class Mesh:
    def __init__(self):
        self.vertices = {}
        self.faces = []

    def face(self, *points):
        indices = [self.vertices.setdefault(point, len(self.vertices)) for point in points]
        for a, b in zip(indices[1:], indices[2:]):
            self.faces.append((indices[0], a, b))

    def bridge(self, a, b):
        for i in range(len(a)):
            self.face(a[i-1], a[i], b[i], b[i-1])

    def save(self, name):
        with (OUT / name).open('w') as out:
            out.write(f'ply\nformat ascii 1.0\nelement vertex {len(self.vertices)}\n')
            for field in 'xyzuv'[:len(next(iter(self.vertices)))]:
                out.write(f'property double {field}\n')
            out.write(f'element face {len(self.faces)}\nproperty list uchar uint vertex_indices\nend_header\n')
            for point in self.vertices:
                out.write(' '.join(f'{value:.8g}' for value in point) + '\n')
            for face in self.faces:
                out.write('3 %d %d %d\n' % face)


def panel(mesh, column, row, patch):
    """Recess the six tie cones into a 45 mm facing, backed by the old wall."""
    width, height = (4.8 - .46)/2, 1.2

    def point(x, y, z):
        # Match the plug centres of the existing four-by-four scoured maps.
        u = (2*(patch % 2) + column + z/width)/4
        v = (2*(patch // 2) + row + y/height)/4
        return x, row*height+y, column*width+z, u, v

    def perimeter(x, inset):
        return [point(x, y, z) for y, z in (
            (inset, inset), (inset, width-inset),
            (height-inset, width-inset), (height-inset, inset))]

    # Chamfers meet the inner wall at the base of each reveal.
    edge = .016
    mesh.bridge(perimeter(.001, .003), perimeter(-.045, edge))
    for iy in range(2):
        for iz in range(3):
            y, z = (iy+.5)*height/2, (iz+.5)*width/3
            corners, lip, base = [], [], []
            for u, v in [(-1,-1), (0,-1), (1,-1), (1,0), (1,1), (0,1), (-1,1), (-1,0)]:
                corners.append(point(-.045, min(height-edge, max(edge, y+v*height/4)),
                                     min(width-edge, max(edge, z+u*width/6))))
                length = hypot(u, v)
                lip.append(point(-.045, y+.032*v/length, z+.032*u/length))
                base.append(point(-.013, y+.021*v/length, z+.021*u/length))
            mesh.bridge(corners, lip)
            mesh.bridge(lip, base)
            mesh.face(*base)


def handrail():
    """A dark steel rail with foot plates, following both stair flights."""
    mesh = Mesh()

    def tube(a, b, radius):
        dy, dz = b[0]-a[0], b[1]-a[1]
        length = hypot(dy, dz)

        def ring(y, z):
            return [(6.18+radius*cos(t), y+dz*radius*sin(t)/length, z-dy*radius*sin(t)/length)
                    for t in (i*tau/12 for i in range(12))]

        start, end = ring(*a), ring(*b)
        mesh.bridge(start, end)
        mesh.face(*reversed(start))
        mesh.face(*end)

    ends = []
    z = 2.1
    for step in range(32):
        y = (step+1)*.17
        centre = z+.39/2
        if step % 16 % 3 == 0:
            tube((y, centre), (y+.021, centre), .069)
            tube((y+.016, centre), (y+.94, centre), .023)
        if step in (0, 15, 16, 31):
            ends.append((y+.94, centre))
        z += 1.7 if step == 15 else .39
    for a, b in zip(ends, ends[1:]):
        tube(a, b, .035)
        tube((a[0]-.39, a[1]), (b[0]-.39, b[1]), .017)
    mesh.save('court-rail.ply')


def antiquities():
    # Same measured conductor as Garden, with polished high spots and a
    # satin finish in the creases. Both meshes have unit height and Ymin=0.
    scene = node('worn_gold', 'Shader', brdf='ggx', conductor='gold', metallic=1,
                 multipleScattering=1, roughness=.345, roughnessVariation=.075,
                 roughnessScale=.042, roughnessSeed=47, bumpStrength=.017,
                 bumpScale=.007, bumpSeed=71, curvatureStrength=.78,
                 curvatureScale=.024, curvatureRoughness=.12, curvatureVariation=.58)
    # Intersect the actual sand surface. Keep Juno's chin and both dogs'
    # raised front paws visible above the drifts.
    for name, mesh, angle, scale, yaw, x, y, z in (
        ('juno', 'juno', 58, 2.55, 245, 6.53, -.12, .51),
        ('dancing_dogs', 'colima', 48, 1.2, 183, -4.4, .25, -1.981),
    ):
        c, s = scale*cos(radians(yaw)), scale*sin(radians(yaw))
        scene += node(name, 'Geometry', filePath=f'../garden/{mesh}.ply', smoothAngle=angle,
                      transform=f'{c:.14g} 0 {-s:.14g} 0 0 {scale} 0 0 {s:.14g} 0 {c:.14g} 0 {x} {y} {z} 1',
                      shader='worn_gold', color=(116, 89, 54))
    return scene


def aged_cast(pour):
    # vxR evaluates fractional Brownian noise in object space. Change the
    # seed between pours to avoid stamping identical stains on adjacent bays.
    return node(f'pour_{pour}', 'Shader', brdf='ggx', ior=1.47, roughness=.79,
                multipleScattering=1, diffuseSigma=.39,
                albedoMap='scoured.ppm', roughnessMap='scoured-rough.ppm',
                textureFilter='anisotropic', albedoVariation=.85,
                albedoColor=(12, 11, 8), albedoScale=.83, albedoOctaves=7,
                albedoSeed=1103+37*pour, roughnessVariation=.19,
                roughnessScale=.28, roughnessOctaves=5, roughnessSeed=500+pour,
                bumpStrength=.10, bumpScale=.033, bumpOctaves=4, bumpSeed=74+pour)


def main():
    scene = (OUT / 'court.vx').read_text()
    for old, new in {
        'albedoMap = "cast.ppm"': 'albedoMap = "scoured.ppm"\n    roughnessMap = "scoured-rough.ppm"',
        'bumpStrength = 0.045': 'bumpStrength = 0.075',
        'bumpScale = 0.042': 'bumpScale = 0.029',
    }.items():
        if scene.count(old) != 1:
            raise ValueError(f'Check Sun Court setting {old}')
        scene = scene.replace(old, new)

    # Use every quadrant of the paired pigment and roughness maps. Preserve
    # vertical runoff and the position of each tie, even in adjacent bays.
    patches = []
    for patch in range(4):
        facing = Mesh()
        for column in range(2):
            for row in range(2):
                panel(facing, column, row, patch)
        suffix = f'-{patch}' if patch else ''
        path = f'court-facing{suffix}.ply'
        facing.save(path)
        patches.append('cast_facing' + suffix)
        scene += node(patches[-1], 'Geometry', prototype=1, filePath=path,
                      shader='cement', color=(102, 102, 98))
    # Stairs keep the cement shader from the formwork control. Age the
    # gallery and piers explicitly, independently of their order in court.vx.
    weathered = scene
    for name in ('gallery', 'piers'):
        start = weathered.index(f'name = "{name}"\n')
        end = weathered.index('\n}', start)
        block = weathered[start:end]
        if block.count('shader = "cement"') != 1:
            raise ValueError(f'Check Sun Court shader on {name}')
        weathered = weathered[:start] + block.replace('shader = "cement"', 'shader = "pour_0"') + weathered[end:]
    weathered += ''.join(aged_cast(i) for i in range(8))
    for bay in range(7):
        z = -4 + 4.8*bay + .46
        for level in range(5):
            y = 2.4*level
            patch = (bay + 2*level + (bay//3)) % 4
            name = f'bay_{bay}_tier_{level}'
            pose = f'1 0 0 0 0 1 0 0 0 0 1 0 7.6 {y:g} {z:g} 1'
            scene += node(name, 'Instance', source=patches[patch], transform=pose)
            pour = 1+(bay+3*level) % 7
            weathered += node(name, 'Instance', source=patches[patch], transform=pose,
                              shader=f'pour_{pour}')
    handrail()
    rail = node('oxidised_steel', 'Shader', brdf='ggx', metallic=.56, roughness=.47,
                multipleScattering=1, roughnessVariation=.18, roughnessScale=.08,
                albedoVariation=.33, albedoColor=(28, 19, 15), albedoScale=.24, albedoSeed=52)
    rail += node('handrail', 'Geometry', filePath='court-rail.ply', shader='oxidised_steel',
                 smoothAngle=44, color=(67, 35, 21))
    (OUT / 'formwork.vx').write_text(scene + rail)
    (OUT / 'relics.vx').write_text(weathered + rail + antiquities())


if __name__ == '__main__':
    main()
