"""Exercise the dolly EXR filter on short deterministic clips from the checkout root."""
from pathlib import Path
import subprocess
import sys
import tempfile

binary = sys.argv[1] if len(sys.argv) > 1 else "./build/vxR"
common = ["--res", "64x36", "--seed", "19", "--threads", "2", "--accel", "bvh"]


def run(*args, expected=0):
    p = subprocess.run([binary, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if p.returncode != expected:
        raise RuntimeError(f"{args} returned {p.returncode}, expected {expected}\n{p.stdout}")
    return p.stdout


with tempfile.TemporaryDirectory(prefix="vxR temporal ") as tmp:
    root = Path(tmp)
    scene = root / "shot.vx"
    fixture = Path("scenes/ab_spheres.vx").read_text().replace(
        "../images/", str(Path("images").resolve()) + "/")
    moving = fixture.replace("start = 0.0", "start = 5").replace(
        "end = 1.0", "end = 12\n    dollyStart = 0\n    dollyEnd = 0.7\n    stableSamples = 1")
    scene.write_text(moving)

    def render(stem):
        run("-r", "-scene", scene, *common, "--samples", "4", "--no-denoise",
            "--quiet", "--out", root / f"{stem}.exr")

    def frames(stem, count=7):
        return [(root / f"{stem}.{i:04d}.exr").read_bytes() for i in range(5, 5 + count)]

    def filter_clip(src, dst, count, *extra, expected=0):
        return run("--temporal", scene, root / f"{src}.exr", root / f"{dst}.exr",
                   str(count), *common, *extra, expected=expected)

    render("move")
    original = frames("move")
    assert len(set(original)) > 1
    filter_clip("move", "single", 7, "--threads", "1")
    filter_clip("move", "multi", 7)
    assert frames("multi") == frames("single") != original
    # Truncating a preview keeps the full camera path and only changes the
    # two boundary frames that no longer have both future neighbors.
    filter_clip("move", "prefix", 5)
    assert frames("prefix", 5)[:3] == frames("multi")[:3]
    filter_clip("move", "one", 1)
    assert frames("one", 1) == original[:1]
    assert "already exists" in filter_clip("move", "move", 7, expected=1)
    assert "already exists" in filter_clip("move", "multi", 7, expected=1)
    assert "missing frame" in filter_clip("prefix", "absent", 7, expected=1)
    assert "resolution" in filter_clip("move", "wrong", 7, "--res", "32x18", expected=1)
    filter_clip("move", "wrong", 8, expected=1)
    filter_clip("move", "wrong", 0, expected=2)
    filter_clip("move", "wrong", 2, "--samples", "4", expected=2)
    assert not list(root.glob("wrong.*")) and not list(root.glob("absent.*"))
    assert frames("move") == original

    # An unmoving thin-lens camera with stable sampling is a fixed point.
    scene.write_text(moving.replace("dollyEnd = 0.7", "dollyEnd = 0").replace(
        "lensSize = 0.0", "lensSize = 0.02\n    thinLens = 1"))
    render("static")
    assert len(set(frames("static"))) == 1
    filter_clip("static", "still", 7)
    assert frames("static") == frames("still")
    scene.write_text(fixture)
    assert "dolly" in filter_clip("move", "wrong", 1, expected=1)
    for invalid_end in ("4", "5", "6.5"):
        scene.write_text(moving.replace("end = 12", f"end = {invalid_end}"))
        assert "vxClock" in filter_clip("move", "wrong", 1, expected=1)
    scene.write_text(moving + '\nnode\n{\nname = "other"\ntype = "vxRenderSettings"\nactive = "true"\n}\n')
    assert "single active" in filter_clip("move", "wrong", 1, expected=1)
    assert not list(root.glob("*.part"))

print("Temporal filter tests passed")
