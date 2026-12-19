"""Evaluate frozen copper codes on two synthetic alloy response curves."""
import argparse
import json
from pathlib import Path
import numpy as np
from copper_history import features, mesh, relief, write_scene

OUT = Path("images/alloys")
# Synthetic rate parameters (offset, moisture, depth), not corrosion data.
ALLOYS = {
    "bronze": ((.18, 1.8, 4.), 'conductor = "bronze"', "220 160 96", "17 63 48"),
    "brass": ((.10, 1.25, 2.), "metallic = 1", "238 183 83", "54 69 33"),
}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--anchored", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    z, wet = relief(144, .113)
    q, owners, cuts = mesh(z)
    f = features(z, wet).reshape(-1, 3)[owners]
    f[:, 0] = cuts
    threshold = np.random.default_rng(4242).random(len(q))
    with np.load("images/copper/decoder.npz") as model:
        codes, w, b, a, c = (model[k] for k in ("codes", "w", "b", "a", "c"))
        np.testing.assert_array_equal(model["ages"][[0,4,8]], [0,.5,1])

    def decode(code):
        return 1/(1+np.exp(-(np.tanh(f@w[:3]+code@w[3:]+b)@a+c)))

    direction = codes[8]-codes[0]
    frozen = [decode(codes[0]), decode(codes[0]+direction)]
    midpoint = decode(codes[4])
    report = {}
    jobs = []
    for alloy, (rates, shader, tint, oxide) in ALLOYS.items():
        rate = rates[0]+rates[1]*f[:,1]+rates[2]*f[:,2]

        def reference(age):
            return -np.expm1(-np.where(cuts, age, 1.)*rate)

        for age, label in enumerate(("fresh", "weathered")):
            target = reference(age)
            # Separate diagnostic given an entire half-exposure reference field.
            anchored = np.clip(reference(.5)+frozen[age]-midpoint, 0, 1)
            stem = alloy+"_"+label
            report[stem] = dict(
                target=target[cuts].mean(), frozen=frozen[age][cuts].mean(),
                cut_mae=np.abs(frozen[age]-target)[cuts].mean(),
                exterior_mae=np.abs(frozen[age]-target)[~cuts].mean(),
                anchored_cut_mae=np.abs(anchored-target)[cuts].mean())
            methods = [("procedural", target), ("transfer", frozen[age])]
            if args.anchored:
                methods = [("anchored", anchored)]
            for method, coverage in methods:
                name = stem+"_"+method
                write_scene(name, q, coverage > threshold, out=OUT,
                            metal=shader, tint=tint, oxide=oxide)
                jobs.append(f"{OUT}/{name}.vx --seed 4242 --samples 96 --out alloys/{name}.png --stats-out {OUT}/{name}.json")
    (OUT/("anchored.queue" if args.anchored else "transfer.queue")).write_text("\n".join(jobs)+"\n")
    (OUT/"coverage.json").write_text(json.dumps(report, indent=2))
    np.save(OUT/"direction.npy", direction)


if __name__ == "__main__":
    main()
