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
    for bad in ["missing.vx", "scenes/ab_grid.vx --adaptive nan",
                "scenes/ab_grid.vx --adaptive 0", "scenes/ab_grid.vx --adaptive 1.5", "scenes/ab_grid.vx --res bad", '"open',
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
    # Stop on the first failure, reporting both the source line and the
    # completed prefix even when the failure is midway through the queue.
    for completed, prefix in enumerate(("", first + "\n")):
        queue.write_text(f'{prefix}scenes/ab_grid.vx --out "{root}/bad.npy"\n'
                         f'scenes/ab_grid.vx --out "{root}/skipped.png"\n')
        log = run("--queue", queue, *shared, expected=1)
        assert f":{completed+1}: failed scenes/ab_grid.vx after {completed} completed jobs" in log
        assert f"[queue {completed+2}/{completed+2}]" not in log
        assert not (root / "skipped.npy").exists()
    # A tolerance change must invalidate only the adaptive job.
    queue.write_text(first + f'\nscenes/ab_spheres.vx --samples 96 --adaptive 0.08 --out "{root}/auto.png"\n')
    run("--queue", queue, *shared)
    queue.write_text(queue.read_text().replace("0.08", "0.12"))
    assert run("--queue", queue, *shared, "--resume").count("Skipping completed") == 1
    run("-r", "-scene", "scenes/ab_spheres.vx", *shared, "--samples", "96",
        "--adaptive", "0.12", "--threads", "1", "--out", root / "auto-single.png")
    assert (root / "auto.npy").read_bytes() == (root / "auto-single.npy").read_bytes()

    # Interrupt a separate process while it is rendering job two.
    queue = root / "restart.queue"
    queue.write_text(f'scenes/ab_spheres.vx --out "{root}/still.png"\n'
                     f'scenes/ab_grid.vx --out "{root}/second.png" --samples 50\n')
    with subprocess.Popen([binary, "--queue", queue, *shared], stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True) as proc:
        second = False
        for line in proc.stdout:
            second |= "[queue 2/2]" in line
            if second and line.startswith("Using "):
                proc.kill()
                break
        assert proc.wait() < 0, "expected to interrupt second job"

    def stamps():
        return {f.name: f.stat().st_mtime_ns for f in root.glob("still.*")}

    before = stamps()
    assert len(before) == 3
    resume = ["--queue", queue, *shared, "--resume"]
    assert run(*resume).count("Skipping completed") == 1
    assert stamps() == before and (root / "second.png").exists()
    assert run(*resume).count("Skipping completed") == 2
    (root / "still.exr").write_bytes(b"truncated")
    assert run(*resume).count("Skipping completed") == 1
    assert (root / "still.exr").stat().st_size > 9
    (root / "still.npy").unlink()
    assert run(*resume).count("Skipping completed") == 1
    assert "Skipping completed" not in run(*resume, "--seed", "43")

    # A damaged record must not be trusted.
    state = Path(str(queue) + ".state")
    (state / "1.job").write_text("incomplete")
    assert run(*resume, "--seed", "43").count("Skipping completed") == 1

    # A prescription change invalidates just its camera, even with an
    # unchanged scene file and the same command line.
    optical = root / "optical.vx"
    optical.write_text(Path("scenes/fog_area.vx").read_text().replace(
        'type = "vxCamera"', 'type = "vxCamera"\n    lensModel = "spherical"\n'
        '    lensFile = "camera.lens"'))
    lens = root / "camera.lens"
    lens.write_text(Path("data/lenses/triplet.lens").read_text())
    queue.write_text(first + f'\n"{optical}" --out "{root}/lens.png"\n')
    run(*resume)
    assert run(*resume).count("Skipping completed") == 2
    original_lens = (root / "lens.npy").read_bytes()
    lens.write_text(Path("data/lenses/garden-44.lens").read_text())
    assert run(*resume).count("Skipping completed") == 1
    assert original_lens != (root / "lens.npy").read_bytes()

    scene = root / "move.vx"
    scene.write_text(Path("scenes/ab_spheres.vx").read_text().replace(
        "end = 1.0", "end = 3\n    dollyStart = 0\n    dollyEnd = 0.2"))
    queue.write_text(f'"{scene}" --out "{root}/move.exr"\n')
    with subprocess.Popen([binary, *resume], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True) as proc:
        for line in proc.stdout:
            if "Frame 1 dolly" in line:
                proc.kill()
                break
        assert proc.wait() < 0
    assert run(*resume).count("Skipping completed") == 1
    frame = root / "move.0001.exr"
    frame.unlink()
    assert run(*resume).count("Skipping completed") == 2 and frame.exists()
    # Refusing to overwrite an EXR must preserve every valid checkpoint.
    assert "Output exists" in run("--queue", queue, *shared, expected=1)
    assert run(*resume).count("Skipping completed") == 3
    queue.write_text(f'"{scene}" --out "{root}/pose.png"\n')
    run(*resume)
    scene.write_text(scene.read_text().replace("dollyEnd = 0.2", "dollyEnd = 0.3") + "\n")
    assert "Skipping completed" not in run(*resume)
    glass = root / "glass.vx"
    glass.write_text(Path("scenes/ab_spheres.vx").read_text().replace(
        "refractionCoefficent = 0.0", "refractionCoefficent = 0.8"))
    queue.write_text(f'"{glass}" --out "{root}/glass.png"\n')
    run(*resume)
    raw = root / "glass.npy"
    baseline = raw.read_bytes()
    assert "Skipping completed" not in run(*resume, "--split-glass")
    split = raw.read_bytes()
    assert split != baseline
    assert "Skipping completed" in run(*resume, "--split-glass")
    planes = [*resume, "--split-glass", "--light-paths"]
    assert "Skipping completed" not in run(*planes)
    assert raw.read_bytes() == split
    assert "Skipping completed" in run(*planes)
    (root / "glass.engraving.npy").unlink()
    assert "Skipping completed" not in run(*planes)
    assert (root / "glass.engraving.npy").exists()
    assert (root / "glass.reconstructed.npy").exists()
    assert "Skipping completed" not in run(*planes, "--detail", "1,2,3,4,8")
    assert "Skipping completed" in run(*planes, "--detail", "1,2,3,4,8")
    assert "Skipping completed" not in run(*planes, "--detail", "1,2,3,4,9")
    run(*planes, "--detail", "45,1,4,1,5", expected=1)
    run(*planes, "--detail", "1,1,4,1,2", expected=1)
    run("-r", "-scene", glass, *shared, "--threads", "1", "--split-glass",
        "--out", root / "single.png")
    assert split == (root / "single.npy").read_bytes()
    glass.write_text(glass.read_text().replace("rayDepth = 2", "rayDepth = 4").replace(
        'name = "shader_a"', 'name = "shader_a"\n    brdf = "ggx"\n    roughness = 0.4'))
    run(*resume, "--split-glass")
    untargeted = raw.read_bytes()
    assert "Skipping completed" not in run(*resume, "--split-glass", "--caustics")
    targeted = raw.read_bytes()
    assert targeted != untargeted
    run("-r", "-scene", glass, *shared, "--threads", "1", "--split-glass", "--caustics",
        "--out", root / "single.png")
    assert targeted == (root / "single.npy").read_bytes()
    # Without a detected HDR sun, the manifold option reduces to the cone.
    assert "Skipping completed" not in run(*resume, "--split-glass", "--manifold")
    assert raw.read_bytes() == targeted
    assert "Skipping completed" in run(*resume, "--split-glass", "--manifold")
    # Non-dolly clocks still need distinct outputs, including both sidecars.
    scene.write_text(Path("scenes/ab_spheres.vx").read_text().replace("end = 1.0", "end = 2"))
    queue.write_text(f'"{scene}" --out "{root}/animation.png"\n')
    run(*resume)
    for ext in ("exr", "npy", "png"):
        assert all((root / f"animation.{i:04d}.{ext}").is_file() for i in range(2))
    assert run(*resume).count("Skipping completed") == 1
    (root / "animation.0000.npy").unlink()
    assert "Skipping completed" not in run(*resume)

    # Stable sampling also fixes the seed used to fill a random grid.
    scene.write_text(Path("scenes/ab_grid.vx").read_text().replace(
        "end = 1.0", "end = 1.0\n    stableSamples = 1").replace(
        "../images/", str(Path("images").resolve()) + "/"))
    for name, extra in (("default", []), ("zero", ["--seed", "0"]), ("other", ["--seed", "1"])):
        run("-r", "-scene", scene, *shared[:-2], *extra, "--out", root / f"{name}.png")
    assert (root / "default.npy").read_bytes() == (root / "zero.npy").read_bytes()
    assert (root / "default.npy").read_bytes() != (root / "other.npy").read_bytes()
print("Render queue tests passed")
