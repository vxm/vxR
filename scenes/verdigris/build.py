from pathlib import Path
from math import *
from mathutils import Vector,noise
import bmesh
root=Path(__file__).resolve().parent
def store(name,v,f):
 ids=sorted(set(i for tri in f for i in tri))
 ix={i:j for j,i in enumerate(ids)}
 with (root/(name+'.ply')).open('w') as out:
  out.write(f'ply\nformat ascii 1.0\ncomment Verdigris\nelement vertex {len(ids)}\nproperty double x\nproperty double y\nproperty double z\nelement face {len(f)}\nproperty list uchar int vertex_indices\nend_header\n')
  for i in ids:out.write('%.8f %.8f %.8f\n'%tuple(v[i]))
  for tri in f:out.write('3 %d %d %d\n'%tuple(ix[i] for i in tri))
def field(p):
 return sum(noise.noise(p*(2**i),noise_basis='PERLIN_ORIGINAL')*.54**i for i in range(6))
b=bmesh.new()
bmesh.ops.create_icosphere(b,subdivisions=7,radius=1)
b.verts.index_update()
v=[]
for vert in b.verts:
 x,y,z=vert.co
 p=Vector((x,y,z))
 p/=max(abs(x+.19*y),abs(y-.1*z),abs(z-.22*x),abs(.66*x+.78*y-.42*z),abs(.8*z-.7*y-.48*x),.83)
 p*=1+.103*field(p*2.3)+.023*field(p*13)
 p.y=max(-.94,p.y)
 v.append(p)
store('basalt',v,[[i.index for i in f.verts] for f in b.faces])
b.free()
def turn(name,profile,n=576):
 v=[];groups={}
 for j,(r,y,mat) in enumerate(profile):
  for i in range(n):
   a=2*pi*i/n
   d=r
   if mat=='copper':
    d+=.002* sin(64*a+2*y)*min(1,r*2)+.0004*sin(y*191)
   p=Vector((d*cos(a),y,d*sin(a)))
   v.append(p)
   if not j:continue
   k=j*n+i;l=j*n+(i+1)%n
   m=mat
   if mat=='copper':
    q=field(p*2.25)+.38*field(p*12)+.18*sin(a*9+3*y)+.14*cos(4*y)
    m='patina' if q>.21 else 'oxide' if q>.08 else 'copper'
   groups.setdefault(m,[]).extend([(k-n,k,l),(k-n,l,l-n)])
 for m,f in groups.items():store(name+m,v,f)
prof=[(.01,0,'gold'),(.455,0,'gold'),(.47,.02,'gold'),(.47,.066,'gold'),(.44,.085,'gold')]
for i in range(401):
 t=i/400
 r=.44+.56*sin(pi*t)**1.2-.19*t+.09*sin(2*pi*t)
 prof.append((r,.09+t*1.82,'copper'))
prof.extend([(.256,1.92,'gold'),(.26,1.96,'gold'),(.234,1.975,'gold'),(.222,1.97,'gold'),(.22,1.94,'oxide'),(.22,1.62,'oxide'),(.01,1.61,'oxide')])
turn('urn',prof)
turn('ring',[(1+.054*cos(2*pi*i/36),.054*sin(2*pi*i/36),'gold') for i in range(37)])
