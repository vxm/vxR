"""Run from the checkout root after building vxR."""
from pathlib import Path
import subprocess
import sys
import tempfile

binary = sys.argv[1] if len(sys.argv) > 1 else "./build/vxR"
shared = ["--res", "48x32", "--samples", "2", "--threads", "2",
          "--no-denoise", "--quiet", "--seed", "42"]


def run(*args, expected=0):
    proc = subprocess.run([binary, *args], stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True)
    if proc.returncode != expected:
        raise RuntimeError(proc.stdout)
    return proc.stdout


with tempfile.TemporaryDirectory(prefix="vxR queue ") as tmp:
    root = Path(tmp)
    queue = root / "jobs.txt"
    first = f'scenes/ab_spheres.vx --out "{root}/first.png" --samples 1'
    for bad in ["missing.vx", "scenes/ab_grid.vx --res bad", '"open',
                "scenes/ab_grid.vx --unknown", "scenes/ab_grid.vx --out"]:
        queue.write_text(first + "\n" + bad + "\n")
        assert ":2:" in run("--queue", queue, *shared, expected=2)
        assert not (root / "first.npy").exists()
    queue.write_text("# nothing to do\n")
    run("--queue", queue, *shared, expected=2)
    queue.write_text(f'# render list\n\n{first}\n"scenes/ab_grid.vx" --out "{root}/next.png"\n')
    log = run("--queue", queue, *shared)
    assert log.index("[queue 1/2]") < log.index("[queue 2/2]")
    for name, scene, samples in [("first", "ab_spheres", "1"), ("next", "ab_grid", "2")]:
        run("-r", "-scene", f"scenes/{scene}.vx", *shared, "--samples", samples,
            "--out", root / f"{name}-single.png")
        assert (root / f"{name}.npy").read_bytes() == (root / f"{name}-single.npy").read_bytes()
    queue.write_text(f'scenes/ab_grid.vx --out "{root}/bad.npy"\n'
                     f'scenes/ab_grid.vx --out "{root}/skipped.png"\n')
    run("--queue", queue, *shared, expected=1)
    assert not (root / "skipped.npy").exists()
print("Render queue tests passed")
