"""Build two matched Garden Relief studies. Run with python3 -B."""
from math import cos, sin, pi, sqrt, hypot
from relief import Mesh, ROOT, surface, object_node

def sprig():
    mesh = Mesh()
    for x, height, depth in ((.18,.63,.04),(-.19,.55,.09),(.04,.81,-.04)):
        def stem(u):
            return x*u*u, .45+height*u, depth*u
        def section(u):
            a,b,c = stem(u)
            return lambda t: (a+.006*cos(t), b, c+.006*sin(t))
        surface(mesh, (section(i/48) for i in range(49)), 10)
        for j in range(7):
            u = .22+j*.12
            a,b,c = stem(u)
            side = (-1)**j
            length = .14-.06*u
            # Fold each pointed leaf along its raised midrib.
            for i in range(16):
                def point(t,w):
                    width = .034*sin(pi*t)*w
                    return (a+side*length*t, b+.085*t+.02*sin(pi*t)+width*.52,
                            c+width+.017*sin(pi*t)*(1-abs(w)))
                for w in (-1,0):
                    mesh.add([point(i/16,w),point((i+1)/16,w),
                              point((i+1)/16,w+1),point(i/16,w+1)])
    mesh.save(ROOT/'sprig.ply')


def fruit():
    mesh = Mesh()
    def section(u):
        def point(t):
            r = .235*sin(u)*(1+.065*cos(6*t))
            return r*cos(t), .212*(1-cos(u))-.017*sin(u)**8, r*sin(t)
        return point
    surface(mesh, (section(pi*i/64) for i in range(65)))
    def crown(r,y,h):
        return lambda t: (r*cos(t), y+h*(.5+.5*cos(6*t))**3, r*sin(t))
    surface(mesh, [crown(*row) for row in ((.046,.409,0),(.036,.438,0),
            (.061,.458,.054),(.052,.458,.054),(.026,.439,0),(0,.429,0))])
    mesh.save(ROOT/'pomegranate.ply')


def shader(name, properties):
    return f'''
node
{{
name = "{name}"
type = "vxShader"
active = "true"
    brdf = "ggx"
    {properties}
}}
'''


if __name__ == '__main__':
    sprig()
    fruit()
    scene = (ROOT.parent/'garden_relief.vx').read_text()
    scene += shader('leaf_bronze', '''conductor = "bronze"
    metallic = 1
    roughness = 0.31
    multipleScattering = 1
    anisotropy = 0.34
    roughnessVariation = 0.07
    roughnessScale = 0.01''')
    scene += shader('bisque', '''roughness = 0.63
    diffuseSigma = 0
    albedoVariation = 0.24
    albedoScale = 0.021
    bumpScale = 0.002
    bumpStrength = 0.04''')
    scene += shader('lapis', '''roughness = 0.19
    ior = 1.55
    albedoVariation = 0.52
    albedoScale = 0.018
    roughnessVariation = 0.06
    roughnessScale = 0.009''')
    scene += object_node('sprig',1.09,-3.14,'leaf_bronze','213 155 80')
    scene += object_node('pomegranate',-.29,-2.98,'bisque','93 10 7')
    # Three tangent stones on the cup's sloping inner surface support a fourth.
    radius = .082
    ring = 2*radius/sqrt(3)
    slope = .02/.135
    floor = .075 + ring*slope + radius*hypot(1,slope)
    stones = [(ring*cos(a),floor,ring*sin(a),radius)
              for a in (.3, .3+2*pi/3, .3+4*pi/3)]
    stones.append((0,floor+sqrt((radius+.064)**2-ring**2),0,.064))
    for j,(x,y,z,r) in enumerate(stones):
        scene += f'''
node
{{
name = "lapis{j}"
type = "vxSphere"
active = "true"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 {x-.92} {y-.7} {z-2.05} 1]
    radius = {r}
    color = 3 11 57
    shader = "lapis"
}}
'''
    (ROOT.parent/'garden_harvest.vx').write_text(scene)
    (ROOT.parent/'garden_harvest_rough.vx').write_text(scene.replace('diffuseSigma = 0\n','diffuseSigma = 0.58\n'))
