#!/usr/bin/env python3
"""Measure whether a temporal EXR sequence reduces adjacent-frame flicker.

Reads linear RGB EXRs, maps them with the renderer's filmic luminance curve
and sRGB encode (MathUtils::displayColor), then reports mean absolute
display-luminance change between neighboring frames.

tools/compare_temporal.py has no motion-compensated or second-difference
metric, so this test stays on adjacent-frame display luminance. A
higher-quality reference is optional; without one the check is flicker-only.

Exit status is 0 only when every before/after pair reduces that metric.
"""

from __future__ import annotations

import argparse
import array
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
FRAME_RE = re.compile(r"^(?P<stem>.+)\.(?P<frame>\d{4})\.exr$")
# Same luminance weights as MathUtils::displayColor.
DISPLAY_LUMA = (0.2126729, 0.7151522, 0.0721750)
# Rec.709, used only for the linear mean-luminance brightness check.
LINEAR_LUMA = (0.2126, 0.7152, 0.0722)

READER_SOURCE = r"""
#include "tinyexr.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>

int main(int argc, char **argv)
{
	if (argc != 2) return 1;
	float *raw = nullptr;
	int width = 0, height = 0;
	const char *error = nullptr;
	if (LoadEXR(&raw, &width, &height, argv[1], &error) != TINYEXR_SUCCESS)
	{
		std::fprintf(stderr, "%s: %s\n", argv[1], error ? error : "EXR decoding failed");
		if (error) FreeEXRErrorMessage(error);
		return 1;
	}
	std::unique_ptr<float, decltype(&std::free)> pixels(raw, std::free);
	if (width <= 0 || height <= 0)
	{
		std::fprintf(stderr, "%s: empty EXR\n", argv[1]);
		return 1;
	}
	const unsigned char header[8] = {
		static_cast<unsigned char>(width),
		static_cast<unsigned char>(width >> 8),
		static_cast<unsigned char>(width >> 16),
		static_cast<unsigned char>(width >> 24),
		static_cast<unsigned char>(height),
		static_cast<unsigned char>(height >> 8),
		static_cast<unsigned char>(height >> 16),
		static_cast<unsigned char>(height >> 24),
	};
	if (std::fwrite(header, 1, 8, stdout) != 8) return 1;
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const float *p = raw + 4 * (y * width + x);
			const float rgb[3] = {p[0], p[1], p[2]};
			if (!std::isfinite(rgb[0]) || !std::isfinite(rgb[1]) || !std::isfinite(rgb[2]))
			{
				std::fprintf(stderr, "%s: nonfinite pixel at (%d, %d)\n", argv[1], x, y);
				return 1;
			}
			if (std::fwrite(rgb, sizeof(float), 3, stdout) != 3) return 1;
		}
	}
	return 0;
}
"""


def filmic(x):
    if not (x > 0.0):
        return 0.0
    y = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14)
    if y < 0.0:
        return 0.0
    if y > 1.0:
        return 1.0
    return y


def srgb_encode(linear):
    if not (linear > 0.0):
        return 0.0
    if linear >= 1.0:
        return 1.0
    if linear <= 0.0031308:
        return linear * 12.92
    return 1.055 * (linear ** (1.0 / 2.4)) - 0.055


def display_luma(r, g, b):
    r = r if r > 0.0 else 0.0
    g = g if g > 0.0 else 0.0
    b = b if b > 0.0 else 0.0
    lum = DISPLAY_LUMA[0] * r + DISPLAY_LUMA[1] * g + DISPLAY_LUMA[2] * b
    if not (lum > 1e-12):
        return 0.0
    scale = filmic(lum) / lum
    rd = srgb_encode(min(r * scale, 1.0))
    gd = srgb_encode(min(g * scale, 1.0))
    bd = srgb_encode(min(b * scale, 1.0))
    return DISPLAY_LUMA[0] * rd + DISPLAY_LUMA[1] * gd + DISPLAY_LUMA[2] * bd


def linear_luma(r, g, b):
    return LINEAR_LUMA[0] * r + LINEAR_LUMA[1] * g + LINEAR_LUMA[2] * b


def compile_reader(tmpdir):
    source = Path(tmpdir) / "exr_rgb.cpp"
    binary = Path(tmpdir) / "exr_rgb"
    source.write_text(READER_SOURCE)
    subprocess.run(
        [os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-pthread",
         "-fno-fast-math", "-ffp-contract=off", "-I", str(ROOT / "third_party/tinyexr"),
         str(source), str(ROOT / "source/tinyexr_impl.cpp"), "-lz", "-o", str(binary)],
        check=True,
    )
    return binary


def read_exr(reader, path):
    raw = subprocess.check_output([str(reader), str(path)])
    if len(raw) < 8:
        raise ValueError(f"{path}: truncated EXR decode")
    width = int.from_bytes(raw[0:4], "little", signed=True)
    height = int.from_bytes(raw[4:8], "little", signed=True)
    payload = array.array("f")
    payload.frombytes(raw[8:])
    if sys.byteorder != "little":
        payload.byteswap()
    expected = width * height * 3
    if width <= 0 or height <= 0 or len(payload) != expected:
        raise ValueError(f"{path}: expected {expected} RGB floats, got {len(payload)}")
    return width, height, payload


def list_frames(directory, stem):
    directory = Path(directory)
    if not directory.is_dir():
        raise FileNotFoundError(f"not a directory: {directory}")
    found = {}
    for path in directory.iterdir():
        match = FRAME_RE.match(path.name)
        if not match:
            continue
        if stem is not None and match.group("stem") != stem:
            continue
        found[int(match.group("frame"))] = path
    if not found:
        hint = f" with stem {stem}" if stem else ""
        raise FileNotFoundError(f"no numbered EXRs{hint} in {directory}")
    numbers = sorted(found)
    if numbers != list(range(numbers[0], numbers[-1] + 1)):
        missing = [n for n in range(numbers[0], numbers[-1] + 1) if n not in found]
        raise FileNotFoundError(f"{directory}: missing frames {missing}")
    return [(n, found[n]) for n in numbers]


def load_sequence(reader, frames):
    display = []
    linear_means = []
    display_means = []
    size = None
    for number, path in frames:
        width, height, rgb = read_exr(reader, path)
        if size is None:
            size = (width, height)
        elif size != (width, height):
            raise ValueError(f"{path}: resolution {width}x{height} differs from {size[0]}x{size[1]}")
        pixels = width * height
        plane = array.array("d")
        linear_sum = 0.0
        display_sum = 0.0
        for i in range(pixels):
            r = rgb[3 * i]
            g = rgb[3 * i + 1]
            b = rgb[3 * i + 2]
            y = display_luma(r, g, b)
            plane.append(y)
            display_sum += y
            linear_sum += linear_luma(r, g, b)
        display.append(plane)
        display_means.append(display_sum / pixels)
        linear_means.append(linear_sum / pixels)
    return {
        "size": size,
        "display": display,
        "display_means": display_means,
        "linear_means": linear_means,
        "numbers": [n for n, _ in frames],
    }


def adjacent_metric(planes):
    if len(planes) < 2:
        raise ValueError("need at least two frames")
    pixels = len(planes[0])
    pair = []
    for a, b in zip(planes, planes[1:]):
        total = 0.0
        for i in range(pixels):
            total += abs(a[i] - b[i])
        pair.append(total / pixels)
    return pair, sum(pair) / len(pair)


def mean(values):
    return sum(values) / len(values)


def compare_pair(before, after, label):
    if before["numbers"] != after["numbers"]:
        raise ValueError(f"{label}: before/after frame numbers differ")
    if before["size"] != after["size"]:
        raise ValueError(f"{label}: before/after resolution differs")
    before_pairs, before_metric = adjacent_metric(before["display"])
    after_pairs, after_metric = adjacent_metric(after["display"])
    reduced = after_metric < before_metric
    reduction = (100.0 * (1.0 - after_metric / before_metric)
                 if before_metric else math.nan)
    return {
        "label": label,
        "frames": before["numbers"],
        "size": before["size"],
        "before_metric": before_metric,
        "after_metric": after_metric,
        "reduction_pct": reduction,
        "reduced": reduced,
        "before_pairs": before_pairs,
        "after_pairs": after_pairs,
        "before_display_mean": mean(before["display_means"]),
        "after_display_mean": mean(after["display_means"]),
        "before_linear_mean": mean(before["linear_means"]),
        "after_linear_mean": mean(after["linear_means"]),
        "before_linear_means": before["linear_means"],
        "after_linear_means": after["linear_means"],
        "before_display_means": before["display_means"],
        "after_display_means": after["display_means"],
    }


def print_table(rows, flicker_only):
    print("display space: renderer filmic luminance curve + sRGB encode")
    print("metric: mean adjacent-frame absolute display luminance difference")
    print("compare_temporal.py: no motion compensation and no second-difference metric")
    if flicker_only:
        print("reference: none; this check is flicker-only")
    print()
    header = (f"{'sequence':<28} {'before':>10} {'after':>10} {'reduce%':>9} "
              f"{'Ylin before':>12} {'Ylin after':>12} {'dYlin%':>8} "
              f"{'Ydisp before':>13} {'Ydisp after':>12} {'result':>6}")
    print(header)
    print("-" * len(header))
    for row in rows:
        dlin = (100.0 * (row["after_linear_mean"] / row["before_linear_mean"] - 1.0)
                if row["before_linear_mean"] else math.nan)
        result = "PASS" if row["reduced"] else "FAIL"
        print(f"{row['label']:<28} {row['before_metric']:10.6f} {row['after_metric']:10.6f} "
              f"{row['reduction_pct']:9.2f} {row['before_linear_mean']:12.6f} "
              f"{row['after_linear_mean']:12.6f} {dlin:8.3f} "
              f"{row['before_display_mean']:13.6f} {row['after_display_mean']:12.6f} "
              f"{result:>6}")
    print()
    for row in rows:
        print(f"{row['label']} frames {row['frames'][0]:04d}-{row['frames'][-1]:04d} "
              f"{row['size'][0]}x{row['size'][1]}")
        print("  before pairs " + " ".join(f"{v:.6f}" for v in row["before_pairs"]))
        print("  after  pairs " + " ".join(f"{v:.6f}" for v in row["after_pairs"]))
        print("  linear mean Y before " + " ".join(f"{v:.6f}" for v in row["before_linear_means"]))
        print("  linear mean Y after  " + " ".join(f"{v:.6f}" for v in row["after_linear_means"]))


def parse_args(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, action="append", default=[],
                        help="Directory of EXRs before temporal filtering")
    parser.add_argument("--after", type=Path, action="append", default=[],
                        help="Directory of EXRs after temporal filtering")
    parser.add_argument("--label", action="append", default=[],
                        help="Optional label for each before/after pair")
    parser.add_argument("--stem", default="frame",
                        help="EXR stem, default frame for frame.0000.exr")
    parser.add_argument("--reference", type=Path,
                        help="Optional higher-quality EXR directory; unused unless present")
    parser.add_argument("positional", nargs="*", type=Path,
                        help="Optional BEFORE AFTER directories")
    args = parser.parse_args(argv)
    if args.positional:
        if len(args.positional) != 2 or args.before or args.after:
            parser.error("pass either BEFORE AFTER or --before/--after pairs")
        args.before = [args.positional[0]]
        args.after = [args.positional[1]]
    if not args.before or len(args.before) != len(args.after):
        parser.error("need the same number of --before and --after directories")
    if args.label and len(args.label) != len(args.before):
        parser.error("--label count must match the number of pairs")
    if not args.label:
        args.label = [f"{b.name} -> {a.name}" for b, a in zip(args.before, args.after)]
    return args


def main(argv=None):
    args = parse_args(sys.argv[1:] if argv is None else argv)
    flicker_only = True
    if args.reference:
        if args.reference.is_dir() and any(args.reference.glob("*.exr")):
            flicker_only = False
            print(f"reference directory present: {args.reference}")
            print("this script still scores flicker; it does not treat the reference as a beauty target")
        else:
            print(f"reference {args.reference} has no EXRs; continuing flicker-only")
    rows = []
    with tempfile.TemporaryDirectory(prefix="vxr-temporal-flicker-") as tmp:
        reader = compile_reader(tmp)
        cache = {}

        def sequence(directory):
            key = str(Path(directory).resolve())
            if key not in cache:
                cache[key] = load_sequence(reader, list_frames(directory, args.stem))
            return cache[key]

        for before_dir, after_dir, label in zip(args.before, args.after, args.label):
            rows.append(compare_pair(sequence(before_dir), sequence(after_dir), label))
    print_table(rows, flicker_only)
    failed = [row["label"] for row in rows if not row["reduced"]]
    if failed:
        print("FAIL: temporal did not reduce adjacent-frame display flicker for: "
              + ", ".join(failed))
        return 1
    print("PASS: temporal reduced adjacent-frame display flicker for every pair")
    return 0


if __name__ == "__main__":
    sys.exit(main())
