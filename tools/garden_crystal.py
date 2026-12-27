"""Place the engraved crystal in the full Garden Silk scene. Run at repository root."""
from math import cos, sin, radians, pi
import os
import re

import numpy as np

import engrave_glass
from instance_garden import ROOT, node, IDENTITY
from garden_tiger import camera, set_camera, sculpture

SOURCE = ROOT / "images/tiger/garden-silk.vx"
OUT = ROOT / "images/garden_glass"


def replace_node(scene, name, replacement):
    pattern = r'\nnode\n\{\nname = "' + re.escape(name) + r'"\n[^}]*\}\n'
    scene, count = re.subn(pattern, replacement, scene)
    if count != 1:
        raise ValueError(f"Expected one {name} node, found {count}")
    return scene


def mesh(name, points, faces, material, color=(255, 255, 255), **kwargs):
    """Write a world-space sculpture with deterministic, welded edges."""
    path = OUT / (name + ".ply")
    with path.open("w") as f:
        f.write(f"ply\nformat ascii 1.0\nelement vertex {len(points)}\n"
                "property double x\nproperty double y\nproperty double z\n"
                f"element face {len(faces)}\nproperty list uchar int vertex_indices\nend_header\n")
        np.savetxt(f, points, fmt="%.17g")
        for a, b, c in faces:
            f.write(f"3 {a} {b} {c}\n")
    return node(name, "Geometry", filePath=path.name, shader=material, color=color,
                transform=IDENTITY, **kwargs)


def stone_mount():
    # A slim arched back plate, open above the glass to the real sky.
    points, faces = [], []
    outline = [(-.40, -.70), (.40, -.70)]
    for t in np.linspace(0, pi, 49):
        outline.append((.40*cos(t), .065+.405*sin(t)))
    n = len(outline)
    for z in (-.975, -.94):
        points.extend([(-1.49+x, y, z) for x, y in outline])
    for i in range(1,n-1):
        faces.extend([(0,i+1,i), (n,n+i,n+i+1)])
    for i in range(n):
        j = (i+1)%n
        faces.extend([(i,j,j+n), (i,j+n,i+n)])
    return (node("basalt", "Shader", brdf="ggx", roughness=.82, ior=1.42,
                 bumpStrength=.06, bumpScale=.003, albedoVariation=.22, albedoScale=.035)
            + mesh("crystal_back", points, faces, "basalt", (2,3,5)))


def rings(name, levels, material, color=(255,255,255), **kwargs):
    """Sew bottom-to-top contours with outward winding and flat end caps."""
    count = len(levels[0])
    points = [p for ring in levels for p in ring]
    top = len(points)-count
    faces = []
    for start in range(0, top, count):
        for k in range(count):
            i, j = start+k, start+(k+1)%count
            faces.extend([(i, i+count, j), (j, i+count, j+count)])
    for k in range(1,count-1):
        faces.extend([(0,k,k+1), (top,top+k+1,top+k)])
    return mesh(name, points, faces, material, color, **kwargs)


def minerals():
    # Keep the legacy shader's required fields. Polished boundaries use only its indices.
    original = (ROOT / "scenes/glass_luminous.vx").read_text()
    shader = re.search(r'\nnode\n\{\nname = "glass"[^}]*\}\n', original)[0]
    scene = shader.replace('"glass"', '"quartz"').replace("ior = 1.5", "ior = 1.545")
    scene += shader.replace('"glass"', '"resin"').replace("ior = 1.5", "ior = 1.54")
    scene += node("lazurite", "Shader", brdf="ggx", ior=1.51, roughness=.31,
                  roughnessVariation=.105, roughnessScale=.012, albedoVariation=.47,
                  albedoScale=.032, albedoSeed=617, albedoColor=(36, 61, 106),
                  bumpStrength=.038, bumpScale=.0024, curvatureStrength=.34,
                  edgeColor=(29,64,159), cavityColor=(4,5,21), curvatureScale=.005)
    scene += node("nephrite", "Shader", brdf="ggx", metallic=0, ior=1.61, roughness=.244,
                  roughnessVariation=.055, roughnessScale=.027,
                  albedoVariation=.36, albedoScale=.056, albedoColor=(146,214,151),
                  subsurfaceMeanFreePath=.005, roughBoundary=1, subsurfaceGuides=1,
                  subsurfaceDensityVariation=.68, subsurfaceAbsorptionVariation=.52,
                  subsurfaceScale=.04, subsurfaceAnisotropy=.37, subsurfaceSeed=395,
                  subsurfaceVeinWidth=.19, bumpStrength=.012, bumpScale=.0035)
    # The figure sits on a narrow stand in the gap between the two plinths.
    for name, y, radius, h, material, color in (
            ("azure_base", -.647, .283, .106, "lazurite", (7,19,69)),
            ("azure_column", -.257, .208, .674, "lazurite", (7,19,69)),
            ("azure_ring", .089, .241, .018, "sun", (221, 150, 53)),
            ("azure_cap", .121, .259, .046, "lazurite", (7,19,69))):
        scene += node(name, "Cylinder", shader=material, color=color,
                      transform=f"1 0 0 0 0 1 0 0 0 0 1 0 .785 {y} -1.356 1",
                      radius=radius, height=h, bevelRadius=min(.009, h*.25))
    scene += sculpture("lucyTop_2", .75, 146, .774, -1.431, .003273, "nephrite",
                       (128,219,157), seat=.144).replace('"inner_sculpture"', '"jade_lucy"')
    x,z = -1.51,-3.46
    # Blue stone under a group of prismatic crystals. Bevel the perimeter.
    scene += node("blue_plinth", "Cylinder", shader="lazurite", color=(5, 17, 91),
                  transform=f"1 0 0 0 0 1 0 0 0 0 1 0 {x} -0.623 {z} 1",
                  radius=.288, height=.154, bevelRadius=.024)
    scene += node("fillet", "Cylinder", shader="sun", color=(199, 122, 50),
                  transform=f"1 0 0 0 0 1 0 0 0 0 1 0 {x} -0.642 {z} 1",
                  radius=.289, height=.009, bevelRadius=.002)
    # The taper varies from point to point. All six feet sit on the blue stone.
    for k,(dx,dz,r,h) in enumerate([(0,.044,.094,.49), (.156,.064,.061,.315),
            (-.151,.066,.064,.352), (.09,-.11,.065,.236),(-.065,-.12,.078,.198),
            (-.186,-.054,.041,.18)]):
        levels = []
        for y, scale in [(0,.92), (.013,1.), (h-1.23*r, .965), (h,.035)]:
            ring = []
            for i in range(6):
                a = pi*i/3 + .74*k
                v = y + (.115*r*cos(a*3+.3*k) if scale == .965 else 0)
                radius = r*scale*(1+.046*sin(2*a+k))
                ring.append((x+dx+v*(.58*dx+.053)+radius*cos(a), -.545999+v,
                             z+dz+.74*v*dz+radius*sin(a)))
            levels.append(ring)
        scene += rings(f"amethyst_{k}", levels, "quartz", glassAbsorption=(3.9,10.5,.89))

    # A water-worn, translucent amber pebble with a flattened contact patch.
    levels = []
    for t in np.linspace(-1.21, 1.54, 55):
        ring = []
        for a in np.arange(96)*pi/48:
            r = cos(t)*(1+.06*sin(3*a+.4*t)+.025*cos(5*a-.4*t))
            ring.append((.42+.218*r*cos(a)+.041*sin(t), -.699999+.144*(sin(t)+sin(1.21)),
                         -3.49+.148*r*sin(a)))
        levels.append(ring)
    return scene + rings("amber", levels, "resin", glassAbsorption=(.42,4.52,18.2))


def garden():
    scene = SOURCE.read_text()
    def rebase(m):
        return m[1] + os.path.relpath(SOURCE.parent / m[2], OUT) + '"'
    scene = re.sub(r'((?:filePath|densityFile|imagePath|albedoMap|roughnessMap) = ")([^"]+)"',
                   rebase, scene)
    # Clear outdoor air, one unclipped HDR environment. No lamp or fog fill.
    scene = replace_node(scene, "ground_mist", "")
    scene = set_camera(scene, camera((.55,1.66,-10.45),(-.242,.65,0),2.78,.016,10.1883757292))
    scene = scene.replace("    rayDepth = 4\n", "    rayDepth = 16\n", 1)
    crystal = (ROOT / "scenes/glass_luminous.vx").read_text()
    start = crystal.index('\nnode\n{\nname = "fracture"')
    end = crystal.index('\nnode\n{\nname = "onyx"')
    glass = crystal[start:end]
    # The original foreground crystal sits on the brass wire at y=-.509.
    # Its centre, radius and the original wax sculpture stay fixed.
    center = (-1.30, .1435, -1.66)
    scale = 1.10 * .6525 / .92
    a = radians(-10)
    c, s = scale*cos(a), scale*sin(a)
    transform = " ".join(map(str, [c, 0, -s, 0, 0, scale, 0, 0, s, 0, c, 0, *center, 1]))
    glass += node("crystal", "Sphere", shader="glass", color=(255, 255, 255),
                  transform="1 0 0 0 0 1 0 0 0 0 1 0 -1.30 0.1435 -1.66 1",
                  radius=.6525, glassAbsorption=(.24, .064, .055))
    pitch = .0042
    tris, bunny, floor, pose = engrave_glass.plan(pitch, 12, -2)
    control, selective = engrave_glass.face_pair(bunny, tris, pitch, passes=3)
    for label, cloud in (("control", control), ("selective", selective), ("floor", floor)):
        if np.linalg.norm(cloud, axis=1).max() * scale + .5*pitch*scale >= .6525:
            raise ValueError("A laser site crosses the outer sphere")
        engrave_glass.write_cloud(OUT / f"garden-{label}.ply", cloud @ pose)
    for name, radius in (("control", .47*pitch), ("floor", .40*pitch)):
        glass += node("engraved_"+name, "FractureCloud", shader="fracture", color=(255,255,255),
                      filePath="garden-"+name+".ply", transform=transform, radius=radius*scale)
    scene = replace_node(scene, "crystal", glass)
    for n, (x, y, z) in enumerate([(2.09, .74, 4.43), (-2.78, 1.14, 2.37), (-3.00, .32, 3.48)]):
        scene += node(f"overhang_{n}", "Geometry", filePath="../../scenes/garden/instances/foreground.ply",
                      transform=f"1 0 0 0 0 1 0 0 0 0 1 0 {x} {y} {z} 1",
                      color=(12,22,6), shader="leaf")
    if scene.count('type = "vxDome"') != 1 or 'Light"' in scene or 'emission =' in scene:
        raise ValueError("Expected only the Garden HDR dome")
    return scene + stone_mount() + minerals()


def write_pair():
    OUT.mkdir(parents=True, exist_ok=True)
    base = garden()
    for style in ("control", "selective"):
        wide = base.replace("garden-control.ply", f"garden-{style}.ply")
        (OUT / f"court-{style}.vx").write_text(wide)
        close = set_camera(wide, camera((.55,1.66,-10.45),(-1.30,.1435,-1.66),12.25,.0015))
        (OUT / f"lens-{style}.vx").write_text(close)


if __name__ == "__main__":
    write_pair()
