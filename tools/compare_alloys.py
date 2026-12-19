"""Validate 4K RGB64 renders and produce a local side-by-side viewer."""
import argparse
import json
from pathlib import Path
import numpy as np

parser = argparse.ArgumentParser()
parser.add_argument("--holdout", action="store_true")
holdout = parser.parse_args().holdout
root = Path("images/holdout" if holdout else "images/alloys")
settings = None
report = {}
methods = ("procedural", "separate") if holdout else ("procedural", "transfer", "anchored")
rect = np.s_[360:1800,1200:2640]
html = """<!doctype html><meta charset=utf-8><title>Copper history transfer</title>
<style>body{background:#16191b;color:#eee;font:16px system-ui;margin:3%}
section{display:grid;grid-template-columns:repeat(3,1fr);gap:1%}
img{width:100%;display:block;margin:8px 0}a{color:#8ddac7}h2{margin-top:3%}</style>
<h1>Copper history transfer</h1>
<p>From left to right, procedural reference, frozen copper and half-exposure calibration.
Select an image for 4K. Errors use the central 1440 × 1440 linear RGB crop.
Bronze uses measured reflectance. Brass uses a tinted metal approximation.
Weathering targets are synthetic.</p>"""
if holdout:
    html = html.split("<h1>")[0].replace("repeat(3", "repeat(2").replace(
        "Copper history transfer", "Brass holdout") + """<h1>Brass held out of training</h1>
<p>Procedural brass on the left and separate embeddings on the right.
Select an image for 4K. Relative RGB errors use the central 1440 × 1440 pixels.
Both climates use synthetic weathering under identical lighting. Brass is a tinted metal approximation.</p>"""
for alloy in (("standard", "coastal") if holdout else ("bronze", "brass")):
    for state in ("fresh", "weathered"):
        stem = alloy+"_"+state
        html += f"<h2>{alloy.title()} · {state} cut</h2><section>"
        for method in methods:
            name = stem+"_"+method
            info = json.loads((root/(name+".json")).read_text())
            assert info["checks"]["all_ok"] and not info["build"]["fast_math"]
            if settings is None:
                settings = info["config"]
            assert info["config"] == settings
            rgb = np.load(root/(name+".npy"), mmap_mode="r")
            assert rgb.shape == (2160, 3840, 3) and rgb.dtype == np.float64
            assert np.isfinite(rgb).all()
            if method == "procedural":
                ref = rgb[rect]
            delta = rgb[rect]-ref
            error = np.abs(delta).mean()/ref.mean()
            report[name] = dict(relative_mae=error, rmse=np.sqrt(np.mean(delta**2)),
                                seconds=info["timings_sec"]["total"])
            html += f"""<div>{method.title()} · {error:.2%}
<a href="{name}.png"><img src="{name}.png" alt="{name}"></a>
<a href="{name}.npy">Raw RGB64</a></div>"""
        html += "</section>"
(root/"index.html").write_text(html)
(root/"errors.json").write_text(json.dumps(report, indent=2))
for name, data in report.items():
    print(name, round(data['seconds']), f"{data['relative_mae']:.2%}")
