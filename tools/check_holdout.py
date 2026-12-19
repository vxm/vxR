"""Evaluate the saved model against linear extrapolation without refitting."""
import json
import numpy as np
from brass_holdout import TRAIN, ENV, OUT, reference, forward, features, mesh, relief
from alloy_transfer import ALLOYS

z, wet = relief(144, .113)
q, owners, cuts = mesh(z)
f = features(z, wet).reshape(-1,3)[owners]
f[:,0] = cuts
with np.load(OUT/"model.npz") as archive:
    weights = [archive[f"arr_{i}"] for i in range(10)]
assert all(p.dtype == np.float64 and np.isfinite(p).all() for p in weights)
assert min(m[0] for m in TRAIN) > .70
report = json.loads((OUT/"coverage.json").read_text())
for climate, conditions in ENV.items():
    for age, state in enumerate(("fresh", "weathered")):
        key = f"{climate}_{state}"
        env = np.broadcast_to(conditions, (len(q),2))
        history = np.broadcast_to([1.,age], env.shape)
        y = reference(f, np.array(ALLOYS["brass"][0]), env, history)
        copper, bronze = [reference(f, np.array(row[1:]), env, history) for row in TRAIN]
        linear = np.clip(copper+(.70-TRAIN[0][0])/(TRAIN[1][0]-TRAIN[0][0])*(bronze-copper), 0, 1)
        pred = forward(f, np.full(len(q),.70), env, history, weights)[0]
        np.testing.assert_allclose(np.abs(pred-y).mean(), report[key]["mae"], atol=1e-12)
        print(key, "linear MAE", np.abs(linear-y).mean(), "network MAE", report[key]["mae"])
