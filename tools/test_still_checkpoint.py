"""Interrupt a seeded still and verify recovery from its binary64 journal."""
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time


binary = Path(sys.argv[1] if len(sys.argv) > 1 else "build/vxR").resolve()
layers = "diffuse specular transmission engraving subsurface emission volume".split()


with tempfile.TemporaryDirectory(prefix="vxR still checkpoint ") as tmp:
    root = Path(tmp)
    scene = root / "fog.vx"
    source = Path("scenes/fog_area.vx").read_text()
    scene.write_text(source)
    journal = root / "frame.checkpoint"

    def command(name, workers=1, seed=42):
        # Cross the first 64-pixel span with a higher sample budget.
        return [binary, "-r", "-scene", scene, "--threads", str(workers),
                "--res", "96x64", "--seed", str(seed), "--accel", "bvh",
                "--samples", "12", "--detail", "21,0,57,24,32", "--light-paths",
                "--out", root / f"{name}.png", "--stats-out", root / f"{name}.json",
                *([] if name == "reference" else ["--checkpoint", journal])]

    def run(name, seed=42, expected=0):
        result = subprocess.run(command(name, seed=seed), stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, timeout=90)
        if result.returncode != expected:
            raise RuntimeError(f"{name} exited with {result.returncode}\n{result.stdout}")
        return result.stdout

    # Wait for several 64-pixel spans beyond the header. The last write
    # may be incomplete, so leave at least one full record to restore.
    with (root / "interrupted.log").open("w+") as log:
        with subprocess.Popen(command("resumed", workers=2), stdout=log,
                              stderr=subprocess.STDOUT) as proc:
            deadline = time.monotonic() + 30
            while proc.poll() is None and time.monotonic() < deadline:
                if journal.exists() and journal.stat().st_size >= 65536:
                    break
                time.sleep(.002)
            if proc.poll() is None:
                proc.kill()
            status = proc.wait()
        log.seek(0)
        assert status < 0 and journal.exists() and journal.stat().st_size > 32, log.read()
    assert not (root / "resumed.png").exists()

    # Invalid resumes must leave the interrupted job recoverable.
    before = journal.read_bytes()
    run("resumed", seed=43, expected=1)
    assert journal.read_bytes() == before
    scene.write_text(source.replace("intensity = 8", "intensity = 4"))
    assert scene.read_text() != source
    run("resumed", expected=1)
    assert journal.read_bytes() == before
    scene.write_text(source)

    # Exercise a torn append even if the process exited between writes.
    record_size = int.from_bytes(before[24:32], sys.byteorder)
    complete = (len(before)-32)//record_size
    journal.write_bytes(before[:32 + complete*record_size] + b"partial record")
    log = run("resumed")
    restored = re.search(r"Restored (\d+) pixels from checkpoint", log)
    assert restored and 0 < int(restored[1]) == complete*64 < 96*64, log
    run("reference")
    counters = []
    for name in ("reference", "resumed"):
        stats = json.loads((root / f"{name}.json").read_text())
        assert stats["checks"]["all_ok"] and stats["config"]["light_paths"]
        if name == "resumed":
            assert stats["config"]["restored_pixels"] == complete*64
            assert 0 < stats["config"]["restored_render_seconds"] < stats["timings_sec"]["render_wall"]
        assert stats["counters"]["ray_primary"] == 96*64*12 + 57*24*(32-12)
        counters.append(stats["counters"])
        for extension in ("exr", "png"):
            assert (root / f"{name}.{extension}").stat().st_size > 0
    assert counters[0] == counters[1], (counters[0], counters[1])
    for suffix in [".npy", *(f".{key}.npy" for key in layers), ".reconstructed.npy"]:
        original = (root / ("reference" + suffix)).read_bytes()
        assert original and original == (root / ("resumed" + suffix)).read_bytes(), suffix

    # A finished journal can also regenerate an export with no new samples.
    full = journal.read_bytes()
    assert "Restored 6144 pixels" in run("reexport")
    assert journal.read_bytes() == full
    assert (root / "reexport.npy").read_bytes() == (root / "reference.npy").read_bytes()

    # Damage a byte inside the first span, away from a possibly torn tail.
    damaged = bytearray(journal.read_bytes())
    damaged[256] ^= 1
    journal.write_bytes(damaged)
    run("resumed", expected=1)

    # A non-square frame with a short final span, no guides and no stats.
    sky = root / "sky.exr"
    sky.write_bytes((root / "reference.exr").read_bytes())
    source += """
node
{
name = "sky"
type = "vxImage"
active = "true"
    imagePath = "sky.exr"
    gain = 0
    gamma = 1
}
node
{
name = "dome"
type = "vxDome"
active = "true"
    imageNode = "sky"
    lightImageNode = "sky"
    radius = 1000
    intensity = 0.78
    yaw = 132
    lightClamp = 0
}
"""
    scene.write_text(source.replace('type = "vxCamera"', 'type = "vxCamera"\n'
                      '    lensModel = "spherical"\n    lensFile = "objective.lens"'))
    lens = root / "objective.lens"
    lens.write_bytes(Path("data/lenses/triplet.lens").read_bytes())
    cp = root / "nested" / "queued.vxcp"
    queue = root / "list.queue"
    line = f'"{scene}" --out "{root}/small.png" --checkpoint "{cp}"\n'
    queue.write_text(line)
    args = [binary, "--queue", queue, "--threads", "1", "--rng", "path",
            "--res", "19x7", "--samples", "4", "--no-denoise", "--resume"]

    def queued(expected=0):
        result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, timeout=30)
        assert result.returncode == expected, result.stdout
        return result.stdout

    queued()
    assert "Skipping completed" in queued()
    master = (root / "small.npy").read_bytes()
    (root / "small.npy").unlink()
    assert "Restored 133 pixels" in queued()
    assert master == (root / "small.npy").read_bytes()
    saved = cp.read_bytes()
    sky.write_bytes((root / "small.exr").read_bytes())
    assert "Checkpoint differs" in queued(1)
    sky.write_bytes((root / "reference.exr").read_bytes())
    lens.write_bytes(Path("data/lenses/garden-44.lens").read_bytes())
    assert "Checkpoint differs" in queued(1)
    queue.write_text(line + line)
    queued(2)
    queue.write_text(line.replace(str(cp), str(root / "small.npy")))
    queued(1)
    assert cp.read_bytes() == saved and (root / "small.npy").read_bytes() == master

print("Still checkpoint recovery, raw layers, reconstruction and counters passed")
