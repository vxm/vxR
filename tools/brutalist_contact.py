"""Optional Sun Court study of recessed form ties and sand deposited on treads."""
import os
import re

import numpy as np

import brutalist as base
from brutalist_weather import concrete_maps, field

OUT = base.ROOT / "images/brutalist/contact"


def panels(lo, hi, pitch):
    """Tile a wall between form seams, absorbing slivers into the end panels."""
    centers = np.arange(np.ceil((lo+.12)/pitch-.5), (hi-.12)/pitch-.5)*pitch + pitch/2
    if not len(centers):
        return []
    limits = [lo, *(centers[:-1]+pitch/2), hi]
    return list(zip(limits, limits[1:], centers))


class CastWall(base.Concrete):
    def __init__(self):
        super().__init__()
        self.rng = np.random.default_rng(432)
        self.sockets = 0

    def face(self, points, axes):
        # Only the vertical faces of the large pours take through-ties.
        if axes[1] != 1 or len(points) != 4:
            return super().face(points, axes)
        a, b, _, d = np.array(points, dtype=np.float64)
        normal = np.cross(b-a, d-a)
        axis = axes[0]
        normal_axis = 2-axis
        if abs(normal[normal_axis]) < 1 or np.count_nonzero(normal) != 1:
            return super().face(points, axes)
        normal /= np.linalg.norm(normal)
        if not (normal[0] < 0 or normal[2] < 0):
            return super().face(points, axes)
        us, vs = np.array(points)[:, axes].T
        across = panels(us.min(), us.max(), .8)
        up = panels(vs.min(), vs.max(), .6)
        if not across or not up:
            return super().face(points, axes)
        # In (x,y) the front faces +Z. In (z,y) it faces -X.
        flip = axis == 0
        angles = np.arange(16)*np.pi/8 - 3*np.pi/4
        circle = np.stack((np.cos(angles), np.sin(angles)), axis=1)
        for left, right, u in across:
            for bottom, top, v in up:
                corners = np.array([(left,bottom),(right,bottom),(right,top),(left,top)])
                border = np.concatenate([np.linspace(p,q,4,endpoint=False)
                                         for p,q in zip(corners,np.roll(corners,-1,axis=0))])
                # Some holes are grouted flush, with a shallow ring left by the plug.
                depth = self.rng.uniform(.017,.037) if self.rng.random() < .84 else .003
                r = self.rng.uniform(.025,.031)
                center = np.array([u,v]) + self.rng.uniform(-.005,.005,2)
                levels = [(border, 0), (center+circle*(r+.005), 0),
                          (center+circle*r, min(.004, depth/2)), (center+circle*(r-.004), depth)]
                previous = None
                for uv, inset in levels:
                    ring = []
                    for s,t in uv:
                        p = a - normal*inset
                        p[axis], p[1] = s,t
                        ring.append(len(self.vertices))
                        self.vertices.append((*p, s/9.6, t/4.8))
                    if flip:
                        ring.reverse()
                    if previous is not None:
                        for i in range(16):
                            j = (i+1) % 16
                            self.faces.extend([(previous[i], previous[j], ring[j]),
                                               (previous[i], ring[j], ring[i])])
                    previous = ring
                for i in range(1,15):
                    self.faces.append((ring[0], ring[i], ring[i+1]))
                self.sockets += 1

    def write(self, name, color):
        if name != "gallery":
            return ""
        print(f'{self.sockets} recessed ties, {len(self.faces)} triangles')
        return super().write("tie-wall", color, OUT)


def pockets():
    # Start behind the deepest chip and terminate inside the next solid riser.
    # The three free edges pass just under the concrete. The original bed and
    # the new tongues intersect, so rays see whichever surface they reach first.
    rng = np.random.default_rng(94)
    result = ""
    for step, cx, width, rise in [(4, 3.12, .62, .063), (5, 3.73, .48, .047),
                                  (7, 4.47, .89, .073)]:
        u, v = np.meshgrid(np.linspace(-1.8,1.8,361), np.linspace(0,.29,30))
        noise = field(rng, u.shape)
        nose = 2.1 + (step-1)*.39
        s = v/.29
        t = np.clip(s + .06*noise(24,3), 0, 1)
        bank = np.exp(-((u+.14*(1-s))/width)**2)
        height = (-.007 + rise*bank*t*t*(3-2*t) + .002*noise(62,6) + .003*noise(22,3))
        height = np.minimum(height, -.003+.58*np.minimum(1.8-abs(u), v))
        base.write_ground(OUT / f"pocket-{step}.vxh", height, .01)
        result += base.node(f"deposit_{step}", "HeightField", filePath=f"pocket-{step}.vxh",
                            size=(3.6,.29), shader="quartz", color=(161,98,33),
                            transform=f"1 0 0 0 0 1 0 0 0 0 1 0 {cx} {step*.17} {nose+.255} 1")
    return result


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    concrete_maps(OUT, plugs=False)
    base.hall(CastWall)
    source = (base.OUT / "weathered.vx").read_text()

    def asset(m):
        name = m[2]
        if name == "gallery.ply":
            name = "tie-wall.ply"
        elif name not in {"scoured.ppm", "scoured-rough.ppm"}:
            name = os.path.relpath(base.OUT / name, OUT)
        return m[1] + '"' + name + '"'

    scene = re.sub(r'((?:filePath|lensFile|albedoMap|roughnessMap|imagePath) = )"([^"]+)"', asset, source)
    (OUT / "settled.vx").write_text(scene + pockets())


if __name__ == "__main__":
    main()
