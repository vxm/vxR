"""Rebuild the Sun Court studies. Dimensions are in metres, Y up."""
from math import cos, radians, sin, sqrt

import numpy as np

from garden_tiger import camera
from instance_garden import HEADER, ROOT, node

OUT = ROOT / "scenes/brutalist"
SKY = "../../../../HDRI/kloofendal_48d_partly_cloudy_puresky_8k.exr"


def dunes(x, z, gusts=False):
    """Shape windward banks, lee hollows and smaller curved ripple trains."""
    def bank(cx, cz, sx, sz, skew=0):
        return np.exp(-((x-cx + skew*(z-cz))/sx)**2 - ((z-cz)/sz)**2)

    h = (.12 + .095*np.sin(.74*x + .48*z + .68*np.cos(.52*z))
         + .10*np.sin(.89*z - .57*x) + .055*np.sin(1.27*x - .91*z + np.cos(x*.8))
         + .29*bank(-2.26, 1.75, 1.03, .92, .53) - .09*bank(-.33, 1.65, .94, .72, -.17)
         + .85*bank(-1.65, 2.6, 2.55, 2.7, .37) + .56*bank(-4.7, .3, 1.8, 3.8, -.45)
         + .77*bank(4.8, 4.1, 2.3, 2.2, .72) + .53*bank(1.6, -2.4, 2.4, 1.5, -.74)
         + .93*bank(7.5, 10, 2.9, 25, .02) + 1.35*bank(-5.5, 12, 2.7, 4.8, .48)
         + 1.8*bank(-.8, 24, 4, 3.6, -.57) + 2.5*bank(1, 34, 10, 4.8))
    phase = (10.6*x + 5.5*z + 2.3*np.sin(1.3*z + .6*x)
             + .6*np.sin(2.91*z + .45*np.cos(3.7*x)) + .45*np.cos(2*x - 2.1*z)
             + 3*np.sin(.74*x - .22*z) + 1.5*np.cos(.7*z))
    modulation = .014 + .008*np.sin(x + .88*z) + .004*np.cos(1.9*x - 1.2*z)
    if gusts:
        # Two overlapping trains leave broken crests where the wind turns.
        # Keep the terrain at the statue and under the staircase unchanged.
        fade = np.clip(-z/2, 0, 1)
        fade = fade*fade*(3-2*fade)
        bend = np.sin(.9*x + .31*z + np.sin(1.9*z)) + .5*np.sin(1.8*z - .7*x)
        phase += fade*(2.6*bend + .4*np.cos(3.1*z - x))
        cross = 14.8*x - 3.4*z - 2*bend + 1.2*np.sin(2.6*z + .8*x)
        shift = fade*(.5 + .37*np.sin(.93*x - 1.4*z + bend) + .12*np.sin(2.2*x + z))
        modulation *= 1-shift
        h += shift*(.019*np.sin(cross) + .004*np.sin(2*cross))
        h += fade*(.08*bend + .027*np.sin(3*x + 1.7*z + bend))
    return h + modulation*(np.sin(phase) + .15*np.sin(2*phase - .6))


def ground(gusts=False):
    x, z = np.meshgrid(np.linspace(-15, 15, 481), np.linspace(-10, 40, 801))
    height = dunes(x, z, gusts)
    write_ground(OUT / ("gusts.vxh" if gusts else "drifts.vxh"), height, x[0,1] - x[0,0])


def write_ground(path, height, spacing):
    # Redistribute material between steep neighbours without adding or
    # removing sand. This relaxation is a modelling aid for dry slopes.
    limit = np.tan(np.deg2rad(33)) * spacing
    for _ in range(24):
        change = np.zeros_like(height)
        for step in (1, -1):
            h = height[::step, ::step]
            delta = change[::step, ::step]
            dz = h[1:,:-1] - h[:-1,:-1]
            dx = h[:-1,1:] - h[:-1,:-1]
            slope = np.hypot(dz, dx)
            rate = .11 * np.maximum(slope-limit, 0) / np.maximum(slope, limit)
            dz *= rate
            dx *= rate
            delta[:-1,:-1] += dx + dz
            delta[1:,:-1] -= dz
            delta[:-1,1:] -= dx
        height += change
    with path.open("wb") as out:
        out.write(f"VXH1 {height.shape[1]} {height.shape[0]}\n".encode("ascii"))
        out.write(height.astype("<f8").tobytes())


def formwork():
    """Tile of cast faces with plugs, board joints, runoff and aggregate."""
    width, height = 1024, 512
    u, v = np.meshgrid((np.arange(width)+.5)/width, (np.arange(height)+.5)/height)
    rng = np.random.default_rng(331)

    def noise(nx, ny):
        a = rng.normal(size=(ny, nx))
        i, j = (nx*u).astype(int), (ny*v).astype(int)
        fx, fy = nx*u-i, ny*v-j
        row = lambda k: (1-fx)*a[k, i] + fx*a[k, (i+1) % nx]
        return (1-fy)*row(j) + fy*row((j+1) % ny)

    tone = (206 + 6*noise(13, 7) + 7*noise(44, 23) + 6*noise(125, 64)
            + 7*noise(260, 8) + 4*noise(89, 5) + 10*rng.normal(size=u.shape))
    tone += rng.normal(0, 6, (4,4))[(v*4).astype(int), (u*4).astype(int)]
    tone -= 63 * (rng.random(u.shape) < .028)
    # Four 2.4 m by 1.2 m forms in each direction, with six tie plugs per form.
    dx, dy = abs((u*4+.5) % 1-.5)*2.4, abs((v*4+.5) % 1-.5)*1.2
    tone -= 77*np.exp(-(np.minimum(dx, dy)/.012)**2)
    tone -= 22*np.exp(-(dy/.06)**2) * np.clip(noise(240, 4)+.4, 0, 1)
    radius = np.hypot((u*12) % 1-.5, ((v*8) % 1-.5)*.75)*.8
    tone -= 94 * (radius < .027)
    tone -= 28 * (radius < .018)
    texels = np.repeat(np.clip(tone, 25, 252).astype(np.uint8)[:, :, None], 3, axis=2)
    with (OUT / "cast.ppm").open("wb") as f:
        f.write(f"P6\n{width} {height}\n255\n".encode("ascii"))
        f.write(texels.tobytes())


class Concrete:
    def __init__(self):
        self.vertices, self.faces = [], []

    def face(self, points, axes):
        start = len(self.vertices)
        for p in points:
            self.vertices.append((*p, p[axes[0]]/9.6, p[axes[1]]/4.8))
        for i in range(1, len(points)-1):
            self.faces.append((start, start+i, start+i+1))

    def tread(self, x0, x1, top, near, far):
        # A small cast chamfer at the leading edge catches grazing light.
        profile = [(-1, near), (top-.016, near), (top, near+.016), (top, far), (-1, far)]
        left = [(x0,y,z) for y,z in profile]
        right = [(x1,y,z) for y,z in profile]
        self.face(left[::-1], (2,1))
        self.face(right, (2,1))
        for i in range(len(profile)):
            j = (i+1) % len(profile)
            self.face([left[i], left[j], right[j], right[i]], (0,2 if i in (1,2,4) else 1))

    def box(self, x0, x1, y0, y1, z0, z1):
        assert x1 > x0 and y1 > y0 and z1 > z0
        points = [(x,y,z) for z in (z0,z1) for x,y in ((x0,y0), (x1,y0), (x1,y1), (x0,y1))]
        # Split the corners so board dimensions stay fixed on perpendicular faces.
        for indices, axes in [((3,2,1,0), (0,1)), ((4,5,6,7), (0,1)),
                              ((0,1,5,4), (0,2)), ((7,6,2,3), (0,2)),
                              ((0,4,7,3), (2,1)), ((1,2,6,5), (2,1))]:
            self.face([points[i] for i in indices], axes)

    def write(self, name, color, directory=None):
        with ((directory or OUT) / (name + ".ply")).open("w") as f:
            f.write(f"ply\nformat ascii 1.0\nelement vertex {len(self.vertices)}\n")
            f.write("property double x\nproperty double y\nproperty double z\nproperty double u\nproperty double v\n")
            f.write(f"element face {len(self.faces)}\nproperty list uchar uint vertex_indices\nend_header\n")
            for p in self.vertices:
                f.write("%.6f %.6f %.6f %.8f %.8f\n" % p)
            for face in self.faces:
                f.write("3 %d %d %d\n" % face)
        return node(name, "Geometry", filePath=name+".ply", shader="cement", color=color)


def hall(concrete=Concrete):
    shell, fins, stairs = concrete(), concrete(), concrete()
    # The stair rises to the upper gallery. Sand can bury any number of treads.
    z = 2.1
    for step in range(32):
        tread = 1.7 if step == 15 else .39
        stairs.tread(1.0, 7.6, (step+1)*.17, z, z+tread)
        z += tread
    shell.box(1, 8, -1, 5.44, z, 32)
    shell.box(7.6, 8.45, -1, 13.8, -9, 34)
    for i in range(8):
        p = -4 + i*4.8
        fins.box(6.68, 7.6, -1, 13.8, p, p+.46)
    shell.box(4.8, 7.6, 10.7, 11.65, -9, 34)
    # A deep overhang on the opposite side, broken at the first light well.
    for i in range(9):
        p = -7 + i*4.7
        fins.box(-9.8, -5.7, -1, 9.5, p, p+.84)
    shell.box(-10.6, -9.8, -1, 2.05, -7, 33)
    shell.box(-9.8, -5.3, 5.1, 10.7, -10, -5.7)
    shell.box(-12, -5.3, 5.1, 6.2, 2.4, 34)
    shell.box(-11.5, -5.7, 8.7, 10.5, 2.4, 34)
    for i in range(3,12):
        p = -7 + i*3.2
        fins.box(-6.16, -5.3, 6.2, 8.7, p, p+.34)
    # Large, offset roof slots and a transverse pedestrian bridge.
    for p, width in [(-7.8, 3.85), (6.6, 1.3), (12.6, .74), (16, .74), (25, 4.6)]:
        shell.box(-8.1, 7.6, 9.42, 10.72, p, p+width)
    shell.box(-5.7, 1, 4.68, 5.44, 18.4, 22.2)
    fins.box(-5.7, 1, 5.44, 6.56, 18.4, 18.66)
    shell.box(-10, -3.2, -1, 12, 26, 33)
    fins.box(-2.95, 8, -1, 9.5, 31, 33)
    return (shell.write("gallery", (102,102,98)) + fins.write("piers", (82,83,82))
            + stairs.write("stair", (121,117,107)))


def sculpture():
    # The scan spans Y=0.056176..3.911161. Put its mid-height in the drift.
    x, z = -1.6, 2.5
    s, turn = 2.08, radians(-183)
    a, b = s*cos(turn), s*sin(turn)
    y = float(dunes(x,z)) - s*1.9836685
    placement = f"{a} 0 {-b} 0 0 {s} 0 0 {b} 0 {a} 0 {x} {y} {z} 1"
    return node("venus", "Geometry", filePath="../garden/venus.ply", shader="copper",
                transform=placement, smoothAngle=55, color=(37,61,51))


def materials(aged):
    return (node("cement", "Shader", brdf="ggx", ior=1.47, roughness=.76, diffuseSigma=.39,
                 multipleScattering=1, roughnessVariation=.1, roughnessScale=.26,
                 albedoMap="cast.ppm", textureFilter="anisotropic",
                 albedoVariation=.22, albedoColor=(34,36,35), albedoScale=.61, albedoOctaves=6,
                 albedoSeed=62, bumpStrength=.045, bumpScale=.042, bumpSeed=52)
            + node("copper", "Shader", brdf="ggx", conductor="copper", metallic=.82, roughness=.33,
                   multipleScattering=1, roughnessVariation=.16, roughnessScale=.085,
                   roughnessSeed=29, bumpStrength=.034, bumpScale=.016, bumpSeed=71,
                   curvatureStrength=.72, curvatureVariation=.67, curvatureScale=.054,
                   albedoScale=.089, albedoSeed=84, curvatureRoughness=.26,
                   curvatureMetallic=.42, cavityColor=(18,42,33))
            + node("quartz", "Shader", brdf="ggx", ior=1.54, roughness=.48,
                   multipleScattering=1, diffuseSigma=.38, sandGrainSize=.0021,
                   sandQuartzFraction=.2, sandRelief=.34, sandSeed=319, albedoVariation=.21,
                   albedoScale=.49, albedoSeed=213, albedoColor=aged))


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    ground()
    ground(gusts=True)
    formwork()

    # Match linear luminance for the two pigment inputs of the control.
    def neutral(rgb):
        y = sum(c*w for c,w in zip(rgb, (.2126729, .7151522, .0721750)))
        return (y, y, y)

    sand, aged = (161,98,33), (138,75,25)
    common = (hall() + sculpture()
              + node("sky", "Image", imagePath=SKY, gain=0, gamma=1))

    def terrain(gray, field):
        return (materials(neutral(aged) if gray else aged)
                + node("sand", "HeightField", filePath=field, size=(30,50), heightScale=1,
                       transform="1 0 0 0 0 1 0 0 0 0 1 0 0 0 15 1",
                       shader="quartz", color=neutral(sand) if gray else sand))

    def view(name, eye, target, width, yaw, depth=10, gray=False, field="drifts.vxh"):
        # The camera focuses on a plane perpendicular to its axis. Use the
        # depth of the face, even when it is off centre in the composition.
        axis = tuple(t-e for t,e in zip(target, eye))
        distance = sqrt(sum(d*d for d in axis))
        focus = sum((f-e)*d for f,e,d in zip((-1.25, 4.6, 1.8), eye, axis)) / distance
        lens = camera(eye, target, 2.58, 0, focus=focus).replace('    thinLens = 1', f"""    pixelFilter = "box"
    lensModel = "spherical"
    lensFile = "../../data/lenses/garden-44i.lens"
    lensMmPerUnit = 1000
    sensorWidthMM = {width}
    stopDiameterMM = 3
    stopZMM = 5.54
    apertureBlades = 7
    bladeRotation = 12
    bladeCurvature = 0.8
    sensorGain = 385""")
        scene = (HEADER + node("time", "Clock", start=0, end=1, step=1, stableSamples=1)
                 + node("settings", "RenderSettings", resolution=(640,360), pixelSamples=64,
                        rayDepth=depth, giMultiplier=1, numThreads=2)
                 + lens + terrain(gray, field) + common
                 + node("sunlight", "Dome", imageNode="sky", lightImageNode="sky",
                        radius=1000, intensity=1, yaw=yaw, lightClamp=0))
        (OUT / (name + ".vx")).write_text(scene)

    composition = ((-4.58, 2.16, -12.3), (1.62, 2.85, 3.4), 51, 198)
    view("court", *composition)
    view("direct", *composition, depth=0)
    view("neutral", *composition, gray=True)
    view("gusts", *composition, field="gusts.vxh")
    view("steps", (5.25, 2.26, -9.45), (.43, 3.2, 3.2), 51, 187)
    view("passage", (-4.8, 1.7, -8.85), (.57, 2.87, 3.6), 48, 209)
    view("atrium", (-3.65, 2.65, -14.4), (1.5, 3.5, 3.6), 52, 144)


if __name__ == "__main__":
    main()
