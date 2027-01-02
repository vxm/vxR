"""Shoot the timber court on a large-format cylindrical lens, in metres."""
from math import atan, sqrt, tan
import re

from brutalist_gold_focus import OUT, edit

BACK = 1.35
DESQUEEZE = 1.4


def camera(scene):
    # Shift along the optical axis. All original marks shift by the same
    # axial depth and keep their world-space positions.
    pose = re.search(r'type = "vxCamera"[^}]*transform = \[([^\]]+)\]', scene)
    m = list(map(float, pose[1].split()))
    for i in range(3):
        m[12+i] -= BACK*(m[i]+m[i+8])/sqrt(2)
    depth = float(re.search(r'focusDistance = (\S+)', scene)[1]) + BACK
    scene = scene.replace('    lensFile = "../../data/lenses/court-178i.lens"',
                          '    anamorphicScale = 5\n    spectralTransport = 0')
    scene = scene.replace('    stopZMM = 22.16\n', '')
    # Sample rectangular areas on film directly, holding pitch ratio fixed
    # through refocus. The 16:9 output is ready to view with square pixels.
    return edit(scene, 'persp', transform='['+' '.join(map(str, m))+']',
                lensModel='"anamorphic"', sensorWidthMM=145, stopDiameterMM=17.5,
                sensorGain=360, focusDistance=depth,
                horizontalAperture=2*atan(tan(.9)*9/16*DESQUEEZE))


if __name__ == '__main__':
    for shot in ('juno', 'venus', 'open', 'pretoria', 'sunflowers'):
        scene = (OUT / f'timber-{shot}.vx').read_text()
        (OUT / f'scope-{shot}.vx').write_text(camera(scene))
