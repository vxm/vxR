#!/usr/bin/env python3
"""Raw, first-hit-matched and reference error for two dolly frames."""

import argparse
import ast
import json
import struct
from pathlib import Path

HASH_HEADER = struct.Struct("<4sIIIIIQ")


def load_npy(path):
    data = Path(path).read_bytes()
    if data[:6] != b"\x93NUMPY":
        raise ValueError(f"{path}: not an npy file")
    header_len = struct.unpack_from("<H", data, 8)[0]
    header = ast.literal_eval(data[10:10 + header_len].decode("latin1"))
    shape = header["shape"]
    offset = 10 + header_len
    count = shape[0] * shape[1] * shape[2]
    values = struct.unpack_from("<" + "d" * count, data, offset)
    return shape, values


def luminance_at(values, i):
    return values[i] * 0.2126 + values[i + 1] * 0.7152 + values[i + 2] * 0.0722


def identical_share(shape, a, b):
    h, w, _ = shape
    same = 0
    for p in range(h * w):
        i = 3 * p
        if a[i] == b[i] and a[i + 1] == b[i + 1] and a[i + 2] == b[i + 2]:
            same += 1
    return same / (h * w)


def relative_mad(shape, a, b):
    h, w, _ = shape
    num = den = 0.0
    for p in range(h * w):
        i = 3 * p
        la, lb = luminance_at(a, i), luminance_at(b, i)
        num += abs(la - lb)
        den += abs(la)
    return 100.0 * num / max(den, 1e-12)


def rmse(a, b):
    return (sum((x - y) ** 2 for x, y in zip(a, b)) / len(a)) ** 0.5


def read_objects(path):
    data = Path(path).read_bytes()
    magic, version, width, height, samples, rng, seed = HASH_HEADER.unpack_from(data, 0)
    offset = HASH_HEADER.size + width * height * samples * 8
    count = width * height * samples
    objects = struct.unpack_from("<" + "I" * count, data, offset)
    return width, height, samples, objects


def matched_mad(shape, a, b, objects_a, objects_b, samples):
    h, w, _ = shape
    num = den = 0.0
    matched = 0
    for p in range(h * w):
        if objects_a[p * samples] != objects_b[p * samples]:
            continue
        matched += 1
        i = 3 * p
        la, lb = luminance_at(a, i), luminance_at(b, i)
        num += abs(la - lb)
        den += abs(la)
    if not matched:
        return None, 0.0
    return 100.0 * num / max(den, 1e-12), matched / (h * w)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frame0", type=Path, required=True)
    parser.add_argument("--frame1", type=Path, required=True)
    parser.add_argument("--trace0", type=Path)
    parser.add_argument("--trace1", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    shape, a = load_npy(args.frame0)
    shape1, b = load_npy(args.frame1)
    if shape != shape1:
        raise ValueError("frame shapes differ")
    report = dict(
        identical_pixel_share=identical_share(shape, a, b),
        relative_mad_pct=relative_mad(shape, a, b),
        rmse=rmse(a, b),
    )
    if args.trace0 and args.trace1:
        _, _, samples, oa = read_objects(args.trace0)
        _, _, _, ob = read_objects(args.trace1)
        mad, share = matched_mad(shape, a, b, oa, ob, samples)
        report["matched_first_hit_share"] = share
        report["matched_relative_mad_pct"] = mad
    if args.reference:
        _, ref = load_npy(args.reference)
        report["reference_rmse"] = rmse(a, ref)
        report["reference_relative_mad_pct"] = relative_mad(shape, ref, a)
    text = json.dumps(report, indent=2)
    print(text)
    if args.output:
        args.output.write_text(text + "\n")


if __name__ == "__main__":
    main()
