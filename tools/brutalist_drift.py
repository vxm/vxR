"""Wind sorting, a little loose sand on the slabs and two longer-lens studies."""
import argparse
import os
from pathlib import Path
import re
from tempfile import TemporaryDirectory

import numpy as np

from brutalist_caps import write_caps
from brutalist_fallen import blur, camera
from brutalist_grit import floor_patch, prepare
from brutalist_rubble import write_prototypes
from brutalist_scree import build, VIEWS
from brutalist_weather import field
from instance_garden import ROOT
from vertical_envelope import envelope


BASE = 40.4 / 96.2
ORIGIN = (-7, -5)
SIZE = (12, 9)
CHEEK = (-3.25, 1.48, 1.19)


def precise_gravel(scene):
    """Recover the generator's original doubles for the selected clasts.

    Keep the historical bank file intact. Replay its two seed streams before
    the scree cull, then verify every retained instance against its source.
    """
    _, _, _, groups = prepare(directory=None)
    pattern = re.compile(r'(?P<head>name = "(?:grain|stone)\d+"\ntype = "vxInstance"[^}]*?color = )'
                         r'(?P<tint>[^\n]+)\n    transform = \[(?P<placement>.*?)\]')
    originals = {}
    for group in groups:
        for _, text in group:
            item = pattern.search(text)
            originals[item["head"]] = item

    def recover(old):
        new = originals[old["head"]]
        def values(item, key):
            return np.fromstring(item[key], sep=' ')
        old_rgb, rgb = (values(m, "tint") for m in (old, new))
        if not (np.array_equal(old_rgb, rgb) or np.array_equal(old_rgb, np.rint(rgb))):
            raise ValueError("Unexpected source pigment on " + old["head"].splitlines()[0])
        if not np.allclose(values(old, 'placement'), values(new, 'placement'), atol=0, rtol=6e-15):
            raise ValueError("Unexpected placement on " + old["head"].splitlines()[0])
        return new[0]

    result, count = pattern.subn(recover, scene)
    if count != 9878:
        raise ValueError(f'Expected 9,878 retained grains and stones, got {count}')
    return result


def sorting(models, placements, density=128):
    """A static mineral distribution shaped by depressions and slab shelter."""
    x, z = [a + np.arange(density*s+1)/density for a, s in zip(ORIGIN, SIZE)]
    h = floor_patch()(x[None, :], z[:, None])
    obstacles = np.zeros_like(h)
    for shape, tr in placements:
        _, vertices, faces = models[shape]
        points = vertices @ tr[:3, :3] + tr[3, :3]
        i, j = [slice(*axis.searchsorted([v.min(), v.max()]))
                for v, axis in zip(points.T[[0, 2]], (x, z))]
        rock = envelope(points, faces, x[i], z[j])
        np.fmax(obstacles[j, i], rock-h[j, i], out=obstacles[j, i])

    # Exposed relief shelters longer streaks downwind of the taller edges.
    # Use separate scales for the contact line and the diffuse lee deposit.
    shelter = blur(obstacles, round(.037*density))
    lee = np.zeros_like(h)
    for k in range(1, 18):
        dx = round(k*.035*density)
        dz = round(dx*5.5/10.6)
        np.maximum(lee[dz:, dx:], shelter[:-dz, :-dx] - .26*dx/density, out=lee[dz:, dx:])
    noise = field(np.random.default_rng(13923), h.shape)
    mottling = .66*noise(14, 18) + .38*noise(41, 55) + .24*noise(115, 143)
    fine = .64*noise(224, 193) + .36*noise(485, 377)
    hollow = (blur(h, round(.092*density)) - h)/.004
    sorting = .055*mottling + .024*fine + .046*np.tanh(hollow + .45*mottling)
    pockets = np.tanh((blur(lee, round(.046*density)) + .5*shelter)/.086)
    sorting += pockets*(.224 + .068*mottling + .037*fine)
    # Ease back to the measured bulk fraction outside the detailed area.
    def fade(t):
        f = np.minimum(1, np.minimum(t-t[0], t[-1]-t)/.7)
        return f*f*(3-2*f)
    return BASE + fade(z)[:, None]*fade(x)*.44*np.tanh(sorting/.44)


def add_drift(scene, directory, models):
    slabs = re.findall(r'name = "slab(\d+)"[^}]*?source = "spall(\d+)"[^}]*?transform = \[(.*?)\]', scene)
    if [int(i) for i, _, _ in slabs] != list(range(142)):
        raise ValueError("Expected the original Sun Court rubble placements")
    placements = [(int(k), np.fromstring(m, sep=' ').reshape(4, 4)) for _, k, m in slabs]
    fractions = sorting(models, placements)
    if not np.all((fractions >= 0) & (fractions <= 1)):
        raise ValueError("Invalid coating field")
    print("Stained fractions, min / mean / max", fractions.min(), fractions.mean(), fractions.max())
    with (directory / 'scree-stain.vxh').open('wb') as f:
        f.write(f'VXH1 {fractions.shape[1]} {fractions.shape[0]}\n'.encode())
        fractions.astype('<f8', copy=False).tofile(f)

    # Both terrain supports must share a single shader. The separate thin
    # deposits on Venus and the concrete keep the original surface shader.
    shader = re.search(r'node\n\{\nname = "quartz"\ntype = "vxShader"[^}]+}', scene)[0]
    mapped = shader.replace('name = "quartz"', 'name = "sortedQuartz"')[:-1]
    mapped += ('    sandStainMap = "scree-stain.vxh"\n'
               f'    sandStainOrigin = {ORIGIN[0]} {ORIGIN[1]}\n'
               f'    sandStainSize = {SIZE[0]} {SIZE[1]}\n}}')
    scene = scene.replace(shader, shader + '\n\n' + mapped, 1)
    scene, n = re.subn(r'(name = "(?:sand|drifts)"\ntype = "vxHeightField"[^}]*?shader = )"quartz"',
                       r'\1"sortedQuartz"', scene)
    caps = write_caps(directory, models, placements)
    if n != 2 or not caps:
        raise ValueError("Missing bed or slab deposits")
    return scene + caps


def portrait(scene, directory, eye, aim, gate, focus=CHEEK):
    scene = camera(scene, eye, aim, focus)
    lens = os.path.relpath(ROOT / 'data/lenses/court-178i.lens', directory)
    for key, value in dict(lensFile=f'"{lens}"', stopDiameterMM=24, stopZMM=22.16,
                           sensorWidthMM=gate, sensorGain=98.6).items():
        scene, n = re.subn(rf'(?m)^    {key} = .+$', f'    {key} = {value}', scene)
        if n != 1:
            raise ValueError(f"Expected one camera field {key}")
    return scene


def photographs(directory, wide):
    # Physical positions in metres. A narrower gate records a smaller part
    # of the image circle. The 178i prescription and its iris stay fixed.
    return dict(
        bank=wide,
        low=portrait(wide, directory, (-5.22, 1.24, -5.04), (-2.42, 1., .62), 148),
        cheek=portrait(wide, directory, VIEWS["bank"][0], (-2.15, 1.21, .84), 114),
        steps=camera(wide, (3.05, 4.42, 9.8), (-.44, 1.15, .66), CHEEK),
        landing=portrait(wide, directory, (5.75, 5.55, 12.28), (-.55, .24, .4), 126),
        threshold=camera(wide, (-7.64, 2.64, -5.70), (-1.53, 1.62, .82), CHEEK),
        doorway=camera(wide, (-6.84, 2.49, -5.70), (-1.53, 1.59, .82), CHEEK),
        edge=portrait(wide, directory, (3.68, 1.69, -2.27), (-1.92, 1.39, .78), 181,
                      (-1.53, 1.4, .54)),
        glimpse=portrait(wide, directory, (3.66, 2.20, -2.65), (-1.16, 1.32, .40), 174,
                         (-3., 1.49, .63)),
        ledge=portrait(wide, directory, (-5.24, 1.26, -3.25), (-4.69, 1.08, -2.06), 204,
                       (-4.86, .77, -2.10)),
        cast=portrait(wide, directory, (2.60, 2.65, -2.42), (2.05, 1.36, -1.13), 158,
                      (2.37, 1.49, -1.21)),
        brow=portrait(wide, directory, (-4.74, 2.36, -1.60), (-3.12, 1.470, .84), 124,
                      (-3.14, 1.565, .70)),
        face=portrait(wide, directory, (-3.74, 3.42, -1.61), (-2.916, 1.499, .926), 104,
                      (-3.14, 1.565, .70)))


def studies(directory):
    src = directory / 'scree-bank-rgb.vx'
    if not src.exists():
        build(directory, 'bank', rgb=True)
    # Do not overwrite any meshes used by a running bank render.
    with TemporaryDirectory() as tmp:
        models = write_prototypes(tmp)
        for filename, _, _ in models:
            if (directory / filename).read_bytes() != (Path(tmp) / filename).read_bytes():
                raise ValueError(f'Original rubble mesh changed: {filename}')
    wide = add_drift(precise_gravel(src.read_text()), directory, models)
    for name, scene in photographs(directory, wide).items():
        path = directory / f'scree-drift-{name}-rgb.vx'
        path.write_text(scene)
        print(path)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, default=ROOT / 'images/brutalist/heat')
    studies(parser.parse_args().out)
