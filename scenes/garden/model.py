"""Build the painted timber and off-camera foliage for the garden court."""
from math import cos, sin, pi, hypot
from pathlib import Path
from random import Random
import sys

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT.parent / 'lunar_court'))
from make_meshes import Mesh


def timber(height=3.2, pitch=.37, gap=.027):
    rng = Random(52)
    boards = [Mesh() for _ in range(3)]
    rails, pins = Mesh(), Mesh()
    # A tall local Y scale also stretches the procedural grain along the wood.
    for index in range(-15, 16):
        x0 = index * pitch + rng.uniform(-.002, .002)
        z0 = 2.83 + rng.uniform(-.012, .012)
        w = (pitch - gap) / 2
        top = height + .1*cos(index*.51) + rng.uniform(-.024, .024)
        slope = rng.uniform(-.008, .008)
        phase = rng.uniform(0, 2*pi)
        board = boards[rng.choice([0,0,0,1,1,2])]
        def point(x, y, z):
            return (x0 + x + slope*y, y/8, z0 + z + .007*sin(1.38*y + phase))
        # Cut shoulders and a small flat across the tip. Roll both long edges.
        section = [(-w, .011),(-w+.003,.004),(-w+.011,0)]
        for k in range(1, 32):
            section.append(((2*k/32-1)*(w-.011),rng.uniform(-.00065,.00065)))
        section.extend([(w-.011,0),(w-.003,.004),(w,.011),(w,.083),
                        (w-.01,.093),(-w+.01,.093),(-w,.083)])
        def row(j):
            ring = []
            for x,z in section:
                tip = top - max(0,abs(x)-.018)*1.13
                y = -.7 + (tip+.7)*j/20
                ring.append(point(x,y,z))
            return ring
        low = row(0)
        board.add(low,[tuple(range(len(low)))])
        for j in range(1,21):
            high = row(j)
            for k in range(len(low)):
                board.add((low[k-1],high[k-1],high[k],low[k]))
            low = high
        board.add(low,[tuple(reversed(range(len(low))))])
        for y in (.14,2.21):
            cx,cy,cz = point(rng.uniform(-.014,.014),y+rng.uniform(-.013,.013),-.004)
            circle = [(cx+.013*cos(a*pi/8),cy*8+.013*sin(a*pi/8),cz) for a in range(16)]
            for k in range(16):
                pins.add([(cx,cy*8,cz-.004),circle[k],circle[k-1]],[(0,1,2)])
    for y in (.14,2.21):
        edge = [(y-.087,2.918),(y+.087,2.918),(y+.087,3.025),(y-.087,3.025)]
        for i in range(4):
            rails.add([(-5.65,*edge[i-1]),(-5.65,*edge[i]),(5.65,*edge[i]),(5.65,*edge[i-1])])
    for i,b in enumerate(boards):
        b.save(ROOT / f'pickets{i}.ply')
    rails.save(ROOT / 'rails.ply')
    pins.save(ROOT / 'pins.ply')


def foliage(seed=73, density=1, crown=False, foreground=None):
    # Lay out shoots in projected coordinates on the ground, then lift the
    # vertices along the direction of the sun in Pretoria Gardens at yaw 132.
    rng = Random(seed)
    mesh = Mesh()
    def p(x,z,y):
        return (x-.08122*y,y,z-.77352*y)
    def leaf(x,z,h,a,size):
        length = size*rng.uniform(.74,1.26)
        half = length*rng.uniform(.17,.32)
        bank = rng.uniform(-1,1)
        def v(u,w):
            return p(x+u*length*cos(a)-w*half*sin(a),z+u*length*sin(a)+w*half*cos(a),
                     h+bank*w*half+.06*length*sin(u*pi))
        pts=[v(0,0),v(.24,-.75),v(.51,-1),v(.76,-.61),v(1,0),v(.76,.61),v(.51,1),v(.24,.75)]
        mesh.add(pts,[tuple(range(8)),tuple(reversed(range(8)))])
    def shoot(x,z,y,a,length,width,level):
        for j in range(6):
            a += rng.uniform(-.24,.24)
            dx,dz = cos(a)*length/6,sin(a)*length/6
            u,v = -sin(a)*width,cos(a)*width
            mesh.add([p(x+u,z+v,y),p(x-u,z-v,y),p(x+dx-u,z+dz-v,y),p(x+dx+u,z+dz+v,y)],
                     [(0,1,2,3),(3,2,1,0)])
            x,z = x+dx,z+dz
            if level and j in (1,3,5):
                sign = (-1 if j==3 else 1)*(-1 if level%2 else 1)
                shoot(x,z,y+.03,a+sign*rng.uniform(.5,1.12),length*rng.uniform(.42,.68),width*.49,level-1)
            if level<=1:
                for sign in (-1,1):
                    if rng.random()<density*(.84 if not level else .43):
                        leaf(x,z,y,a+sign*rng.uniform(.38,1.48),rng.uniform(.16,.34))
            width *= .89
    roots = [(-5,-1,.44),(5,1.8,-.1),(-5,3.5,-.23),(4.6,-2.3,.42),
                  (1.1,6,-1.65),(-1,6,-1.14)]
    if crown:
        roots = [(-5,z,a) for z,a in [(-2,.28),(-.6,.2),(1,-.18),(2.7,.2),(4,-.14),(5,.04)]]
    if foreground is not None:
        shoot(-1.48,-3.55,4.2,.45,1.65,.014,2)
        shoot(.91,-3.65,4.35,2.35,1.23,.012,2)
        mesh.save(foreground)
        return
    for x,z,a in roots:
        shoot(x,z,rng.uniform(5.2,6.3),a,rng.uniform(3.1,4.1),.046,3)
    mesh.save(ROOT/f'leaves{seed}.ply')


if __name__=='__main__':
    timber()
    foliage()
    foliage(95, 1.65, crown=True)
