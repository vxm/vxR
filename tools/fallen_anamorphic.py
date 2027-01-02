"""Reframe an existing Fallen Venus drift study without changing its source."""
import argparse
from math import atan, tan
import os
from pathlib import Path
import re
from shutil import copyfile

from brutalist_gold_focus import OUT, edit
from garden_tiger import camera

ROOT = OUT.parents[1]
OUTPUT = ROOT / 'images/brutalist/fallen-scope'
ASSET = re.compile(r'((?:filePath|imagePath|albedoMap|roughnessMap|sandStainMap) = ")([^"]+)"')
WIDTH, HEIGHT = 4096, 1716
EXPANSION = 1.4


def build(src, dest):
    if not src.is_file():
        raise ValueError(f'Missing {src}. Supply an existing scree-bank or scree-drift-bank RGB scene.')
    dest.mkdir(parents=True, exist_ok=True)
    if dest.resolve() == src.parent.resolve():
        raise ValueError("Keep the output separate from the original rubble and sediment.")
    scene = src.read_text()
    if (scene.count('type = "vxCamera"') != 1 or 'name = "venus"' not in scene
            or '    spectralTransport = 0\n' not in scene):
        raise ValueError("Expected the Fallen Venus RGB camera and scan")

    def assets(scene, directory):
        def relocate(match):
            path = (directory / match[2]).resolve(strict=True)
            # Freeze local sediment and rubble. Leave the shared repository
            # meshes and the full-resolution HDR panorama in place.
            if path.parent == src.parent.resolve():
                duplicate = dest / path.name
                if duplicate.exists():
                    if path.read_bytes() != duplicate.read_bytes():
                        raise FileExistsError('Choose a fresh directory for changed assets')
                else:
                    copyfile(path, duplicate)
                path = duplicate
            return match[1] + os.path.relpath(path, dest) + '"'
        return ASSET.sub(relocate, scene)

    scene = assets(scene, src.parent)
    scene = edit(scene, 'settings', resolution=f'{WIDTH} {HEIGHT}', pixelSamples=24, numThreads=2)
    scene = re.sub(r'^    (lensFile|stopZMM) = .*\n', '', scene, flags=re.M)
    scene = edit(scene, 'persp', lensModel='"anamorphic"\n    anamorphicScale = 5',
                 sensorWidthMM=154, stopDiameterMM=17.5, sensorGain=360,
                 horizontalAperture=2*atan(tan(.9)*EXPANSION*HEIGHT/WIDTH))
    # Preserve the original pose, cheek focus, atmosphere, single sky, yaw
    # and every instance. Only the camera and output settings differ here.
    views = {'bank': scene}
    oak = (OUT / 'scope-venus.vx').read_text()
    extras = oak[oak.index('node\n{\nname = "weathered_oak"'):]
    # This gallery has no 45 mm concrete facing. Seat the paint on the
    # actual wall, subdued with age so it remains a background detail.
    extras = edit(extras, 'wall_gesture', color='124 122 109')
    extras = extras.replace('    shader = "limewash"',
                            '    shader = "limewash"\n    transform = [1 0 0 0 0 1 0 0 0 0 1 0 .045 0 0 1]')
    shell = os.path.relpath(OUT / 'timber-shell.ply', dest)
    views['traces'] = edit(scene, 'gallery', filePath=f'"{shell}"') + '\n' + assets(extras, OUT)
    # A low oblique view from closer to the feet. Preserve the cheek as
    # the axial focus mark, with no change to aperture or radiometry.
    eye, aim = (-4.54, 1.41, -5.45), (-1.72, 1.16, .77)
    cheek = (-3.25, 1.48, 1.19)
    delta = [t-e for t, e in zip(aim, eye)]
    depth = sum(d*(p-e) for d,p,e in zip(delta,cheek,eye))/sum(d*d for d in delta)**.5
    pose = re.search(r'transform = (\[.*?\])', camera(eye,aim,2.58,0))[1]
    views['low'] = edit(views['traces'], 'persp', transform=pose, focusDistance=depth)
    for name, data in views.items():
        path = dest / f'{name}.vx'
        if path.exists():
            if path.read_text() != data:
                raise FileExistsError(f'Choose a fresh directory to preserve {path}')
        else:
            path.write_text(data)
        print(path)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT/'images/brutalist/heat/scree-drift-bank-rgb.vx')
    parser.add_argument('--out', type=Path, default=OUTPUT)
    args = parser.parse_args()
    build(args.source, args.out)
