"""Plan layered laser sites for the glass_luminous portrait (NumPy, no renderer needed).

Coordinates are scene units. This is a spacing model for a visual experiment,
not a machine program. Run from the checkout root.
"""
import argparse
import math
import os
import re
from pathlib import Path

import numpy as np


HOST_RADIUS = 0.92
SOURCE = Path("scenes/glass_luminous.vx")
SCAN = SOURCE.parent / "lunar_court/rabbit_closed.ply"


def read_mesh(path):
    """The closed Stanford scan is an ASCII triangle PLY with XYZ first."""
    with path.open() as f:
        if f.readline().strip() != "ply" or f.readline().strip() != "format ascii 1.0":
            raise ValueError("Expected an ASCII PLY")
        counts = {}
        for line in f:
            if line.startswith("element "):
                _, key, value = line.split()
                counts[key] = int(value)
            if line.strip() == "end_header":
                break
        v = np.loadtxt(f, max_rows=counts["vertex"], usecols=(0, 1, 2), ndmin=2)
        faces = np.loadtxt(f, max_rows=counts["face"], dtype=np.int64, ndmin=2)
        if (len(v) != counts["vertex"] or not np.isfinite(v).all()
                or faces.shape != (counts["face"], 4) or np.any(faces[:, 0] != 3)
                or np.any(faces[:, 1:] < 0) or np.any(faces[:, 1:] >= len(v))):
            raise ValueError("Expected finite XYZ vertices and indexed triangles")
    return v, faces[:, 1:]


def project(tris, axis, step, rng):
    """Cast one jittered parallel ray per pixel. Keep the first hit from either end."""
    axes = [(axis + 1) % 3, (axis + 2) % 3, axis]
    uvw = tris[:, :, axes]
    base = uvw[:, 0]
    u, v = uvw[:, 1] - base, uvw[:, 2] - base
    det = u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]
    lo = np.floor(uvw[:, :, :2].min(1) / step).astype(int)
    hi = np.floor(uvw[:, :, :2].max(1) / step).astype(int)
    bounds = lo.min(0)
    ny = hi[:, 1].max() - bounds[1] + 1
    size = (hi[:, 0].max() - bounds[0] + 1) * ny
    jitter = rng.random((size, 2))
    near, far = np.full(size, np.inf), np.full(size, -np.inf)
    # Batch bounding boxes. Adjacent triangles share a pixel's ray at their seam.
    for batch in np.array_split(np.flatnonzero(det != 0), 32):
        dims = hi[batch] - lo[batch] + 1
        count = dims.prod(1)
        i = np.repeat(batch, count)
        local = np.arange(len(i)) - np.repeat(count.cumsum() - count, count)
        width = np.repeat(dims[:, 1], count)
        cells = lo[i] + np.column_stack((local // width, local % width))
        ix = (cells[:, 0] - bounds[0]) * ny + cells[:, 1] - bounds[1]
        dx, dy = ((cells + jitter[ix]) * step - base[i, :2]).T
        a = (dx * v[i, 1] - dy * v[i, 0]) / det[i]
        b = (dy * u[i, 0] - dx * u[i, 1]) / det[i]
        ok = (a >= 0) & (b >= 0) & (a + b <= 1)
        z = base[i, 2] + a * u[i, 2] + b * v[i, 2]
        np.minimum.at(near, ix[ok], z[ok])
        np.maximum.at(far, ix[ok], z[ok])
    hits = np.flatnonzero(np.isfinite(near))
    xy = (np.column_stack((hits // ny, hits % ny)) + bounds + jitter[hits]) * step
    return [np.column_stack((xy, depth[hits]))[:, np.argsort(axes)] for depth in (near, far)]


def separate(points, pitch, *, sort=True):
    """Quantize focus along Z. Adjacent planes already meet the 3-D clearance."""
    occupied = {}
    sites = []
    for x, y, z in points.tolist():
        i, j, layer = math.floor(x / pitch), math.floor(y / pitch), round(z / pitch)
        if any((x - a)**2 + (y - b)**2 < pitch**2
               for k in (i-1, i, i+1) for l in (j-1, j, j+1)
               for a, b in occupied.get((k, l, layer), ())):
            continue
        occupied.setdefault((i, j, layer), []).append((x, y))
        sites.append((x, y, layer * pitch))
    # Plan deeper layers first, with the nominal writing beam coming from -Z.
    if sort:
        sites.sort(key=lambda p: (-p[2], p[1], p[0]))
    return np.asarray(sites)


def sample_surface(tris, pitch, rng):
    # Prefer the presentation side, supplement silhouettes and the back from
    # other views. This avoids filling the interior or printing scan topology.
    candidates = []
    for axis, rates in [(2, (.60, .07)), (0, (.13, .22)), (1, (.05, .28))]:
        for layer, rate in zip(project(tris, axis, .83 * pitch, rng), rates):
            candidates.append(layer[rng.random(len(layer)) < rate])
    # Extra coverage on the brow and the planes around the shoulders. These
    # sites are fixed in the glass even when the camera or the lights move.
    front = np.array([-.56, -.65, 1.])
    front /= np.linalg.norm(front)
    side = np.cross([0, 1, 0], front)
    side /= np.linalg.norm(side)
    basis = np.column_stack((side, np.cross(front, side), front))
    oblique, _ = project(tris @ basis, 2, .78 * pitch, rng)
    candidates.append(oblique @ basis.T)
    return separate(rng.permutation(np.vstack(candidates)), pitch)


def face_masks(points):
    """Local coordinates on the fitted Stanford scan, before the display pose.

    The two orbits lie on oblique surfaces. Weight an annulus along the lid,
    leave space in its recess, then trace the two pads below the nose.
    """
    x, y, z = points.T
    add = np.zeros(len(points))
    clear = np.zeros(len(points))
    for side, cx, cy, cz in [(-1, .122, .205, -.122), (1, .266, .205, -.111)]:
        u = .56 * side * (x - cx) + .83 * (z - cz)
        v = (y - cy) - .14*u
        w = .83 * side * (x - cx) - .56 * (z - cz)
        radius = np.hypot(u / .029, v / .016)
        surface = np.exp(-(w/.028)**2)
        add += np.exp(-((radius - 1.22)/.33)**2) * surface * np.clip(.8+v*18, .3, 1)
        clear = np.maximum(clear, (radius < .88) & (np.abs(w) < .033))
    # The central cleft and the small nose are part of the actual scan.
    u = x - .211 - .16*(y-.123)
    muzzle = np.exp(-((z+.213)/.026)**2)
    add += muzzle * np.exp(-((u/.022)**2 + ((y-.15)/.010)**2))
    pads = np.hypot((np.abs(u)-.024)/.023, (y-.119)/.020)
    add += .73*muzzle*np.exp(-((pads-1)/.30)**2)
    gap = (np.abs(u)<.0045) & (y>.096) & (y<.139) & (z<-.19)
    clear = np.maximum(clear, gap)
    return np.where(clear > 0, 0, np.clip(add, 0, 1)), clear.astype(bool)


def face_pair(sites, triangles, pitch, passes=1):
    """Common site IDs keep the same facet orientations everywhere else."""
    _, cut = face_masks(sites)
    shared = sites[~cut]
    control = np.vstack((shared, sites[cut]))
    # Oversample actual triangles, independently of their vertex count.
    head = triangles[(triangles[:, :, 1].max(1) > .078) &
                     (triangles[:, :, 0].max(1) > .06) &
                     (triangles[:, :, 2].min(1) < -.04)]
    start = head[:, 0]
    a, b = head[:, 1]-start, head[:, 2]-start
    normals = np.cross(a, b)
    areas = np.linalg.norm(normals, axis=1)
    rng = np.random.default_rng(2207)
    idx = rng.choice(len(head), int(22*areas.sum()/pitch**2), p=areas/areas.sum())
    u, v = rng.random((2, len(idx), 1))
    r = np.sqrt(u)
    samples = start[idx] + r*((1-v)*a[idx] + v*b[idx])
    # An inward scan pass behind the brow can support its edge in bright
    # daylight. Keep the eye socket and the muzzle cleft clear at every depth.
    if passes > 1:
        inward = -normals[idx] / areas[idx, None]
        samples = np.vstack([samples + (i * 1.45 * pitch) * inward for i in range(passes)])
    samples[:, 2] = np.rint(samples[:, 2]/pitch)*pitch
    weights, _ = face_masks(samples)
    extra = samples[rng.random(len(samples)) < weights]
    selective = separate(np.vstack((shared, extra)), pitch, sort=False)
    if not np.array_equal(selective[:len(shared)], shared):
        raise ValueError("The common engraving sites moved")
    print(f"Shared {len(shared)}, removed {cut.sum()}, added {len(selective)-len(shared)}")
    return control, selective


def oval(y, pitch):
    """An open stipple on a single horizontal plane with a finer perimeter."""
    a, b = .409, .302
    z = np.arange(-int(b/pitch), int(b/pitch)+1)
    x = np.arange(-int(a/pitch), int(a/pitch)+1)
    i, j = np.meshgrid(x, z)
    xx, zz = (i + .5 * (j % 2)) * pitch, j * pitch
    rho = np.hypot(xx/a, zz/b)
    keep = (rho < .89) & ((i + 2*j) % 5 == 0)
    xs, zs = [xx[keep]], [zz[keep]]
    # Oversample the perimeter before focus snapping, including the
    # front and back arcs where an X(Z) parameterization would leave holes.
    theta = np.arange(0, 2*np.pi, .45*pitch/a)
    for r in (.95, 1):
        xs.append(a*r*np.cos(theta))
        zs.append(b*r*np.sin(theta))
    x = np.concatenate(xs)
    return separate(np.column_stack((x - .036, np.full_like(x, y), np.concatenate(zs))), pitch)


def write_cloud(path, sites):
    with path.open("w") as f:
        f.write(f"ply\nformat ascii 1.0\nelement vertex {len(sites)}\n"
                "property double x\nproperty double y\nproperty double z\n"
                "element face 0\nproperty list uchar int vertex_indices\nend_header\n")
        np.savetxt(f, sites, fmt="%.17g")


def cloud_node(name, filename, radius):
    return f'''node
{{
name = "{name}"
type = "vxFractureCloud"
active = "true"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 -0.294 0.78 -0.104 1]
    filePath = "{filename}"
    color = 255 255 255
    shader = "fracture"
    radius = {radius:.10f}
}}

'''


def light_portrait(scene):
    """Reposition the three actual panels and adjust the background for the final plate."""
    changes = {
        "renderSettings": {"rayDepth": 32},
        "ground": {"color": "1 4 7"},
        "backdrop": {"color": "1 4 7"},
        "dome": {"intensity": .045},
        "strip_6000": {"name": '"cool_strip"', "intensity": 16, "temperature": 8600,
                       "transform": "[0 1 0 0 -1 0 0 0 0 0 1 0 2.49 1.37 1.22 1]",
                       "minY": -.55, "maxY": .55},
        "strip_4200": {"name": '"warm_strip"', "intensity": 12, "temperature": 3250,
                       "transform": "[0 -1 0 0 1 0 0 0 0 0 1 0 -2.89 1.26 1.42 1]",
                       "minY": -.8, "maxY": .8},
        "softbox": {"intensity": 5.0, "temperature": 5200,
                    "transform": "[1 0 0 0 0 1 0 0 0 0 1 0 -0.3 3.23 1.42 1]"},
    }
    for name, attributes in changes.items():
        start = scene.index(f'name = "{name}"')
        end = scene.index("}", start)
        node = scene[start:end]
        for key, value in attributes.items():
            node, n = re.subn(rf"(?m)^([ \t]*{key} = ).*$", rf"\g<1>{value}", node)
            if n != 1:
                raise ValueError(f"Expected one {key} on {name}")
        scene = scene[:start] + node + scene[end:]
    return scene


def plan(pitch, tilt_degrees, yaw_degrees):
    rng = np.random.default_rng(271828)
    vertices, faces = read_mesh(SCAN)
    # Same fit and orientation as the old vertex cloud, before thinning.
    a = math.radians(172)
    c, s = math.cos(a), math.sin(a)
    vertices = (vertices - vertices.mean(0)) @ np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
    vertices *= (HOST_RADIUS * .56 - .0043) / np.linalg.norm(vertices, axis=1).max()
    bunny = sample_surface(vertices[faces], pitch, rng)
    bottom = vertices[:, 1].min() + .006
    # Trim the scan near its artificial closure. Keep a web of unbroken glass
    # between the lowest body sites and the engraved ground.
    bunny = bunny[bunny[:, 1] >= bottom]
    floor = oval(bottom - pitch, pitch)
    # Pose the entire crystal inscription as a rigid object, including its write planes.
    a = math.radians(tilt_degrees)
    c, s = math.cos(a), math.sin(a)
    tilt = np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    a = math.radians(yaw_degrees)
    c, s = math.cos(a), math.sin(a)
    rotation = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]]) @ tilt
    return vertices[faces], bunny, floor, rotation


def portrait(args):
    pitch = args.pitch
    tris, bunny, floor, rotation = plan(pitch, args.tilt, args.yaw)
    out = args.out
    out.parent.mkdir(parents=True, exist_ok=True)
    scene = SOURCE.read_text()
    scene = scene.replace("../../../HDRI/", os.path.relpath(SOURCE.parent / "../../../HDRI", out.parent) + "/")
    scene = scene.replace("shadowTransmit = 1", "glassAbsorption = 0.065 0.019 0.012")
    study = out.with_name(out.stem + "-glass.vx")
    study.write_text(scene.replace("lunar_court/rabbit_closed.ply", os.path.relpath(SCAN, out.parent)))
    nodes = ""
    for name, cloud, radius in (("bunny", bunny, .47*pitch), ("floor", floor, .40*pitch)):
        if not len(cloud) or np.linalg.norm(cloud, axis=1).max() + radius >= HOST_RADIUS:
            raise ValueError("Missing sites or host clearance")
        path = out.with_name(f"{out.stem}-{name}.ply")
        write_cloud(path, cloud @ rotation)
        nodes += cloud_node(name, path.name, radius)
        print(f"{path}: {len(cloud)} sites, radius {radius:.6g}")
    start = scene.index('node\n{\nname = "rabbit_fractures"')
    end = scene.index('node\n{\nname = "sky"')
    scene = scene[:start] + nodes + scene[end:]
    out.with_name(out.stem + "-matched.vx").write_text(scene)
    out.write_text(light_portrait(scene))
    if getattr(args, "face_pair", False):
        for label, sites in zip(("control", "selective"), face_pair(bunny, tris, pitch)):
            path = out.with_name(f"{out.stem}-{label}.ply")
            write_cloud(path, sites @ rotation)
            content = light_portrait(scene).replace(out.stem+"-bunny.ply", path.name)
            out.with_name(f"{out.stem}-{label}.vx").write_text(content)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("images/garden_glass/engraved.vx"))
    parser.add_argument("--pitch", type=float, default=.0042)
    parser.add_argument("--tilt", type=float, default=12)
    parser.add_argument("--yaw", type=float, default=-2)
    parser.add_argument("--face-pair", action="store_true", help="Also plan matched eye and muzzle studies")
    args = parser.parse_args()
    if not .002 <= args.pitch <= .02 or not all(map(math.isfinite, (args.tilt, args.yaw))):
        parser.error("Choose finite angles and a pitch between .002 and .02 scene units")
    portrait(args)
