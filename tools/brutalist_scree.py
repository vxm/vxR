"""Build a low Sun Court study with fresh spalls on the wind-shaped bed."""
import argparse
import os
from pathlib import Path
import re
from math import radians, cos, sin

import numpy as np

from brutalist import OUT, node
from brutalist_fallen import camera, mesh
from brutalist_grit import floor_patch, frame, seat
from brutalist_rubble import write_prototypes
from instance_garden import IDENTITY

# Eye and composition target. Focus stays on the cheek.
VIEWS = {
    "bank": ((-5.60, 2.12, -6.60), (-.91, 1.20, .61)),
    "crest": ((-5.65, .0974, -5.00), (-.80, .92, .60)),
}

# Prototype, X, Z, yaw, pitch, size multiplier, buried fraction.
BLOCKS = (
    (0, 2.37, -1.21, -48, 9, 1.15, .24),
    (1, 3.04, -.43, 22, -14, 1.04, .44),
    (2, 1.60, -1.58, -32, 20, 1.1, .35),
    (1, -4.52, .18, -23, 25, 1.34, .26),
    (2, -4.06, -.21, 52, 14, 1.05, .3),
    (1, -4.81, -2.12, 24, 16, 1.2, .39),
    (2, -4.17, -2.34, -22, 6, .96, .48),
    (2, -2.41, -3.18, 52, 8, .75, .57),
)


def sculpture_bounds():
    text = (OUT / "fallen.vx").read_text()
    matrix = re.search(r'name = "venus"[^}]*?transform = \[(.*?)\]', text)[1]
    xyz, faces = mesh(np.fromstring(matrix, sep=" ").reshape(4,4))
    # Reject even partial overlaps with the scanned figure below a drift.
    triangles = xyz[faces]
    return triangles.min(axis=1).T.copy(), triangles.max(axis=1).T.copy()


def fragments(prototypes):
    """Scatter in short runs near the parent slabs, leaving the middle clear."""
    ground = floor_patch()
    lo, hi = sculpture_bounds()
    rng = np.random.default_rng(91624)
    blocks = list(BLOCKS)
    for _, x, z, _, _, scale, _ in BLOCKS:
        for i in range(32):
            u, v = rng.normal(0, (.44, .33))
            size = scale * rng.uniform(.24, .95)
            blocks.append((3, x+u, z+v, rng.uniform(-180, 180), rng.uniform(-30, 30),
                           size, rng.uniform(.22, .68)))
    circles = []
    placements = []
    for shape, x, z, angle, tilt, scale, depth in blocks:
        p = prototypes[shape][1]
        dx = (ground(x+.07,z) - ground(x-.07,z))/.14
        dz = (ground(x,z+.07) - ground(x,z-.07))/.14
        a = radians(tilt)
        tr = np.eye(4)
        tr[:3, :3] = scale*np.array([[1, 0, 0], [0, cos(a), sin(a)], [0, -sin(a), cos(a)]]) @ frame(dx,dz,radians(angle))
        offsets = p @ tr[:3, :3]
        radius = np.hypot(offsets[:,0], offsets[:,2]).max()
        if x-radius <= -5.7 or (x+radius >= 1 and z+radius >= 2.1):
            continue
        if any((x-u)**2+(z-v)**2 <= (radius+r)**2 for u,v,r in circles):
            continue
        y = seat(offsets, x, z, ground, depth)
        if x+radius > -3.65 and z+radius > -1.50 and np.any(
                (hi[1] > y+offsets[:,1].min()-.035) &
                (lo[0] < x+radius) & (hi[0] > x-radius) &
                (lo[2] < z+radius) & (hi[2] > z-radius)):
            continue
        tr[3,:3] = x,y,z
        circles.append((x,z,radius))
        placements.append((shape,tr))
    return placements, np.array(circles)


def grain_view(scene, prescription):
    """Aim the calibrated Fallen Quartz probe at the sunlit rim of a deposit."""
    pattern = r'name = "persp"\ntype = "vxCamera"[^}]+}'
    lenses = re.findall(pattern, prescription)
    if len(lenses) != 1 or 'lensModel = "probe"' not in lenses[0]:
        raise ValueError("Expected the probe camera exported by vxr_specialty_test")
    view, count = re.subn(pattern, lambda _: lenses[0], scene)
    grain = re.search(r'name = "grain684"[^}]*?transform = \[(.*?)\]', view)
    if count != 1 or not grain or 'shader = "milkyQuartz"' not in grain[0]:
        raise ValueError("Missing Sun Court camera or quartz grain684")
    tr = np.fromstring(grain[1], sep=" ").reshape(4, 4)
    # The local Y axis carries the grain scale and follows the support normal.
    target = tr[3, :3] + .22*tr[1, :3]
    axis = np.array([.05, -.84, .55])
    focus = re.search(r'focusDistance = (\S+)', lenses[0])
    if not focus or not (0 < float(focus[1]) < np.inf):
        raise ValueError("Expected a positive, finite probe focus distance")
    distance = float(focus[1])
    eye = target - distance*axis/np.linalg.norm(axis)
    return camera(view, eye, target, target)


def build(directory, view="bank", rgb=False, probe_camera=None):
    """Share textures, the scanned bronze, gravel and packed mineral data."""
    directory = Path(directory)
    models = write_prototypes(directory)
    placements, circles = fragments(models)
    blocks = (OUT / "fallen-quartz.vx").read_text().split("\nnode\n")
    kept = [blocks[0]]
    for block in blocks[1:]:
        if block.startswith('{\nname = "stone'):
            tr = np.fromstring(re.search(r'transform = \[(.*?)\]',block)[1],sep=' ').reshape(4,4)
            x, _, z = tr[3,:3]
            # Each source stone fits within one local unit of the origin.
            radius = np.linalg.norm(tr[:3,:3],axis=1).max()
            if np.any(np.hypot(circles[:,0]-x,circles[:,1]-z) <= circles[:,2]+radius):
                continue
        kept.append(block)
    scene = "\nnode\n".join(kept)
    if probe_camera is not None:
        scene = grain_view(scene, probe_camera.read_text())
        view = "grain"
    else:
        eye, target = VIEWS[view]
        scene = camera(scene, eye, target, (-3.25,1.48,1.19))
    asset = r'((?:filePath|imagePath|lensFile|albedoMap|roughnessMap) = ")([^"]+)"'
    scene = re.sub(asset, lambda m: m[1] + os.path.relpath(OUT/m[2],directory) + '"', scene)
    if rgb:
        scene = scene.replace("spectralTransport = 1", "spectralTransport = 0")
    scene += "\nnode\n" + (OUT / "heat.vx").read_text().rsplit("\nnode\n",1)[1]
    for i,(filename,_,_) in enumerate(models):
        scene += node(f"spall{i}", "Geometry", prototype=1, filePath=filename, transform=IDENTITY,
                      shader="cement", color=(102,102,98), smoothAngle=22)
    for i,(shape,tr) in enumerate(placements):
        scene += node(f"slab{i}", "Instance", source=f"spall{shape}", shader="cement",
                      color=(113,109,100), transform=" ".join(f"{v:.17g}" for v in tr.ravel()))
    output = directory / ("scree-" + view + ("-rgb" if rgb else "") + ".vx")
    output.write_text(scene)
    print(f"{output}: {len(placements)} spalls, {len(blocks)-len(kept)} covered pebbles removed")
    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("build/sun-court"))
    views = parser.add_mutually_exclusive_group()
    views.add_argument("--view", choices=VIEWS, default="bank")
    views.add_argument("--probe-camera", type=Path, help="Use the exported fallen-quartz-probe.vx optics on grain684")
    parser.add_argument("--rgb", action="store_true", help="Use fixed-index air at 550 nm for previews")
    args = parser.parse_args()
    build(args.out, args.view, args.rgb, args.probe_camera)
