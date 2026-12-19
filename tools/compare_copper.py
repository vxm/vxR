"""Check the four copper renders and compare their linear RGB64 masters."""
import json
from pathlib import Path

import numpy as np

root = Path("images/copper")
settings = None
report = {}
for history in ("cut_first", "cut_last"):
    pair = []
    times = []
    for method in ("procedural", "learned"):
        name = history + "_" + method
        info = json.loads((root / (name + ".json")).read_text())
        assert info["checks"]["all_ok"] and not info["build"]["fast_math"]
        if settings is None:
            settings = info["config"]
        assert info["config"] == settings
        rgb = np.load(root / (name + ".npy"), mmap_mode="r")
        assert rgb.shape == (2160, 3840, 3) and rgb.dtype == np.float64
        assert np.isfinite(rgb).all()
        pair.append(rgb)
        times.append(info["timings_sec"]["total"])
    # Fixed central crop avoids diluting errors with the surrounding floor.
    rect = np.s_[360:1800,1200:2640]
    delta = pair[1][rect] - pair[0][rect]
    report[history] = dict(seconds=times, mae=np.abs(delta).mean(),
                           rmse=np.sqrt(np.mean(delta**2)),
                           relative_mae=np.abs(delta).mean()/pair[0][rect].mean())
print(json.dumps(report, indent=2))
