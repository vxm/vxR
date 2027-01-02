"""Build a matched Fallen Venus with broken sand margins and buried gravel."""
from collections import defaultdict
from math import cos, sin, tau
import re

import numpy as np

import brutalist_fallen as fallen
from brutalist import OUT, node
from brutalist_stones import prototypes
from brutalist_weather import field
from instance_garden import IDENTITY
from vertical_envelope import envelope

SPACING = .004


def bed_height(h, u, v):
    """vxHeightField picks the shorter diagonal in each cell (HeightField.cpp)."""
    i, j = np.floor(u).astype(int), np.floor(v).astype(int)
    if np.any((i < 0) | (i+1 >= h.shape[1]) | (j < 0) | (j+1 >= h.shape[0])):
        raise ValueError("Sample outside sand bed")
    u, v = u-i, v-j
    a, b, c, d = h[j, i], h[j, i+1], h[j+1, i], h[j+1, i+1]
    k = np.where(abs(a-d) <= abs(b-c), np.minimum(u, v), np.maximum(0, u+v-1))
    return a + u*(b-a) + v*(c-a) + k*(a-b-c+d)


def floor_patch():
    """Both grids align at 32 samples/m. Keep their triangles independent."""
    def load(name, w, h):
        with (OUT / name).open('rb') as f:
            if f.readline() != f"VXH1 {w} {h}\n".encode():
                raise ValueError("Expected the original Fallen Venus sand bed")
            return np.fromfile(f, dtype='<f8').reshape(h, w)

    bed = load("wind.vxh", 961, 1601)[96:545, 224:801]
    bank = load("fallen-bank.vxh", 577, 449)

    def ground(x, z):
        u, v = (x+8)*32, (z+7)*32
        return np.maximum(bed_height(bed, u, v), bed_height(bank, u, v))

    return ground


def refine(a):
    """Bilinearly subdivide a scalar field, preserving the original samples."""
    for _ in range(2):
        b = np.empty((a.shape[0], 2*a.shape[1]-1))
        b[:, ::2] = a
        b[:, 1::2] = .5*(a[:, :-1] + a[:, 1:])
        a = b.T
    return a


def margins(vertices, faces, ground, directory=OUT):
    # Preserve the pockets from the control. Reproject at half the spacing
    # so fine ridges split the deposits along real folds.
    x0, z0, metal, settled = fallen.settled_surface(vertices, faces)
    thickness = refine(settled - metal)
    x, z = [np.linspace(a[0], a[-1], 2*len(a)-1) for a in (x0, z0)]
    top = envelope(vertices, faces, x, z)
    solid = np.nan_to_num(top, nan=vertices[:, 1].min()-1)
    noise = field(np.random.default_rng(1807), top.shape)
    # Erode the thinner parts irregularly at three scales. Larger hollows
    # keep their sand. The slope limit drains any newly exposed ledges.
    wind = noise(87, 42)
    breakup = .005*wind + .0045*noise(312, 143) + .0026*noise(936, 364)
    erosion = .003 + np.clip(1-thickness/.036, 0, 1)*(.004+breakup)
    loose = np.where(np.isfinite(top), thickness - np.maximum(erosion, 0), 0.)
    cells = np.lib.stride_tricks.sliding_window_view(solid, (2, 2))
    cliff = np.ptp(cells, axis=(-2, -1)) > .018
    for i in range(2):
        for j in range(2):
            corner = loose[i:i+cliff.shape[0], j:j+cliff.shape[1]]
            corner[cliff] = 0
    loose = fallen.settle(solid, loose, SPACING) - solid
    h = solid + np.maximum(-.0018, loose-.002)
    # Stop the mesh inside the bed, keeping a buried overlap at the seam.
    bed = ground(x[None, :], z[:, None])
    used = (h > solid) & (h > bed-.03)
    mesh = fallen.surface_mesh(x, z, solid, h, used, directory, "grit-sand") if directory else None
    return mesh, x, z, top, h, wind


def grain_support(vertices, faces, x, z):
    # Jitter both axes before casting onto the scan. Moving the stones
    # after seating them would open gaps above steep parts of the metal.
    rng = np.random.default_rng(1809)
    u, v = [a + rng.uniform(-.36, .36, len(a))*SPACING for a in (x, z)]
    return u, v, envelope(vertices, faces, u, v)


def loose_grains(support, exposed, wind, ground, rng):
    """Individual grains on the exposed scan near a receding margin."""
    x, z, top = support
    nearby = fallen.blur(exposed.astype(float), 11)
    dz, dx = np.gradient(top, z, x)
    free = (~exposed & (nearby > .025) & (top > .1) & (np.hypot(dx, dz) < .6))
    # Vary density along the rim to avoid outlining it with a regular border.
    density = np.clip(.19 + .15*wind, 0, .58)*np.minimum(1, nearby*4)
    rows, cols = np.where(free & (rng.random(top.shape) < density))
    keep = top[rows, cols] > ground(x[cols], z[rows])+.006
    rows, cols = rows[keep], cols[keep]
    return np.column_stack((x[cols], top[rows,cols], z[rows], dx[rows,cols],
                            dz[rows,cols], rng.uniform(.0016, .0038, len(rows))))


def candidates(rng, ground, x, z, top):
    """Sample broken streaks of gravel in low areas between the ripples."""
    # Across and towards the camera, in metres relative to the subject.
    groups = [(-3.65, .72, .91, .24, 540), (-1.82, 1.46, .68, .17, 530),
              (-.62, 2.9, .89, .18, 390), (1.42, 1.74, .75, .13, 410),
              (2.89, 1.21, .68, .22, 730), (3.66, -.52, .94, .18, 320),
              (-4.2, -1.62, .72, .23, 320)]
    runs = [rng.uniform([-5, -3], [5, 3.45], (1650, 2))]
    for s, t, width, spread, count in groups:
        centres = rng.normal([s, t], [width, spread], (16, 2))
        sc, tc = centres[rng.integers(0, len(centres), count*3)].T
        across = sc + rng.normal(0, .14, sc.shape)
        near = tc + .24*np.sin(2.7*across + .4*t) + rng.normal(0, .068, sc.shape)
        runs.append(np.column_stack((across, near)))
    s, t = np.vstack(runs).T
    px = -.91 - .842*s - .539*t
    pz = .6 + .539*s - .842*t
    valid = ((px > -5.64) & (px < 6.6) & (pz > -6.8) & (pz < 6.8)
             & ((px < .94) | (pz < 2.04)))
    px, pz = px[valid], pz[valid]
    y = ground(px, pz)
    # Exclude the sculpture with a conservative 4 cm guard band in plan.
    above = np.isfinite(top) & (top > ground(x[None,:], z[:,None])-.04)
    occupied = fallen.blur(above.astype(float), 10) > 1.e-8
    i, j = [np.clip(np.rint((p-a[0])/SPACING).astype(int), 0, len(a)-1)
            for p, a in ((px, x), (pz, z))]
    dx = (ground(px+.012, pz)-ground(px-.012, pz))/.024
    dz = (ground(px, pz+.012)-ground(px, pz-.012))/.024
    hollow = .25*(ground(px+.09, pz)+ground(px-.09, pz)
                  + ground(px, pz+.09)+ground(px, pz-.09))-y
    chance = np.clip(.35 + 67*hollow - .36*np.hypot(dx, dz), .018, .92)
    keep = (~occupied[j, i] & (np.hypot(dx,dz) < .58)
            & (rng.random(len(y)) < chance))
    # A long tail up to 37 mm leaves a few readable silhouettes. Most
    # pieces stay under 15 mm, with a secondary population of fine gravel.
    sizes = .005 + .032*rng.random(len(y))**2.8
    return np.column_stack((px, y, pz, dx, dz, sizes))[keep]


def frame(dx, dz, angle):
    """Positive-determinant row-vector rotation in the local tangent plane."""
    n = np.array([-dx, 1., -dz])
    n /= np.linalg.norm(n)
    u = np.array([1., dx, 0.])
    u /= np.linalg.norm(u)
    w = np.cross(u, n)
    a, b = cos(angle), sin(angle)
    return np.array([u*a+w*b, n, w*a-u*b])


def seat(offsets, x, z, ground, burial):
    # Test every vertex so even a tilted fragment across two ridges has
    # both embedded and exposed vertices at its final position.
    gap = offsets[:,1]-ground(x+offsets[:,0], z+offsets[:,2])
    return -gap.min()-burial*np.ptp(gap)


def separate(points, radii):
    """Conservative non-overlap in the XZ plane, including buried portions."""
    cell = 2*max(radii, default=1.)
    grid = defaultdict(list)
    for i, (x, _, z, *_) in enumerate(points):
        a, b = int(np.floor(x/cell)), int(np.floor(z/cell))
        if any((points[k,0]-x)**2 + (points[k,2]-z)**2 < (radii[k]+radii[i])**2
               for p in range(a-1,a+2) for q in range(b-1,b+2) for k in grid.get((p,q), ())):
            continue
        grid[a,b].append(i)
        yield i


def spectral_camera(scene):
    anchor = '    pixelFilter = "box"\n'
    if scene.count(anchor) != 1:
        raise ValueError("Expected one box-filtered Sun Court camera")
    return scene.replace(anchor, anchor + '    spectralTransport = 1\n')


def packed_bed(scene):
    """Match the QS diameter and approximately 50% porosity of the dry bed."""
    source = (r'(name = "quartz"\ntype = "vxShader"[^}]*?\n    ior = )1\.54'
              r'(\n[^}]*?\n    sandGrainSize = )0\.0015\n')
    packing = ('0.00031\n    sandGrainRadius = 0.000155\n    sandOptics = "quartzQS550"\n'
               '    sandStain = "limonite"\n'
               '    sandSurfaceTransport = 1\n')
    result, count = re.subn(source, r'\g<1>1.542\g<2>' + packing, scene)
    if count != 1:
        raise ValueError("Expected a single 1.5 mm quartz sand shader")
    return result


def finishes(translucent):
    gravel = node("gravel", "Shader", brdf="ggx", ior=1.52, roughness=.56,
                  multipleScattering=1, roughnessVariation=.21, roughnessScale=.19,
                  albedoVariation=.28, albedoScale=.21, bumpStrength=.085, bumpScale=.078)
    body = (dict(subsurfaceOptics="veinQuartz", roughBoundary=1, subsurfaceGuides=1,
                 subsurfaceSandReturn=1)
            if translucent else dict(albedoVariation=.19, albedoScale=.25))
    return gravel + node("milkyQuartz", "Shader", brdf="ggx", ior=1.542 if translucent else 1.54, roughness=.23,
                         multipleScattering=1, roughnessVariation=.15, roughnessScale=.34,
                         **body, bumpStrength=.017, bumpScale=.054)


def sources(shapes):
    for i, (points, faces, crystal) in enumerate(shapes):
        path = OUT / f"grit-{i}.ply"
        with path.open("w") as f:
            f.write("ply\nformat ascii 1.0\n")
            f.write(f"element vertex {len(points)}\nproperty double x\nproperty double y\nproperty double z\n")
            f.write(f"element face {len(faces)}\nproperty list uchar int vertex_indices\nend_header\n")
            np.savetxt(f, points, fmt="%.17g")
            np.savetxt(f, faces, fmt="3 %d %d %d")
        yield node(f"clast{i}", "Geometry", prototype=1, filePath=path.name,
                   transform=IDENTITY, shader="milkyQuartz" if crystal else "gravel",
                   color=(128, 99, 70), **({} if crystal else {"smoothAngle": 60}))


def scatter(points, shapes, rng, ground=None):
    # Ground fragments are half-buried. Grains at the edge of a deposit
    # instead rest on the copper, with a little embedment at the contact.
    rim = ground is None
    palette = [(83, 54, 30), (105, 66, 38), (49, 37, 27), (129, 94, 62),
               (83, 71, 53), (57, 46, 39), (134, 87, 39), (30, 27, 23)]
    if rim:
        palette = [(149, 87, 33), (125, 76, 30), (173, 118, 61), (106, 67, 26)]
    stones = [i for i, (_, _, q) in enumerate(shapes) if not q]
    chips = [i for i, (_, _, q) in enumerate(shapes) if q]
    radius = max(np.linalg.norm(p, axis=1).max() for p, _, _ in shapes)
    count = crystals = 0
    for i in separate(points, points[:,5]*radius):
        x, y, z, dx, dz, diameter = points[i]
        crystal = rng.random() < (.19 if rim else .145)
        crystals += int(crystal)
        prototype = rng.choice(chips if crystal else stones)
        transform = np.eye(4)
        transform[:3,:3] = frame(dx, dz, tau*rng.random())*diameter
        offsets = shapes[prototype][0] @ transform[:3,:3]
        if rim:
            gap = offsets[:,1]-dx*offsets[:,0]-dz*offsets[:,2]
            y -= gap.min() + .24*np.ptp(gap)
        else:
            y = seat(offsets, x, z, ground, rng.uniform(.31, .74))
        transform[3,:3] = x, y, z
        tint = (189, 164, 129) if crystal else palette[rng.integers(len(palette))]
        tone = rng.uniform(.76, 1.13)
        # .vx pigment units are linear multiples of 1/256, not bytes.
        # Python float strings round-trip, including fractional channel values.
        color = tuple(float(c*tone) for c in tint)
        matrix = " ".join(f"{v:.17g}" for v in transform.ravel())
        name = "grain" if rim else "stone"
        attrs = dict(source=f"clast{prototype}", shader="milkyQuartz" if crystal else "gravel",
                     color=color, transform=matrix)
        control = node(f"{name}{count}", "Instance", **attrs)
        if crystal:
            # Retain the original tint for comparisons with the legacy walk.
            # The physical profile replaces RGB survival per collision.
            loss = (1.13-tone)/.37
            attrs["color"] = tuple(float(c-k*loss) for c, k in zip((254,253,251), (3,5,9)))
            attrs["subsurfaceBed"] = "venus deposits" if rim else "sand drifts"
        yield control, node(f"{name}{count}", "Instance", **attrs) if crystal else control
        count += 1
    print("Rim" if rim else "Floor", count-crystals, "stones,", crystals, "quartz chips")


def prepare(directory=OUT):
    scene = (OUT / "fallen.vx").read_text()
    base, old = scene.rsplit('\nnode\n', 1)
    if 'name = "deposits"' not in old:
        raise ValueError("Expected the loose deposits at the end of fallen.vx")
    matrix = re.search(r'name = "venus"[^}]*?transform = \[(.*?)\]', base)[1]
    vertices, faces = fallen.mesh(np.fromstring(matrix, sep=" ").reshape(4,4))
    ground = floor_patch()
    mesh, x, z, top, sand, wind = margins(vertices, faces, ground, directory)
    shapes = prototypes()
    floor_rng = np.random.default_rng(758)
    rim_rng = np.random.default_rng(551)
    floor = candidates(floor_rng, ground, x, z, top)
    support = grain_support(vertices, faces, x, z)
    rim = loose_grains(support, sand > top, wind, ground, rim_rng)
    placements = (scatter(floor, shapes, floor_rng, ground), scatter(rim, shapes, rim_rng))
    return base, mesh, shapes, placements


def main():
    base, mesh, shapes, groups = prepare()
    prototypes_text = "".join(sources(shapes))
    with (OUT / "fallen-grit.vx").open("w") as opaque, (OUT / "fallen-quartz.vx").open("w") as crystal:
        opaque.write(base + mesh + finishes(False) + prototypes_text)
        crystal.write(spectral_camera(packed_bed(base)) + mesh + finishes(True) + prototypes_text)
        for placements in groups:
            for control, variant in placements:
                opaque.write(control)
                crystal.write(variant)


if __name__ == "__main__":
    main()
