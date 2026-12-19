"""Train on copper and bronze only. Test nominal 70% copper brass after freezing."""
import json
from pathlib import Path
import numpy as np
from copper_history import features, mesh, relief, write_scene

OUT = Path("images/holdout")
# Illustrative copper fractions and synthetic weathering curves.
TRAIN = ((1., .22, 2.5, 3.), (.88, .18, 1.8, 4.))
ENV = {"standard": (1., 0.), "coastal": (1.2, .6)}


def reference(f, rates, env, history):
    humidity, salt = env.T
    duration, after = history.T
    k, wet, recess = rates.T
    exposure = duration*np.where(f[:, 0], after, 1.)
    rate = (k+wet*f[:, 1]+recess*f[:, 2])*humidity+salt*(.35+3*f[:, 2])
    return -np.expm1(-exposure*rate)


def forward(f, fraction, env, history, params):
    # Each encoder sees only its own descriptors. The decoder sees the
    # three codes and the local geometry and moisture inputs.
    inputs = [(fraction[:, None]-1)*5, env-[1., .4], history-[1., .5]]
    codes = [np.tanh(x@params[2*i]+params[2*i+1]) for i,x in enumerate(inputs)]
    x = np.column_stack([f, *codes])
    w, b, a, c = params[6:]
    h = np.tanh(x@w+b)
    return 1/(1+np.exp(-(h@a+c))), (inputs, codes, x, h)


def train():
    rng = np.random.default_rng(271828)
    data = np.concatenate([features(*relief(64, d)).reshape(-1, 3)
                           for d in (.045, .08, .14)])
    params = []
    for width in (1, 2, 2):
        params.extend([rng.normal(0, .5, (width, 3)), np.zeros(3)])
    params.extend([rng.normal(0, .4, (12, 32)), np.zeros(32),
                   rng.normal(0, .25, 32), np.zeros(1)])
    m, v = [[np.zeros_like(p) for p in params] for _ in range(2)]
    n = 512
    for step in range(1, 4001):
        f = data[rng.integers(len(data), size=n)]
        rows = np.array(TRAIN)[rng.integers(2, size=n)]
        env = rng.uniform([.6, 0], [1.4, .8], (n,2))
        env[::4] = ENV["standard"]
        history = rng.uniform([.5, 0], [1.5, 1], (n,2))
        history[::3, 1] = 0
        history[1::3, 1] = 1
        y = reference(f, rows[:,1:], env, history)
        pred, (inputs, codes, x, h) = forward(f, rows[:,0], env, history, params)
        # Cross-entropy with fractional coverage labels.
        delta = (pred-y)/n
        dh = delta[:, None]*params[8]*(1-h*h)
        dx = dh@params[6].T
        grads = []
        for i, code in enumerate(codes):
            dz = dx[:,3+3*i:6+3*i]*(1-code*code)
            grads.extend([inputs[i].T@dz, dz.sum(0)])
        grads.extend([x.T@dh, dh.sum(0), h.T@delta, delta.sum()])
        for i, g in enumerate(grads):
            m[i] = .9*m[i]+.1*g
            v[i] = .999*v[i]+.001*g*g
            params[i] -= .006*m[i]/(1-.9**step)/(np.sqrt(v[i]/(1-.999**step))+1e-8)
    for p in params:
        p.flags.writeable = False
    return params


def evaluate(params):
    from alloy_transfer import ALLOYS
    rates, shader, tint, oxide = ALLOYS["brass"]
    z, wet = relief(144, .113)
    q, owners, cuts = mesh(z)
    f = features(z, wet).reshape(-1,3)[owners]
    f[:,0] = cuts
    threshold = np.random.default_rng(4242).random(len(q))
    jobs, report = [], {}
    for climate, conditions in ENV.items():
        for age, state in enumerate(("fresh", "weathered")):
            stem = f"{climate}_{state}"
            env = np.broadcast_to(conditions, (len(q),2))
            history = np.broadcast_to([1.,age], env.shape)
            def predict(fraction, e=env, h=history):
                return forward(f, np.full(len(q), fraction), e, h, params)[0]
            pred = predict(.70)
            target = reference(f, np.array(rates), env, history)
            def mae(a):
                return np.abs(a-target).mean()
            report[stem] = dict(cut_target=target[cuts].mean(), cut_pred=pred[cuts].mean(),
                                mae=mae(pred), bronze_code_mae=mae(predict(.88)),
                                other_env_mae=mae(predict(.70, np.broadcast_to(
                                    ENV["coastal" if climate=="standard" else "standard"], env.shape))),
                                reversed_mae=mae(predict(.70, h=np.broadcast_to([1.,1-age],env.shape))))
            for method, coverage in (("procedural",target), ("separate",pred)):
                name = stem+"_"+method
                write_scene(name, q, coverage > threshold, out=OUT,
                            metal=shader, tint=tint, oxide=oxide)
                jobs.append(f"{OUT}/{name}.vx --seed 4242 --samples 96 --out holdout/{name}.png --stats-out {OUT}/{name}.json")
    (OUT/"test.queue").write_text("\n".join(jobs)+"\n")
    (OUT/"coverage.json").write_text(json.dumps(report, indent=2))


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    weights = train()
    np.savez(OUT/"model.npz", *weights)
    evaluate(weights)
