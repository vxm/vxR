"""Build warmth and stress variants of the painted Garden dolly.

The source scene stays unchanged. Variants keep its camera, clock and
relative asset paths, add unused Garden meshes plus instances, and light
the set with incandescent area and spot sources.
"""
from math import cos, radians, sin
from pathlib import Path
from random import Random

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "images/filter/stable_dolly.vx"
OUT = ROOT / "images/filter"
GROUND = -0.7


def node(name, kind, **attrs):
    def value(v):
        if isinstance(v, str):
            return f'"{v}"'
        if isinstance(v, tuple):
            return " ".join(map(str, v))
        return str(v)

    body = [f'name = "{name}"', f'type = "vx{kind}"', 'active = "true"']
    for key, item in attrs.items():
        text = f"[{item}]" if key == "transform" else value(item)
        body.append(f"    {key} = {text}")
    return "\nnode\n{\n" + "\n".join(body) + "\n}\n"


def yaw_matrix(scale, yaw, x, y, z):
    c, s = scale * cos(radians(yaw)), scale * sin(radians(yaw))
    return f"{c} 0 {-s} 0 0 {scale} 0 0 {s} 0 {c} 0 {x} {y} {z} 1"


def extras():
    pieces = [
        node("warm_cup", "Geometry", filePath="../../scenes/garden/cup.ply",
             transform=yaw_matrix(1.15, 28, 1.62, GROUND, -3.18),
             shader="stoneware", color=(168, 92, 54), smoothAngle=48),
        node("warm_pomegranate", "Geometry", filePath="../../scenes/garden/pomegranate.ply",
             transform=yaw_matrix(0.92, -18, 1.18, GROUND, -3.34),
             shader="bisque", color=(148, 42, 36), smoothAngle=42),
        node("warm_bud", "Geometry", filePath="../../scenes/garden/bud.ply",
             transform=yaw_matrix(0.78, 64, -1.72, GROUND, -3.22),
             shader="jade", color=(46, 92, 78), smoothAngle=40),
        node("warm_sprig", "Geometry", filePath="../../scenes/garden/sprig.ply",
             transform=yaw_matrix(0.70, 12, -1.48, GROUND, -3.05),
             shader="leaf", color=(28, 46, 18), smoothAngle=36),
        node("warm_finial", "Geometry", filePath="../../scenes/garden/finial.ply",
             transform=yaw_matrix(0.42, -40, 2.28, GROUND, -2.18),
             shader="sun", color=(186, 142, 62), smoothAngle=50),
        node("cup_proto", "Geometry", prototype=1,
             filePath="../../scenes/garden/cup.ply",
             shader="stoneware", color=(154, 118, 86), smoothAngle=48),
        node("bud_proto", "Geometry", prototype=1,
             filePath="../../scenes/garden/bud.ply",
             shader="jade", color=(52, 88, 74), smoothAngle=40),
        node("lamp_proto", "Geometry", prototype=1,
             filePath="../../scenes/garden/oil_lamp.ply",
             shader="lapis", color=(92, 28, 18), smoothAngle=48),
    ]
    rng = Random(271828)
    spots = []
    for i in range(180):
        x = rng.uniform(-2.55, 2.55)
        z = rng.uniform(-3.42, -2.55)
        if abs(x) < 0.55 and z > -2.95:
            continue
        spots.append((x, z, rng.uniform(0.16, 0.28), rng.uniform(0, 360)))
    for i, (x, z, scale, yaw) in enumerate(spots[:80]):
        pieces.append(node(f"cup_{i:03d}", "Instance", source="cup_proto",
                           transform=yaw_matrix(scale, yaw, x, GROUND, z),
                           color=(140 + i % 40, 96, 70)))
    for i, (x, z, scale, yaw) in enumerate(spots[80:140]):
        pieces.append(node(f"bud_{i:03d}", "Instance", source="bud_proto",
                           transform=yaw_matrix(scale * 0.85, yaw, x, GROUND, z)))
    for i, (scale, yaw, x, z, pigment) in enumerate((
        (0.55, 24, -2.18, -2.48, (92, 28, 18)),
        (0.48, -70, 2.05, -2.36, (48, 62, 88)),
        (0.38, 110, 0.92, -3.38, (120, 78, 32)),
    )):
        pieces.append(node(f"lamp_copy_{i}", "Instance", source="lamp_proto",
                           transform=yaw_matrix(scale, yaw, x, GROUND, z),
                           color=pigment))
    return "".join(pieces)


def lights(kind):
    white = (255, 255, 255)
    if kind == "dim":
        return "".join([
            node("warm_key", "AreaLight",
                 transform="1 0 0 0 0 1 0 0 0 0 1 0 2.8 3.4 -6.4 1",
                 intensity=0.55, color=white, temperature=2200,
                 minX=-1.6, maxX=1.6, minY=-1.1, maxY=1.1,
                 samples=4, castShadows="true"),
        ])
    if kind == "strong":
        return "".join([
            node("warm_key", "AreaLight",
                 transform="1 0 0 0 0 1 0 0 0 0 1 0 2.8 3.4 -6.4 1",
                 intensity=3.4, color=white, temperature=2700,
                 minX=-1.8, maxX=1.8, minY=-1.2, maxY=1.2,
                 samples=4, castShadows="true"),
        ])
    if kind == "halogen":
        return "".join([
            node("warm_key", "AreaLight",
                 transform="0.92 0 0.38 0 0 1 0 0 -0.38 0 0.92 0 2.4 3.6 -6.1 1",
                 intensity=2.6, color=white, temperature=3200,
                 minX=-1.5, maxX=1.5, minY=-1.0, maxY=1.0,
                 samples=4, castShadows="true"),
        ])
    if kind == "mixed":
        return "".join([
            node("warm_key", "AreaLight",
                 transform="1 0 0 0 0 1 0 0 0 0 1 0 3.1 3.5 -6.2 1",
                 intensity=2.4, color=(255, 214, 170), temperature=2700,
                 minX=-1.7, maxX=1.7, minY=-1.1, maxY=1.1,
                 samples=4, castShadows="true"),
            node("cool_fill", "AreaLight",
                 transform="1 0 0 0 0 1 0 0 0 0 1 0 -3.2 2.8 -6.8 1",
                 intensity=1.1, color=(186, 214, 255), temperature=6500,
                 minX=-1.4, maxX=1.4, minY=-0.9, maxY=0.9,
                 samples=4, castShadows="true"),
            node("ember_rim", "AreaLight",
                 transform="1 0 0 0 0 0.72 0.69 0 0 -0.69 0.72 0 0.2 2.6 1.8 1",
                 intensity=1.6, color=(255, 148, 92), temperature=2400,
                 minX=-1.2, maxX=1.2, minY=-0.6, maxY=0.6,
                 samples=4, castShadows="true"),
        ])
    if kind == "spots":
        return "".join([
            node("warm_spot", "SpotLight",
                 transform="1 0 0 0 0 1 0 0 0 0 1 0 1.6 4.1 -7.2 1",
                 orientation=( -0.18, -0.62, 0.76),
                 minAngle=16, maxAngle=28, intensity=4.2,
                 color=white, temperature=2700, castShadows="true"),
            node("candle_spot", "SpotLight",
                 transform="1 0 0 0 0 1 0 0 0 0 1 0 -2.1 3.6 -6.6 1",
                 orientation=(0.28, -0.58, 0.76),
                 minAngle=14, maxAngle=26, intensity=2.8,
                 color=white, temperature=2200, castShadows="true"),
            node("fill_area", "AreaLight",
                 transform="1 0 0 0 0 1 0 0 0 0 1 0 -0.4 3.2 -7.4 1",
                 intensity=0.7, color=white, temperature=3000,
                 minX=-2.2, maxX=2.2, minY=-1.0, maxY=1.0,
                 samples=4, castShadows="true"),
        ])
    raise ValueError(kind)


def build(kind):
    text = SOURCE.read_text()
    text = text.replace("    intensity = 0.78\n", "    intensity = 0.16\n", 1)
    if "intensity = 0.16" not in text:
        raise ValueError("Could not lower the Garden dome intensity")
    path = OUT / f"warmth_{kind}.vx"
    path.write_text(text + extras() + lights(kind))
    return path


def main():
    if not SOURCE.exists():
        raise SystemExit(f"missing {SOURCE}")
    for kind in ("dim", "strong", "halogen", "mixed", "spots"):
        print(build(kind))


if __name__ == "__main__":
    main()
