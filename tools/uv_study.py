"""Generate an original UV-mapped ceramic vessel and two PPM map inputs."""
from pathlib import Path
import numpy as np

root = Path("images/uv")
root.mkdir(parents=True, exist_ok=True)


def maps():
    v, u = np.mgrid[:1024, :2048]
    u, v = (u+.5)/2048, 1-(v+.5)/1024
    wave = np.sin(24*np.pi*u)
    line = np.abs(np.sin(12*np.pi*v+1.8*wave))
    band = np.minimum(abs(v-.18), abs(v-.77))
    gilt = (band < .009) | (abs(band-.045) < .004) | ((line < .11) & (v>.23) & (v<.72))
    blue = np.where((line > .11) & (wave > 0) & (v>.23) & (v<.72), 1, 0)
    pigment = np.where(blue[...,None], [22,111,129], [16,48,72])
    pigment = np.where(gilt[...,None], [242,177,86], pigment)
    glaze = np.where(gilt, 72, np.where(blue, 135, 42))
    for name, data in (("pigment", pigment), ("glaze", np.repeat(glaze[...,None],3,axis=2))):
        (root/f"{name}.ppm").write_bytes(b"P6\n2048 1024\n255\n"+data.astype('uint8').tobytes())


def vessel():
    # Duplicate the meridian so no triangle interpolates across the wrap.
    profile = [(0.01,0),(.75,0),(.81,.04),(.81,.12),(.74,.17)]
    for t in np.linspace(0,1,81):
        profile.append((.74+.88*np.sin(np.pi*t)**1.3-.29*t, .18+2.64*t))
    profile += [(.45,3.08),(.56,3.2),(.56,3.26),(.45,3.26),(.38,3.1),
                (.38,2.8),(.45,2.6),(.01,2.5)]
    n = 192
    with (root/"vessel.ply").open("w") as file:
        file.write(f"""ply
format ascii 1.0
element vertex {len(profile)*(n+1)}
property double x
property double y
property double z
property double texture_u
property double texture_v
element face {2*n*(len(profile)-1)}
property list uchar int vertex_indices
end_header
""")
        for r,y in profile:
            for i in range(n+1):
                theta = (i%n)*2*np.pi/n
                print(r*np.cos(theta), y, r*np.sin(theta), i/n, y/3.26, file=file)
        for j in range(len(profile)-1):
            for i in range(n):
                a = j*(n+1)+i
                b = a+n+1
                print(3,a,b,b+1,file=file)
                print(3,a,b+1,a+1,file=file)


def scenes():
    base = Path('scenes/ms_metals_1.vx').read_text().split('name = "jade"')[0]
    garden = Path('scenes/garden_multiple.vx').read_text()
    scene = base + 'name = "sky"' + garden.split('name = "sky"')[1].split('node\n{\nname = "miniature"')[0]
    scene = scene.replace("2.86 -6.85", "3.68 -6.85").replace("focalLength = 3.35", "focalLength = 2.62")
    scene = scene.replace('../../../HDRI/', '../../../../HDRI/')
    scene += """
node
{
name = "ceramic"
type = "vxShader"
active = "true"
    brdf = "ggx"
    roughness = 0.32
    ior = 1.52
    multipleScattering = 1
    MAPS
}

node
{
name = "vessel"
type = "vxGeometry"
active = "true"
    filePath = "vessel.ply"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1]
    smoothAngle = 42
    shader = "ceramic"
    color = 255 255 255
}
"""
    with (root/"study.queue").open("w") as queue:
        for name, inputs in [('plain',''), ('pigment','albedoMap = "pigment.ppm"'),
                             ('glazed','albedoMap = "pigment.ppm"\n    roughnessMap = "glaze.ppm"')]:
            (root/f"{name}.vx").write_text(scene.replace("MAPS",inputs))
            queue.write(f"{root}/{name}.vx --seed 4242 --samples 96 --out uv/{name}.png --stats-out {root}/{name}.json\n")


if __name__ == "__main__":
    maps()
    vessel()
    scenes()
