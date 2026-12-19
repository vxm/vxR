"""Generate matched Garden Antiquities scenes with a finely inlaid floor."""
from pathlib import Path
import numpy as np

out = Path("images/filter")
out.mkdir(parents=True, exist_ok=True)
z,x = (np.mgrid[:1024,:1024]+.5)/1024
# Interlocking bands of two frequencies run along the floor and across it.
band = np.cos(4*np.pi*x)*np.cos(4*np.pi*z)
warp = np.cos(2*np.pi*(106*x+.3*np.sin(8*np.pi*z)))
weft = np.cos(2*np.pi*(106*z+.3*np.sin(8*np.pi*x)))
line = np.where(band > 0, warp, weft)
inlay = line > .45
color = np.where(inlay[...,None], [219,164,99], [56,98,108])
rough = np.where(inlay, 103, 43)
for name, values in (("slate",color), ("finish",np.repeat(rough[...,None],3,axis=2))):
    (out/f"{name}.ppm").write_bytes(b"P6\n1024 1024\n255\n"+values.astype("uint8").tobytes())

base = Path("scenes/garden_multiple.vx").read_text()
for key in ("filePath", "densityFile", "imagePath"):
    base = base.replace(f'{key} = "', f'{key} = "../../scenes/')
base = base.replace("color = 3 11 14\n", "color = 12 33 39\n")
jobs = []
for mode in ("bilinear", "trilinear", "anisotropic"):
    scene = base.replace('name = "slate"\ntype = "vxShader"\nactive = "true"', f'''name = "slate"
type = "vxShader"
active = "true"
    textureFilter = "{mode}"
    albedoMap = "slate.ppm"
    roughnessMap = "finish.ppm"''')
    assert scene.count("textureFilter") == 1
    (out/f"{mode}.vx").write_text(scene)
    jobs.append(f"{out}/{mode}.vx --split-glass --seed 271828 --samples 192 --out filter/{mode}.png --stats-out {out}/{mode}.json")
(out/"garden.queue").write_text("\n".join(jobs)+"\n")
