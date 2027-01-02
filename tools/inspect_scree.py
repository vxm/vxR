"""Build the offline Sun Court pixel inspector from the three completed 4K runs.

From the repository root, run python3 tools/inspect_scree.py and open
images/brutalist/heat/scree-inspector.html. Only the crops and a small
locator image are embedded. The NPY links point to the original files beside it.
"""
from base64 import b64encode
import csv
import json
from pathlib import Path

import numpy as np

from compare_scree_paths import HEIGHT, ORIGINAL, WIDTH, Y, compare


RADIUS = 20
STEMS = [ORIGINAL, ORIGINAL.with_name("scree-guided-2spp-4k"),
         ORIGINAL.with_name("scree-guided-6spp-4k")]


def encode(array):
    return b64encode(np.asarray(array, dtype="<f8").tobytes()).decode("ascii")


def reference(rows):
    """Attach the historical sparse checks only to the matching experiment."""
    source = Path(__file__).resolve().parents[1] / "docs" / "scree-paths.csv"
    if not source.is_file():
        return None
    with source.open(newline="") as stream:
        sparse = list(csv.DictReader(stream))
    if len(sparse) != len(rows):
        return None
    checks = []
    for entry, (x, y, *values) in zip(sparse, rows):
        expected = [float(entry[key]) for key in ("original_Y_2", "revised_Y_2", "revised_Y_6")]
        if ((x, y) != (int(entry["x"]), int(entry["y"])) or
                not np.allclose(values, expected, rtol=1e-12, atol=1e-12)):
            return None
        checks.append([entry["event"], float(entry["original_Y_2048_seed819119"]),
                       float(entry["revised_Y_2048_seed819119"])])
    return checks


def generate(stems, output):
    reports, rows = compare(stems)
    if [r["spp"] for r in reports] != [2, 2, 6] or len({r["seed"] for r in reports}) != 1:
        raise ValueError("Expected 2, 2 and 6 samples with the same seed")

    points = [(x, y) for x, y, *_ in rows]
    write_inspector(stems, output, reports, points, reference(rows))


def write_inspector(stems, output, reports, points, checks, bed=False):
    if any(not (RADIUS <= x < WIDTH-RADIUS and RADIUS <= y < HEIGHT-RADIUS)
           for x, y in points):
        raise ValueError("Selected pixel too close to a frame edge for a full crop")

    data = dict(side=2*RADIUS+1, points=points, weights=Y.tolist(), runs=[], checks=checks, bed=bed)
    for stem, report in zip(stems, reports):
        rgb = np.load(str(stem) + ".npy", mmap_mode="r", allow_pickle=False)
        if not data["runs"]:
            # The locator uses a 12 × 12 box average of the original frame.
            data["locator"] = encode(rgb.reshape(180, 12, 320, 12, 3).mean(axis=(1, 3)))
        patches = np.stack([rgb[y-RADIUS:y+RADIUS+1, x-RADIUS:x+RADIUS+1] for x, y in points])
        data["runs"].append(dict(file=stem.name + ".npy", spp=report["spp"],
                                 count=report["pixels_above_100"],
                                 share=report["fraction_of_Y_above_100"],
                                 patches=encode(patches)))
    template = Path(__file__).with_name("scree_inspector.html").read_text(encoding="utf-8")
    payload = json.dumps(data, allow_nan=False).replace("<", r"\u003c")
    output.write_text(template.replace("/*SCREE_DATA*/", payload), encoding="utf-8")


if __name__ == "__main__":
    destination = ORIGINAL.with_name("scree-inspector.html")
    generate(STEMS, destination)
    print(destination)
