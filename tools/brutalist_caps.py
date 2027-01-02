"""Thin windblown sand patches on the exposed casting faces of Sun Court rubble."""
from pathlib import Path

import numpy as np

from brutalist import node
from brutalist_fallen import blur, settle
from brutalist_grit import floor_patch
from brutalist_weather import field
from vertical_envelope import envelope


# Metres. Align the longer streaks across the ripple crests of the main bed.
STEP = .004
WIND = np.array([[10.6, 5.5], [-5.5, 10.6]]) / np.hypot(10.6, 5.5)


def cap(vertices, faces, transform, ground, seed):
    """Drape a sparse mesh over the actual top facets, including their chipped outline."""
    points = vertices @ transform[:3, :3] + transform[3, :3]
    points[:, (0, 2)] = points[:, (0, 2)] @ WIND.T
    top = vertices[:, 1] == vertices[:, 1].max()
    triangles = faces[top[faces].all(axis=1)]
    if not len(triangles):
        return None
    a, b, c = points[triangles[0]]
    normal = np.cross(b - a, c - a)
    if normal[1] <= np.cos(np.deg2rad(30)) * np.linalg.norm(normal):
        return None
    u, v = [np.arange(col.min(), col.max() + STEP, STEP)
            for col in (points[top, 0], points[top, 2])]
    if min(len(u), len(v)) < 9:
        return None
    rock = envelope(points, triangles, u, v)
    x, z = (np.stack(np.meshgrid(u, v), axis=-1) @ WIND).transpose(2, 0, 1)
    support = np.isfinite(rock) & (rock > ground(x, z) + .004)
    # Leave four cells free at an edge. The final smoothing uses two,
    # the buried rim one and the last guards against concave chips.
    safe = np.zeros_like(support)
    safe[4:-4, 4:-4] = np.lib.stride_tricks.sliding_window_view(support, (9, 9)).all(axis=(-1, -2))
    if not safe.any():
        return None
    noise = field(np.random.default_rng(seed), rock.shape)

    def gust(length, width):
        return noise(max(2, round(len(u)*STEP/length)), max(2, round(len(v)*STEP/width)))

    dust = (.83*gust(.146, .063) + .54*gust(.068, .024)
            + .28*gust(.022, .013) + .12*gust(.009, .008))
    supply = np.where(safe, .006*np.clip(dust - .48, 0, 1.4), 0)
    # Drain slopes in world vertical. Continue the plane outside the rock
    # with zero supply so that only the loose material can move.
    plane = a[1] - ((u - a[0])*normal[0] + (v[:, None] - a[2])*normal[2])/normal[1]
    # Round sub-cell ridges before triangulating. Sink the receding margin
    # roughly one grain diameter so every open mesh edge lies inside rock.
    height = plane + blur(settle(plane, supply, STEP) - plane, 1) - .00032
    used = height > plane
    row, col = np.where(np.lib.stride_tricks.sliding_window_view(used, (2, 2)).any(axis=(-1, -2)))
    if not len(row):
        return None
    start = row*len(u) + col
    ids, corners = np.unique(start[:, None] + [0, len(u), 1, len(u)+1], return_inverse=True)
    faces = corners.reshape(-1, 4)[:, [[0, 1, 2], [2, 1, 3]]].reshape(-1, 3)
    xyz = np.column_stack([grid.ravel()[ids] for grid in (x, height, z)])
    return xyz, faces


def write_caps(directory, models, placements):
    """Return one scene node for the loose sand. Like the drapery deposits,
    these isolated patches use the dry surface shader outside the ground bed.
    """
    ground = floor_patch()
    points, triangles, offset = [], [], 0
    for i, (shape, tr) in enumerate(placements):
        if shape == 3:  # Small chips amongst the gravel.
            continue
        _, vertices, faces = models[shape]
        patch = cap(vertices, faces, tr, ground, 8488+i)
        if patch is not None:
            p, f = patch
            points.append(p)
            triangles.append(f + offset)
            offset += len(p)
    if not points:
        return ""
    path = Path(directory) / "scree-caps.ply"
    with path.open("w", encoding="ascii") as out:
        out.write(f"ply\nformat ascii 1.0\nelement vertex {offset}\n")
        out.write("property double x\nproperty double y\nproperty double z\n")
        out.write(f"element face {sum(map(len, triangles))}\nproperty list uchar uint vertex_indices\nend_header\n")
        np.savetxt(out, np.vstack(points), fmt="%.17g")
        np.savetxt(out, np.vstack(triangles), fmt="3 %d %d %d")
    return node("slabSediment", "Geometry", filePath=path.name, shader="quartz",
                color=(161, 98, 33), smoothAngle=52)
