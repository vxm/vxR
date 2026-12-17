"""Build the wall and glass clock face from the Garden Court pair study."""
from model import Mesh, ROOT
from math import pi,sin,cos,radians
from random import Random
import re, sys
veins = "--veins" in sys.argv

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
        b=b.replace('0 0 0 1]', '0 -1.93 0 1]')
    if veins:
        if n=='vmilo_1':
            b=b.replace('"venus_marble"', '"veined_marble"')
        elif n=='venus_marble':
            variant=b.replace('"venus_marble"', '"veined_marble"').replace(
                'subsurfaceDensityVariation = 0.23','subsurfaceDensityVariation = 0.91').replace(
                'subsurfaceAbsorptionVariation = 0.1','subsurfaceAbsorptionVariation = 0.38').replace(
                'subsurfaceScale = 0.058','subsurfaceScale = 0.235\n    subsurfaceVeinWidth = 0.125')
            return b+'\n\n'+variant
        elif n in ('ember','seed_ring','oyster'):
            b=b.replace('-0.872 1]', '-1.99 1]')
            if n=='oyster':
                bottom=-.7+2.18*.764/26
                b=b.replace('-0.623 ',f'{(bottom-.546)/2} ').replace('height = 0.154',f'height = {-.546-bottom}')
            if n=='ember':
                b=b.replace('0.227','0.454').replace('-0.298000','-0.071')
        elif n.startswith('tile'):
            i=['000','001','010','011','021','200','201','210','211','221'].index(n[4:])
            count=[18,24,21,27,30,24,21,26,30,18][i]
            layers=[5,7,3,5,3,6,4,2,5,3][i]
            step=.764/count
            b=b.replace('-0.423 ', '-0.318 ').replace('resolution = 6',f'resolution = {count}')
            b=b.replace('-0.6776666667',str(-.7+layers*step)).replace('0.0197366667',str(.14*step))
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
brass,ink,face,crystal=[Mesh() for i in range(4)]
face.turn([(.00001,0),(.984,0),(.984,.04),(.00001,.04)])
brass.turn([(.965,-.102),(1.006,-.137),(1.05,-.113),(1.074,-.05),(1.06,.08),(.965,.04)])
for r,z,w in [(.957,-.081,.009),(1.048,-.114,.013),(.91,-.004,.005),(.84,-.004,.004),(.604,-.004,.006),(.58,-.004,.002)]:
    brass.wire(r,z,w)
# Thin domed crystal, front surface toward negative Z.
profile=[(.000001+.969*i/32,-.109+.005*(i/32)**2) for i in range(33)]
crystal.turn(profile+[(r,z+.006) for r,z in reversed(profile)])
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
hour,minute=-55,60
if veins:
    sec=Random(1).randrange(60)
    minute=6*(23+sec/60)
    hour=270+minute/12
    seconds=Mesh()
    stroke(seconds,radians(6*sec),0,-.175,0,.902,.014,-.075)
    stroke(seconds,radians(6*sec),0,-.21,0,-.107,.039,-.075)
    add('seconds',seconds,'255 46 2','dial_white',-.265,1.91,1.306,1.112)
for a,l,z in [(radians(hour),.574,-.042),(radians(minute),.826,-.061)]:
    stroke(ink,a,0,-.14,0,l,.023,z)
    stroke(ink,a,0,.06,0,l*.71,.047,z)
    stroke(brass,a,0,.085,0,l*.65,.009,z-.005)
brass.turn([(.00001,-.087),(.046,-.079),(.054,-.068),(.054,0),(.00001,0)])
for n,m,c,sh in [('bezel',brass,'217 158 64','sun'),('numerals',ink,'4 6 9','dial_white'),('porcelain',face,'241 247 255','dial_white'),('crystal',crystal,'255 255 255','glass')]:
    add(('vein_' if veins and n in ('bezel','numerals') else 'watch_')+n,m,c,sh,-.265,1.91,1.306,1.112)
wall=Mesh()
box(wall,0,2,20,9,4.5,.15)
add('plaster',wall,'12 24 32','limewash')
s+="""
node
{
name = "limewash"
type = "vxShader"
active = "true"
    brdf = "ggx"
    roughness = 0.78
    albedoVariation = 0.18
    albedoScale = 0.42
    albedoOctaves = 4
    albedoColor = 6 13 19
    bumpStrength = 0.035
    bumpScale = 0.012
}
node
{
name = "dial_white"
type = "vxShader"
active = "true"
    brdf = "ggx"
    roughness = 0.38
    metallic = 0
}
node
{
name = "high_leaves"
type = "vxGeometry"
active = "true"
    filePath = "garden/leaves73.ply"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 1.85 0 7.27 1]
    color = 11 14 5
    shader = "leaf"
}
"""
# A few sunward sprays beyond the top of the camera gate.
rng=Random(72)
for _ in range(36):rng.random()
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
if veins:
    # Small turned copper finial at the near left edge.
    finial=Mesh()
    finial.turn([(.001,0),(.27,0),(.26,.73),(.31,.84),(.32,.88),(.29,.9),
                 (.22,.93),(.16,.99),(.13,1.08),(.14,1.12),(.16,1.13),(.16,1.16),
                 (.13,1.18),(.001,1.18)])
    for h,r in [(.87,.316),(.91,.267),(1.12,.15),(1.16,.15)]:
        finial.wire(r,h,.012)
    finial.vertices=[(x,z*1.32,-y) for x,y,z in finial.vertices]
    add('finial',finial,'169 66 28','rose',1.765,-.7,-7.12)
(ROOT.parent/('garden_veins.vx' if veins else 'garden_dial.vx')).write_text(s)
