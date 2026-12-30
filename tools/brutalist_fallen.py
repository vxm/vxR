"""Place the Sun Court Venus on its side and settle loose sand on the scan."""
from math import cos, radians, sin
import re

import numpy as np

import brutalist as base
from brutalist_weather import field
from vertical_envelope import envelope


def pose(heading, pitch, roll, middle):
    """Rotate the original 2.08-scale scan about its waist in world metres."""
    a, p, r = map(radians, (heading, pitch, roll))
    direction = np.array([-cos(a), 0, -sin(a)])
    axis = direction*cos(p) + np.array([0, sin(p), 0])
    vertical = -direction*sin(p) + np.array([0, cos(p), 0])
    front = np.array([sin(a), 0, -cos(a)])*cos(r) + vertical*sin(r)
    m = np.eye(4)
    m[:3, :3] = np.array([np.cross(axis, front), axis, front])*2.08
    m[3, :3] = middle - 2*m[1, :3]
    return m


def mesh(m):
    with (base.OUT / "../garden/venus.ply").open() as f:
        for line in f:
            if line.startswith("element vertex "):
                nv = int(line.split()[2])
            if line.startswith("element face "):
                nf = int(line.split()[2])
            if line.strip() == "end_header":
                break
        vertices = np.loadtxt(f, max_rows=nv)
        faces = np.loadtxt(f, dtype=int, max_rows=nf)
    if not (faces[:, 0] == 3).all():
        raise ValueError("Expected the triangulated Venus scan")
    return vertices @ m[:3, :3] + m[3, :3], faces[:, 1:]


def blur(a, radius):
    """Separable box filter with constant extension at the edge."""
    for _ in range(2):
        s = np.cumsum(np.pad(a, ((0, 0), (radius+1, radius)), mode="edge"), axis=1)
        k = 2*radius+1
        a = ((s[:, k:] - s[:, :-k])/k).T
    return a


def settle(rock, supply, spacing):
    """Loose sediment drains off ledges. Solid shelter can retain a deeper pocket."""
    if not np.isfinite(spacing) or spacing <= 0 or not np.isfinite(rock).all() or not np.isfinite(supply).all():
        raise ValueError("Expected finite heights and a positive sample spacing")
    h = rock + np.maximum(supply, 0)
    step = spacing*np.tan(radians(31))
    # Limit loose surfaces against eight neighbours. Material that cannot
    # rest on the scan leaves this local patch. The rock itself never moves.
    while True:
        padded = np.pad(h, 1, mode='edge')
        old = h.copy()
        for i in range(3):
            for j in range(3):
                if i == j == 1:
                    continue
                neighbour = padded[i:i+h.shape[0], j:j+h.shape[1]]
                np.minimum(h, neighbour + (step if i == 1 or j == 1 else step*2**.5), out=h)
        np.maximum(h, rock, out=h)
        if np.array_equal(old, h):
            break
    return h


def settled_surface(vertices, faces, amount=1.0):
    # Vertical casts select exposed surfaces. Preserve air under overhangs
    # by emitting just the occupied patches instead of a second solid dune.
    spacing = .008
    x, z = [np.arange(col.min()-.08, col.max()+.08, spacing)
            for col in (vertices[:, 0], vertices[:, 2])]
    top = envelope(vertices, faces, x, z)
    solid = np.nan_to_num(top, nan=vertices[:, 1].min()-1)
    noise = field(np.random.default_rng(932), top.shape)
    # More supply in hollows than on exposed crests. Broad patterns break
    # the cover into intermittent streaks at the scale of the drapery.
    hollow = blur(blur(solid, 9), 8) - solid
    supply = (.031 + .043*noise(14, 7) + .014*noise(47, 23)
              + .004*noise(180, 84) + .95*np.clip(hollow, -.12, .085))
    supply = np.where(np.isfinite(top) & (top > .1), np.clip(amount*supply, 0, .16), 0)
    # Leave a dry rim at discontinuities. This excludes each steep cell
    # from the mesh and lets adjacent deposits taper into the metal.
    relief = np.lib.stride_tricks.sliding_window_view(solid, (2, 2))
    cliffs = np.ptp(relief, axis=(-2, -1)) >= 4*spacing
    for dz in (0, 1):
        for dx in (0, 1):
            corner = supply[dz:dz+cliffs.shape[0], dx:dx+cliffs.shape[1]]
            corner[cliffs] = 0
    return x, z, solid, settle(solid, supply, spacing)


def deposits(vertices, faces, directory, name, amount=1.0):
    x, z, solid, settled = settled_surface(vertices, faces, amount)
    # Cut the rim a few mm into the metal, avoiding a floating open border.
    h = np.maximum(solid-.003, settled-.004)
    return surface_mesh(x, z, solid, h, h > solid+.001, directory, name)


def surface_mesh(x, z, solid, h, used, directory, name):
    rr, cc = np.where(used[:-1, :-1] | used[1:, :-1] | used[:-1, 1:] | used[1:, 1:])
    a = rr*x.size+cc
    corners = np.stack([a, a+x.size, a+1, a+x.size+1], axis=1)
    ids, local = np.unique(corners, return_inverse=True)
    local = local.reshape(-1, 4)
    triangles = local[:, [[0, 1, 2], [2, 1, 3]]].reshape(-1, 3)
    points = np.column_stack((x[ids % x.size], h.ravel()[ids], z[ids // x.size]))
    print(f"{len(triangles)} deposit triangles, max thickness {np.max(h-solid):.4f} m")
    with (directory / (name+'.ply')).open('w') as f:
        f.write("ply\nformat ascii 1.0\n")
        f.write("comment Sand on Venus de Milo by Jonathan Beck, Scan the World, CC BY-SA 4.0\n")
        f.write("comment See ../garden/venus-credit.txt for source and license\n")
        f.write(f"element vertex {len(points)}\nproperty double x\nproperty double y\nproperty double z\n")
        f.write(f"element face {len(triangles)}\nproperty list uchar uint vertex_indices\nend_header\n")
        np.savetxt(f, points, fmt="%.9f")
        np.savetxt(f, triangles, fmt="3 %d %d %d")
    return base.node("deposits", "Geometry", filePath=name+'.ply', shader="quartz",
                     smoothAngle=52, color=(161, 98, 33))


def fallen(m):
    source = (base.OUT / 'roof.vx').read_text()
    matrix = 'transform = [' + ' '.join(map(str, m.ravel())) + ']'
    scene, count = re.subn(r'(name = "venus"[^}]*?)transform = \[.*?\]', r'\1'+matrix, source)
    if count != 1:
        raise ValueError("Expected one Venus placement")
    return scene


def bank(directory, name, foot_x, foot_z, rise, head_x, head_z, cradle):
    # Sample the exact existing bed. Merge the new wind shadow back into
    # the dunes below their surface to avoid any exposed patch boundaries.
    with (base.OUT / 'wind.vxh').open('rb') as f:
        if f.readline() != b'VXH1 961 1601\n':
            raise ValueError("Expected the Sun Court bed at 32 samples per metre")
        floor = np.fromfile(f, dtype='<f8').reshape(1601, 961)
    x, z = np.meshgrid(np.arange(-8*32, 10*32+1)/32, np.arange(-7*32, 7*32+1)/32)
    ground = floor[3*32:17*32+1, 7*32:25*32+1]
    noise = field(np.random.default_rng(357), ground.shape)
    foot = np.exp(-((x-foot_x-.29*(z-foot_z))/2.67)**2 - ((z-foot_z)/2.34)**2)
    head = np.exp(-((x-head_x+.36*(z-head_z))/1.15)**2 - ((z-head_z)/1.06)**2)
    extra = rise*foot + cradle*head
    ripples = .012*np.sin(19*z+7*x+1.3*noise(13, 11)) + .024*noise(27, 20)
    height = settle(ground-.026, extra + np.minimum(1, extra*4)*ripples, 1/32)
    base.write_ground(directory / (name+'.vxh'), height, 1/32)
    return base.node('drifts', 'HeightField', filePath=name+'.vxh', size=(18, 14),
                     transform='1 0 0 0 0 1 0 0 0 0 1 0 1 0 0 1',
                     shader='quartz', color=(161, 98, 33))


def camera(scene, eye, target, face):
    # Use the same spherical optics and exposure. Focus at the projected
    # distance of the cheek to the lens rather than the centre of the bed.
    axis = np.subtract(target, eye)
    focus = float(np.dot(axis, np.subtract(face, eye))/np.linalg.norm(axis))
    view = base.camera(eye, target, 2.58, 0, focus=focus)
    for attr in ('transform', 'focusDistance'):
        pattern = rf'{attr} = [^\n]*'
        scene = re.sub(pattern, re.search(pattern, view)[0], scene, count=1)
    return scene


def main():
    transform = pose(-14, 3, 42, [.27, .59, .70])
    vertices, faces = mesh(transform)
    scene = camera(fallen(transform), (-5.69, 3.17, -6.88),
                   (-.91, 1.48, .60), (-3.25, 1.48, 1.19))
    scene += bank(base.OUT, "fallen-bank", 4.58, -.49, 1.69, -3.19, 1.51, .23)
    sand = deposits(vertices, faces, base.OUT, "fallen-sand")
    (base.OUT / "fallen-bare.vx").write_text(scene)
    (base.OUT / "fallen.vx").write_text(scene + sand)


if __name__ == "__main__":
    main()
