"""Offline history embedding experiment. Run from repository root with NumPy."""
from pathlib import Path
import json
import numpy as np

out = Path('images/copper')
out.mkdir(parents=True, exist_ok=True)
rng = np.random.default_rng(4242)


def relief(n, depth):
    # Solid stock with a stepped spiral channel. Front faces point toward -Z.
    x, y = np.meshgrid(np.arange(n), np.arange(n), indexing='ij')
    u, v = (x+.5)/n*2-1, (y+.5)/n*2-1
    r = np.hypot(u, v)
    phase = 18*r - np.arctan2(v, u)
    cut = np.maximum(0, np.cos(phase)+.22)/1.22
    cut *= np.clip((.85-r)*15, 0, 1)
    cut = np.maximum(cut, np.clip(1-abs(r-.89)*55, 0, 1))
    z = np.rint(n*depth*cut).astype(int)
    # Fixed moisture field in original coordinates, independent of history.
    wet = (.5+.18*np.sin(11*u+5*v)+.13*np.cos(16*v-3*u)
           +.11*np.sin(34*u+27*v)+.08*np.cos(77*v-55*u))
    return z, wet


def features(z, wet):
    return np.stack([(z > 0).astype(float), wet, z/len(z)], axis=-1)


def procedural(f, age):
    # Unit exterior exposure. Age is the fraction of exposure after carving.
    cut, wet, depth = f.T
    exposure = np.where(cut, age, 1.)
    return -np.expm1(-exposure*(.22+2.5*wet+3*depth))


def fit():
    # Learn a two-number code per history jointly with a shared MLP.
    ages = np.linspace(0, 1, 9)
    data = np.concatenate([features(*relief(64, d)).reshape(-1, 3)
                           for d in (.045, .08, .14)])
    params = [rng.normal(0, .15, (len(ages), 2)), rng.normal(0, .45, (5, 24)),
              np.zeros(24), rng.normal(0, .25, 24), np.zeros(1)]
    m, v = [[np.zeros_like(p) for p in params] for _ in range(2)]
    for step in range(1, 3001):
        f = data[rng.integers(len(data), size=512)]
        ids = rng.integers(len(ages), size=len(f))
        codes, w, b, a, c = params
        x = np.column_stack([f, codes[ids]])
        h = np.tanh(x@w+b)
        # Soft-label cross entropy, differentiated with respect to logits.
        delta = (1/(1+np.exp(-(h@a+c))) - procedural(f, ages[ids])) / len(f)
        dh = delta[:, None]*a*(1-h*h)
        dc = np.zeros_like(codes)
        np.add.at(dc, ids, dh@w[3:].T)
        grads = [dc, x.T@dh, dh.sum(0), h.T@delta, delta.sum()]
        for i, g in enumerate(grads):
            m[i] = .9*m[i]+.1*g
            v[i] = .999*v[i]+.001*g*g
            params[i] -= .009*m[i]/(1-.9**step)/(np.sqrt(v[i]/(1-.999**step))+1e-8)
    np.savez(out/'decoder.npz', ages=ages, codes=codes, w=w, b=b, a=a, c=c)

    def predict(f, code):
        return 1/(1+np.exp(-(np.tanh(f@w[:3]+code@w[3:]+b)@a+c)))
    return codes, predict


def mesh(z):
    # Boundary quads of the voxel columns, including back and outer edges.
    n = len(z)
    back = int(.21*n)
    faces, owners, cuts = [], [], []
    def quad(p, a, b, i, j, cut):
        p = np.array(p)
        faces.append([p, p+a, p+a+b, p+b])
        owners.append(i*n+j)
        cuts.append(cut)
    for (i, j), k in np.ndenumerate(z):
        quad([i,j,k], [0,1,0], [1,0,0], i,j,k>0)
        quad([i,j,back], [1,0,0], [0,1,0], i,j,False)
        for dx, dy in [(1,0),(-1,0),(0,1),(0,-1)]:
            x, y = i+dx, j+dy
            inside = 0 <= x < n and 0 <= y < n
            end = z[x,y] if inside else back
            if end > k:
                quad([i+int(dx>0 or dy>0), j+int(dy>0 or dx<0), k],
                     [-dy,dx,0], [0,0,end-k], i,j,inside)
    q = np.array(faces)*3.8/n
    q += [-1.9,0,-.35]
    return q, np.array(owners), np.array(cuts)


def write_scene(name, q, mask, *, out=out, metal='conductor = "copper"',
                tint="220 95 54", oxide="13 83 66"):
    base = Path('scenes/ms_metals_1.vx').read_text().split('name = "jade"')[0]
    garden = Path('scenes/garden_multiple.vx').read_text()
    scene = base + 'name = "sky"' + garden.split('name = "sky"')[1].split('node\n{\nname = "miniature"')[0]
    scene = scene.replace("2.86 -6.85", "3.96 -6.85").replace("focalLength = 3.35", "focalLength = 2.18")
    scene = scene.replace('../../../HDRI/', '../../../../HDRI/')
    for key, select, shader, color in [
        ('metal', ~mask, metal+'\n    roughness = 0.32', tint),
        ('oxide', mask, 'roughness = 0.69\n    albedoVariation = 0.3\n    albedoScale = 0.075', oxide)]:
        vertices = q[select].reshape(-1, 3)
        path = out/f'{name}_{key}.ply'
        with path.open('w') as file:
            file.write(f"""ply
format ascii 1.0
comment copper history
element vertex {len(vertices)}
property double x
property double y
property double z
element face {len(vertices)//2}
property list uchar int vertex_indices
end_header
""")
            np.savetxt(file, vertices, fmt='%.17g')
            triangles = (np.arange(0,len(vertices),4)[:,None]+[0,1,2,0,2,3]).reshape(-1,3)
            np.savetxt(file, triangles, fmt='3 %d %d %d')
        scene += f"""
node
{{
name = "{key}"
type = "vxShader"
active = "true"
    brdf = "ggx"
    multipleScattering = 1
    {shader}
}}

node
{{
name = "{key}_faces"
type = "vxGeometry"
active = "true"
    filePath = "{path.name}"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1]
    shader = "{key}"
    color = {color}
}}
"""
    (out/f'{name}.vx').write_text(scene)


if __name__ == '__main__':
    codes, predict = fit()
    z, wet = relief(144, .113)
    q, owners, cuts = mesh(z)
    f = features(z, wet).reshape(-1,3)[owners]
    f[:,0] = cuts
    threshold = rng.random(len(q))
    measurements = {}
    with (out/'history.queue').open('w') as queue:
        for label, age in [('cut_first',1), ('cut_last',0)]:
            target = procedural(f, age)
            estimate = predict(f, codes[8*age])
            measurements[label] = dict(
                cut_reference=target[cuts].mean(), cut_learned=estimate[cuts].mean(),
                cut_mae=abs(target[cuts]-estimate[cuts]).mean(),
                exterior_mae=abs(target[~cuts]-estimate[~cuts]).mean(),
                swapped_cut_mae=abs(target[cuts]-predict(f[cuts], codes[8*(1-age)])).mean(),
                changed_faces=np.mean((estimate>threshold)!=(target>threshold)))
            for method, coverage in [('procedural', target), ('learned', estimate)]:
                name = label+'_'+method
                write_scene(name, q, coverage > threshold)
                queue.write(f'{out}/{name}.vx --seed 4242 --samples 96 --out copper/{name}.png --stats-out {out}/{name}.json\n')
    report = json.dumps(measurements, indent=2)
    (out/'metrics.json').write_text(report)
    print(report)
