"""Recover a seeded live still across a pause, repeated crashes and a torn append."""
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

    def interrupt(attempt, sig):
        # Wait for fresh records beyond the previous attempt's journal.
        start = checkpoint.stat().st_size if checkpoint.exists() else 0
        with (root / f"{attempt}.log").open("w+") as log:
            with subprocess.Popen(command(attempt), stdout=log, stderr=subprocess.STDOUT) as proc:
                deadline = time.monotonic() + 30
                while proc.poll() is None and time.monotonic() < deadline:
                    if checkpoint.exists() and checkpoint.stat().st_size >= start + 65536:
                        break
                    time.sleep(.002)
                proc.send_signal(sig)
                status = proc.wait(timeout=10)
            log.seek(0)
            output = log.read()
        assert status == -sig and checkpoint.stat().st_size >= start + 65536, output
        assert not (root / "frame.npy").exists()
        match = re.search(r"Restored (\d+) pixels from checkpoint", output)
        assert match, output
        return int(match[1])

    initial = interrupt("first", signal.SIGTERM)
    assert initial == 0

    # A different seed or a contiguous-span reader must leave the partial job intact.
    partial = checkpoint.read_bytes()
    run("wrong-seed", reject=True, seed=1)
    run("wrong-layout", reject=True, live=False)
    assert checkpoint.read_bytes() == partial

    first = interrupt("crash1", signal.SIGKILL)
    second = interrupt("crash2", signal.SIGKILL)
    # Simulate a power interruption halfway through the last complete record.
    # Preserve its prefix so a reader must truncate before appending again.
    journal = checkpoint.read_bytes()
    record_size = int.from_bytes(journal[24:32], sys.byteorder)
    records = (len(journal) - 32) // record_size - 1
    assert records > 1
    boundary = 32 + records * record_size
    torn = journal[:boundary + record_size // 2]
    damaged = bytearray(torn)
    damaged[32 + record_size - 1] ^= 1
    checkpoint.write_bytes(damaged)
    run("corrupt-record", reject=True)
    assert checkpoint.read_bytes() == damaged  # No repair if an earlier record failed.
    checkpoint.write_bytes(torn)
    restored = run("resumed")
    assert 0 < first < second < restored < count, (first, second, restored)
    # Each interleaved span here covers four or five pixels.
    assert records * 4 <= restored <= records * 5
    assert checkpoint.read_bytes()[:boundary] == torn[:boundary]
    raw = (root / "frame.npy").read_bytes()
    live = (root / "resumed.vxlive").read_bytes()
    check_live(live, raw)
    run("reference")
    assert raw == (root / "reference.npy").read_bytes()
    assert live == (root / "reference.vxlive").read_bytes()
    for extension in ("exr", "png"):
        assert (root / f"frame.{extension}").read_bytes() == (root / f"reference.{extension}").read_bytes()

    # Restoration alone must republish a complete preview, without tracing more pixels.
    full = checkpoint.read_bytes()
    assert run("reexport") == count
    assert checkpoint.read_bytes() == full
    assert live == (root / "reexport.vxlive").read_bytes()
    assert raw == (root / "frame.npy").read_bytes()

print(f"Restored {first}, {second}, then {restored}/{count} live pixels after SIGTERM, "
      "two SIGKILLs and a torn tail. RGB64, live previews, EXR and PNG matched.")
