"""Pause a seeded live still with SIGTERM and verify a fresh process resumes it."""
import math
from pathlib import Path
import re
import signal
import struct
import subprocess
import sys
import tempfile
import time


binary = Path(sys.argv[1] if len(sys.argv) > 1 else "build/vxR").resolve()
scene = Path(__file__).resolve().parents[1] / "scenes/fog_area.vx"
# Exercise clipped interleaved spans along both edges.
width, height = 131, 73
count = width * height
header = struct.Struct("=8s4IQ4d")


def check_live(frame, raw):
    magic, w, h, pw, ph, done, mean, peak, _, _ = header.unpack_from(frame)
    assert magic == b"VXRLIVE1" and (w, h, pw, ph) == (width, height) * 2
    assert done == count and frame[header.size+3::4] == b"\xff" * count
    assert raw[:8] == b"\x93NUMPY\x01\x00"
    start = 10 + int.from_bytes(raw[8:10], "little")
    assert b"'descr': '<f8'" in raw[:start] and len(raw) == start + count * 24
    y = [.2126*r + .7152*g + .0722*b for r, g, b in struct.iter_unpack("<3d", raw[start:])]
    assert math.isclose(mean, math.fsum(y)/count, rel_tol=1e-13)
    assert math.isclose(peak, max(y), rel_tol=1e-13)


with tempfile.TemporaryDirectory(prefix="vxR live checkpoint ") as tmp:
    root = Path(tmp)
    checkpoint = root / "frame.vxcp"

    def command(attempt, seed=271828, live=True):
        out = "reference" if attempt == "reference" else "frame"
        args = [binary, "-r", "-scene", scene, "--threads", "2", "--accel", "bvh",
                "--res", f"{width}x{height}", "--samples", "8", "--seed", str(seed),
                "--quiet", "--out", root / f"{out}.png"]
        if live:
            args += ["--live-view", root / f"{attempt}.vxlive"]
        if out != "reference":
            args += ["--checkpoint", checkpoint]
        return args

    def run(attempt, reject=False, **options):
        result = subprocess.run(command(attempt, **options), stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, timeout=60)
        assert result.returncode == (1 if reject else 0), result.stdout
        if not reject and attempt != "reference":
            match = re.search(r"Restored (\d+) pixels from checkpoint", result.stdout)
            assert match, result.stdout
            return int(match[1])

    # Wait for durable spans rather than the first one-second UI update.
    with (root / "first.log").open("w+") as log:
        with subprocess.Popen(command("first"), stdout=log, stderr=subprocess.STDOUT) as proc:
            deadline = time.monotonic() + 30
            while proc.poll() is None and time.monotonic() < deadline:
                if checkpoint.exists() and checkpoint.stat().st_size >= 65536:
                    break
                time.sleep(.002)
            proc.terminate()
            status = proc.wait(timeout=10)
        log.seek(0)
        assert status == -signal.SIGTERM and checkpoint.exists(), log.read()
    assert not (root / "frame.npy").exists()

    # A different seed or a contiguous-span reader must leave the partial job intact.
    partial = checkpoint.read_bytes()
    run("wrong-seed", reject=True, seed=1)
    run("wrong-layout", reject=True, live=False)
    assert checkpoint.read_bytes() == partial

    restored = run("resumed")
    assert 0 < restored < count, restored
    raw = (root / "frame.npy").read_bytes()
    live = (root / "resumed.vxlive").read_bytes()
    check_live(live, raw)
    run("reference")
    assert raw == (root / "reference.npy").read_bytes()
    assert live == (root / "reference.vxlive").read_bytes()

    # Restoration alone must republish a complete preview, without tracing more pixels.
    full = checkpoint.read_bytes()
    assert run("reexport") == count
    assert checkpoint.read_bytes() == full
    assert live == (root / "reexport.vxlive").read_bytes()
    assert raw == (root / "frame.npy").read_bytes()

print(f"Restored {restored}/{count} live pixels after SIGTERM. RGB64 and live previews matched.")
