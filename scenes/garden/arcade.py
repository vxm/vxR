"""Build the arcade and mantel clock from the Garden Court pair study."""
from model import Mesh, ROOT
from math import pi,sin,cos,radians
from random import Random
import re

s=(ROOT.parent/'garden_pair.vx').read_text()
def adjust(m):
    n=m[1]
    b=m[0]
    if re.fullmatch('meridian|chapter|moon_face|etching|constellation|hour[0-9]+|planet.*|armillary|spindle|satellite.',n):
        return ''
    if n=='juno':
        a=radians(160)
        c,t=2.064*cos(a),2.064*sin(a)
        b=re.sub(r'transform = .*',f'transform = [{c} 0 {-t} 0 0 2.064 0 0 {t} 0 {c} 0 -2.906 -0.558 -1.306 1]',b)
    if n.startswith('pickets') or n in ('pins','rails'):
        b=b.replace('0 0 0 1]', '0 -2.29 0 1]')
    return b
s=re.sub(r'node\s*\{\s*name = "([^"]+)"[^}]*\}',adjust,s)
def add(n,m,col,shader,x=0,y=0,z=0,scale=1):
    global s
    m.save(ROOT/(n+'.ply'))
    s+=f'''
node
{{
name = "{n}"
type = "vxGeometry"
active = "true"
    filePath = "garden/{n}.ply"
    transform = [{scale} 0 0 0 0 {scale} 0 0 0 0 {scale} 0 {x} {y} {z} 1]
    color = {col}
    shader = "{shader}"
}}
'''
def solid(m,p,z,d):
    l=len(p)
    m.add([(x,y,h) for h in [z,z+d] for x,y in p],
          [tuple(reversed(range(l))),tuple(range(l,2*l))]+[(i,(i+1)%l,(i+1)%l+l,i+l) for i in range(l)])
def box(m,x,y,w,h,z,d):
    solid(m,[(x-w/2,y-h/2),(x+w/2,y-h/2),(x+w/2,y+h/2),(x-w/2,y+h/2)],z,d)
brass,ink,face,crystal,case=[Mesh() for i in range(5)]
case.turn([(.00001,.035),(1.02,.035),(1.06,.08),(1.06,.31),(.00001,.31)])
face.turn([(.00001,0),(.984,0),(.984,.04),(.00001,.04)])
brass.turn([(.965,-.102),(1.006,-.137),(1.05,-.113),(1.074,-.05),(1.06,.08),(.965,.04)])
for r,z,w in [(.964,-.105,.011),(1.048,-.114,.013),(.91,-.004,.005),(.84,-.004,.004),(.604,-.004,.006),(.58,-.004,.002)]:
    brass.wire(r,z,w)
# Thin domed crystal, front surface toward negative Z.
profile=[(.000001+.977*i/32,-.144+.029*(i/32)**2) for i in range(33)]
crystal.turn(profile+[(r,z+.012) for r,z in reversed(profile)])
def stroke(m,a,u,v,b,c,w,z):
    dx,dy=b-u,c-v
    q=w*.5/(dx*dx+dy*dy)**.5
    pts=[(u+dy*q,v-dx*q),(b+dy*q,c-dx*q),(b-dy*q,c+dx*q),(u-dy*q,v+dx*q)]
    solid(m,[(x*cos(a)-y*sin(a),x*sin(a)+y*cos(a)) for x,y in pts],z,.004)
for i in range(60):
    a=i*pi/30
    stroke(ink,a,0,.85 if i%5==0 else .871,0,.902,.018 if i%5==0 else .008,-.006)
for i,label in enumerate('XII I II III IIII V VI VII VIII IX X XI'.split()):
    a=i*pi/6
    w=[.052 if c=='I' else .113 for c in label[::-1]]
    u=-sum(w)/2
    for c,k in zip(label[::-1],w):
        x=u+k/2
        u+=k
        def pen(l,r,t):stroke(ink,a,x+l,.642,x+r,.807,t,-.012)
        if c=='I':pen(0,0,.023)
        elif c=='V':pen(0,.047,.022);pen(0,-.047,.011)
        else:pen(-.047,.047,.023);pen(.047,-.047,.011)
        for y in [.642,.807]:
            stroke(ink,a,u-k+.004,y,u-.004,y,.009,-.014)
for a,l,z in [(radians(55),.574,-.042),(radians(-60),.826,-.061)]:
    stroke(ink,a,0,-.14,0,l,.023,z)
    stroke(ink,a,0,.06,0,l*.71,.047,z)
    stroke(brass,a,0,.085,0,l*.65,.009,z-.005)
brass.turn([(.00001,-.087),(.046,-.079),(.054,-.068),(.054,0),(.00001,0)])
for w,h,y in [(1.5,.12,-.94),(1.74,.09,-1.04),(1.85,.11,-1.14)]:
    box(case,0,y,w,h,-.06,.39)
box(case,0,-2.118,1.54,1.86,.04,.32)
for x in [-.69,-.64,.64,.69]:box(brass,x,-2.118,.019,1.86,.028,.023)
box(brass,0,-1.088,1.815,.028,-.065,.396)
for n,m,c,sh in [('bezel',brass,'217 158 64','sun'),('numerals',ink,'6 9 14','onyx'),('porcelain',face,'220 201 159','stoneware'),('crystal',crystal,'255 255 255','glass'),('case',case,'22 12 8','onyx')]:
    add('clock_'+n,m,c,sh,-1.73,1.875,1.99,.89)
stone,trim=Mesh(),Mesh()
rng=Random(72)
for x in [-5,-1.72,1.72,5]:
    for j in range(9):
        box(stone,x,-.82+j*.387,.79,.382,4.41+rng.random()*.023,1.04)
    for j in range(9):
        box(trim,x+(j-4)*.083,.78,.052,2.64,4.315,.12)
    for y,w,h in [(2.104,.9,.09),(2.18,.99,.053),(2.28,1.084,.117)]:
        box(trim,x,y,w,h,4.25,1.32)
for x,r in [(-3.36,1.245),(0,1.325),(3.36,1.245)]:
    for j in range(23):
        a,b=(j+.012)*pi/23,(j+.988)*pi/23
        for m,lo,hi,z,d in [(stone,r,r+.39,4.43,1.04),(trim,r-.025,r+.054,4.325,.14),(trim,r+.332,r+.41,4.355,.127)]:
            solid(m,[(x+q*cos(t),2.33+q*sin(t)) for t,q in [(a,lo),(a,hi),(b,hi),(b,lo)]],z,d)
# Limestone parapet behind the garden fence.
for i in range(-8,9):
    box(stone,i*.78,1.16,.772,.72,5.55,.36)
    box(stone,i*.78,.53,.772,.72,5.55,.36)
for y,h,w in [(1.34,.062,.52),(1.735,.045,.5),(1.798,.076,.58)]:
    box(trim,0,y+.20,12,h,5.74-w/2,w)
for j in range(-27,28):
    x=j*.211
    for y,w,h in [(1.405,.139,.077),(1.485,.095,.093),(1.579,.071,.1),(1.655,.112,.068),(1.7,.143,.028)]:
        box(stone,x,y+.2,w,h,5.71-w/2,w)
add('arcade',stone,'80 59 38','stoneware')
add('mouldings',trim,'130 104 71','stoneware')
# A few sunward sprays beyond the top of the camera gate.
leaves=Mesh()
for i in range(3):
    x,z=4.9,3.22+i*.38
    for j in range(10):
        a=rng.uniform(-.6,.6)
        x-=.227*cos(a);z+=.227*sin(a)
        for side in [-1,1]:
            t=a+side*rng.uniform(.45,1.52)
            l=rng.uniform(.19,.41)
            pts=[(x-l*u*cos(t)+l*v*sin(t)-.47,5.78+.12*v,z+l*u*sin(t)+l*v*cos(t)-4.47) for u,v in [(0,0),(.43,.22),(.74,.15),(1,0),(.65,-.19),(.33,-.19)]]
            leaves.add(pts,[tuple(range(6)),tuple(reversed(range(6)))])
add('spray',leaves,'8 14 4','leaf',.16,0,.25)
(ROOT.parent/'garden_clock.vx').write_text(s)
