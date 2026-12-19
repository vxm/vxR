"""Place three downloaded museum scans in the Garden Harvest foreground."""
from math import cos, sin, radians
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parent.parent


def sculpture(name, scale, yaw, x, z, shader, color):
    c, s = scale*cos(radians(yaw)), scale*sin(radians(yaw))
    return f'''
node
{{
name = "{name}"
type = "vxGeometry"
active = "true"
    filePath = "garden/{name}.ply"
    transform = [{c:.12g} 0 {-s:.12g} 0 0 {scale} 0 0 {s:.12g} 0 {c:.12g} 0 {x} -0.7 {z} 1]
    smoothAngle = 48
    shader = "{shader}"
    color = {color}
}}
'''


def generate():
    scene = (ROOT/'garden_fog_tide.vx').read_text()
    scene = re.sub(r'node\s*\{\s*name = "(?:bud|cup|sprig|leaf_bronze|pomegranate|lapis[0-3])"[^}]*}\s*', '', scene)
    scene += sculpture('raptor', .75, -4, 1.03, -2.97, 'satin_copper', '200 92 44')
    scene += sculpture('colima', .59, 185, -.08, -2.66, 'bisque', '107 19 8')
    scene += sculpture('oil_lamp', .675, 125, -.90, -2.40, 'lapis', '5 22 62')
    (ROOT/'garden_antiquities.vx').write_text(scene)


if __name__ == '__main__':
    generate()
