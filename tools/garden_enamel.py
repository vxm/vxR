"""Art-directed Garden filter variants. Run after garden_filter.py."""
from pathlib import Path
import numpy as np
import re

root = Path("images/filter")
z,x = (np.mgrid[:1024,:1024]+.5)/1024


def ppm(name, data):
    if data.ndim == 2:
        data = np.repeat(data[...,None],3,axis=2)
    (root/f"{name}.ppm").write_bytes(b"P6\n1024 1024\n255\n"+data.astype("uint8").tobytes())


# Painted waves and pinstripes around the orange stone.
phase = 2*np.pi*(7*z+.32*np.sin(24*np.pi*x))
rings = abs(z-.5)
edge = (abs(rings-.19)<.008) | (abs(rings-.215)<.004)
cream = edge | ((rings<.17) & (abs(np.cos(phase))<.19))
dark = ((rings<.17) & (np.sin(phase)<-.83)) | (abs(rings-.202)<.005)
ppm("ember", np.where(cream[...,None], [255,250,219],
                      np.where(dark[...,None], [113,99,119], [255,185,108])))
ppm("polish", np.where(cream, 116, np.where(dark, 55, 77)))
# Thin grain in the painted voxel faces.
grain = np.sin(2*np.pi*(14*x+.35*np.sin(6*np.pi*z)+.22*np.cos(12*np.pi*x)))
ppm("paint", 235+18*grain)
# Broad marquetry under the fine inlay makes the map legible at frame scale.
inlay = np.frombuffer((root/"slate.ppm").read_bytes().split(b"\n",3)[3],
                      dtype=np.uint8).reshape((1024,1024,3))
flower = np.cos(2*np.pi*x)+np.cos(2*np.pi*z)
border = abs(abs(flower)-.85)<.08
ppm("marquetry",np.where(border[...,None], [238,178,95],
                         np.where((abs(flower)>.85)[...,None], inlay, inlay*.62)))

import sys
sys.path.insert(0, str(Path("scenes/garden").resolve()))
from model import foliage
foliage(182, .89, foreground=root/"foreground.ply")
jobs = []
for mode in ("bilinear","trilinear","anisotropic"):
    scene = (root/f"{mode}.vx").read_text()
    scene = scene.replace("107 19 8","203 146 112").replace("253 202 123","253 242 225")
    scene = scene.replace("slate.ppm","marquetry.ppm").replace("12 33 39\n","32 61 66\n")
    def patch(name, before, after):
        global scene
        pos = scene.index(f'name = "{name}"')
        end = scene.index("}",pos)
        assert before in scene[pos:end]
        scene = scene[:pos]+scene[pos:end].replace(before,after)+scene[end:]
    patch("crystal", "radius = 0.435", "radius = 0.6525")
    patch("crystal", "-0.074000", "0.1435")
    for part in ("crystal", "crystal_mount", "crystal_wire", "stargazer_band"):
        patch(part, "-1.818 ", "-1.30 ")
        patch(part, "-1.012 1]", "-1.66 1]")
    # Scale about the contact point on the tiger's round seat.
    patch("tiger_snake","0.42924168912 0 0.66097423812 0 0 0.78812141904 0 0 -0.66097423812 0 0.42924168912 0 -2.38070293792 0.01328982544 0.69312002088",
          "0.472165858032 0 0.727071661932 0 0 0.866933560944 0 0 -0.727071661932 0 0.472165858032 0 -2.385573231712 0.014432286124 0.686232022968")
    # Turn about the seat, keeping the contact plane fixed on a taller riser.
    tiger = scene.split('name = "tiger_snake"')[1].split('}')[0]
    old = re.search(r'transform = \[(.*?)\]', tiger)[1]
    transform = np.fromstring(old, sep=" ").reshape(4,4)
    c,s = np.cos(.68),np.sin(.68)
    turn = np.array([[c,0,s],[0,1,0],[-s,0,c]])
    pivot = np.array([-2.332,0,.762])
    transform[:3,:3] = transform[:3,:3]@turn
    transform[3,:3] = (transform[3,:3]-pivot)@turn+pivot+[0,.36,0]
    patch("tiger_snake",old," ".join(map(str,transform.ravel())))
    scene += """
node
{
name = "foreground_leaves"
type = "vxGeometry"
active = "true"
    filePath = "foreground.ply"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1]
    color = 11 14 5
    shader = "leaf"
}

node
{
name = "tiger_riser"
type = "vxCylinder"
active = "true"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 -2.332 0.1818652174 0.762 1]
    radius = 0.668
    height = 0.36
    color = 12 15 14
    shader = "onyx"
    bevelRadius = 0.011
}
"""
    patch("oil_lamp", "5 22 62", "74 9 4")
    patch("vessel_copper", "2 15 18", "19 11 5")
    patch("vessel_patina", "2 25 24", "34 19 7")
    for tile, original, pigment in [
        ("tile200","8 23 33","24 20 16"),
        ("tile201","5 42 58","59 39 20"),
        ("tile211","8 23 33","17 15 13"),
        ("tile021","5 42 58","62 39 19"),
        ("tile011","8 23 33","29 23 17"),
    ]:
        patch(tile, original, pigment)
        for section in range(6):
            patch(f"{tile}_section{section}", "23 23 9 9 9 9 12 12 12 15 15",
                  "6 6 5 5 5 10 10 12 12 15 15")
    # Keep a single central lobe and the side cuts. Coarse terraces catch light.
    for tile, cells in (("tile200",22),("tile201",16),("tile211",12),
                        ("tile221",20),("tile021",18),("tile011",24)):
        pos = scene.index(f'name = "{tile}"')
        end = scene.index("}",pos)
        grid = scene[pos:end]
        grid = re.sub(r"resolution = [0-9]+", f"resolution = {cells}", grid)
        grid = re.sub(r"bevelRadius = [0-9.]+", f"bevelRadius = {.13*.764/cells}", grid)
        scene = scene[:pos]+grid+scene[end:]
        for i in (1,2,3):
            patch(f"{tile}_section{i}", 'active = "true"', 'active = "false"')
        patch(tile+"_section0","noiseRelief = 0.72","noiseRelief = 0.12")
        patch(tile+"_section0","orbitRelief = 0.72","orbitRelief = 0.32")
        patch(tile+"_section0","terraces = 28","terraces = 6")
    patch("wing0", "30 4 3", "247 2 1")
    patch("wing0", 'shader = "paint"', 'shader = "scarlet"')
    patch("moonstone", 'roughness = 0.34', f'''textureFilter = "{mode}"
    albedoMap = "ember.ppm"
    roughnessMap = "polish.ppm"
    roughness = 0.34''')
    scene += f"""
node
{{
name = "scarlet"
type = "vxShader"
active = "true"
    brdf = "ggx"
    textureFilter = "{mode}"
    albedoMap = "paint.ppm"
    roughness = 0.38
    bumpStrength = 0.012
    bumpScale = 0.022
}}
"""
    name = "enamel_"+mode
    (root/f"{name}.vx").write_text(scene)
    jobs.append(f"{root}/{name}.vx --split-glass --seed 271828 --samples 192 --out filter/{name}.png --stats-out {root}/{name}.json")
# Render the animation's opening frame first.
(root/"enamel.queue").write_text("\n".join(reversed(jobs))+"\n")


# Keep the dolly beside its inputs. Only the clock changes.
for name, count in (("dolly", 180), ("proof", 3)):
    shot = scene.replace("    end = 1\n    step = 1", f"""    end = {count}
    step = 1
    dollyStart = 0
    dollyEnd = 0.65""", 1)
    assert "dollyEnd" in shot
    (root/f"{name}.vx").write_text(shot)

# Separate file to prevent mixing sampling patterns on resume.
(root/"stable_dolly.vx").write_text((root/"dolly.vx").read_text().replace(
    "    dollyStart", "    stableSamples = 1\n    dollyStart", 1))
