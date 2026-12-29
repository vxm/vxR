"""Check that live previews preserve the seeded film and report linear luminance."""
import ast
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


binary = Path(sys.argv[1] if len(sys.argv) > 1 else "build/vxR").resolve()
scene = Path(__file__).resolve().parents[1] / "scenes/fog_area.vx"
header = struct.Struct("=8s4IQ4d")


def render(out, w, h, *extra, reject=False):
    args = [binary, "-r", "-scene", scene, "--out", out, "--res", f"{w}x{h}",
            "--seed", "271828", "--threads", "2", "--accel", "bvh", "--quiet",
            "--samples", "3", "--no-denoise", *extra]
    result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=30)
    if reject:
        assert result.returncode > 0, result.stdout
        return
    assert result.returncode == 0, result.stdout
    return out.with_suffix(".npy").read_bytes()


def check_frame(raw, sidecar, w, h):
    assert raw[:8] == b"\x93NUMPY\x01\x00"
    offset = 10 + int.from_bytes(raw[8:10], "little")
    metadata = ast.literal_eval(raw[10:offset].decode("ascii"))
    fmt = metadata["descr"]
    assert metadata["shape"] == (h, w, 3) and not metadata["fortran_order"]
    assert fmt in ("<f8", ">f8") and len(raw) == offset + w*h*24
    pixels = struct.iter_unpack(fmt[0] + "3d", raw[offset:])
    y = [.2126*r + .7152*g + .0722*b for r, g, b in pixels]

    data = sidecar.read_bytes()
    magic, width, height, pw, ph, done, mean, peak, r0, r1 = header.unpack_from(data)
    assert magic == b"VXRLIVE1" and (width, height, done) == (w, h, w*h)
    assert r0 == r1 == 0
    assert math.isclose(mean, math.fsum(y)/done, rel_tol=1e-13)
    assert math.isclose(peak, max(y), rel_tol=1e-13)
    if w > 1:
        assert peak > 1, "Expected unclipped HDR highlights"

    scale = max((w+959)//960, (h+539)//540)
    assert (pw, ph) == ((w+scale-1)//scale, (h+scale-1)//scale)
    rgba = data[header.size:]
    assert len(rgba) == pw*ph*4
    assert rgba[3::4] == b"\xff" * (pw*ph), "Final preview contains holes"
    assert any(rgba[::4]), "Unexpected black preview"


with tempfile.TemporaryDirectory(prefix="vxR live view ") as tmp:
    root = Path(tmp)
    # Exercise a single pixel, partial spans and a partial edge box at half scale.
    for w, h in [(1, 1), (31, 17), (961, 7)]:
        sidecar = root / f"{w}.vxlive"
        reference = render(root / f"plain-{w}.png", w, h)
        observed = render(root / f"live-{w}.png", w, h, "--live-view", sidecar)
        assert observed == reference, f"Live scheduling changed {w}x{h} RGB64"
        check_frame(observed, sidecar, w, h)

    before = sidecar.read_bytes()
    render(root / "collision.png", 1, 1, "--live-view", sidecar, reject=True)
    assert sidecar.read_bytes() == before, "Existing live preview overwritten"

print("Live preview, RGB64 equivalence and linear luminance passed")
