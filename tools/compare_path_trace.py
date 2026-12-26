#!/usr/bin/env python3
"""Compare two --path-trace dumps from near-identical dolly frames."""

import argparse
import json
import struct
from collections import Counter
from pathlib import Path

KIND = {0: "hit", 1: "miss", 2: "lobe", 3: "vis", 4: "ggx", 5: "sss", 6: "volume"}
EVENT = struct.Struct("<BBHIII")  # bounce, kind, flags, object, prim, draws
HASH_HEADER = struct.Struct("<4sIIIIIQ")
EVENT_HEADER = struct.Struct("<4sIIIIIII")


def read_hashes(path):
    data = Path(path).read_bytes()
    magic, version, width, height, samples, rng, seed = HASH_HEADER.unpack_from(data, 0)
    if magic != b"VXPT" or version != 1:
        raise ValueError(f"{path}: not a path-trace hash file")
    offset = HASH_HEADER.size
    count = width * height * samples
    hashes = struct.unpack_from("<" + "Q" * count, data, offset)
    offset += count * 8
    objects = struct.unpack_from("<" + "I" * count, data, offset)
    offset += count * 4
    prims = struct.unpack_from("<" + "I" * count, data, offset)
    return dict(width=width, height=height, samples=samples, rng=rng, seed=seed,
                hashes=hashes, objects=objects, prims=prims)


def read_events(path):
    data = Path(path).read_bytes()
    magic, version, x, y, w, h, samples, event_bytes = EVENT_HEADER.unpack_from(data, 0)
    if magic != b"VXPE" or version != 1 or event_bytes != EVENT.size:
        raise ValueError(f"{path}: not a path-trace event file")
    offset = EVENT_HEADER.size
    traces = []
    for _ in range(w * h * samples):
        (count,) = struct.unpack_from("<I", data, offset)
        offset += 4
        events = [EVENT.unpack_from(data, offset + i * EVENT.size) for i in range(count)]
        offset += count * EVENT.size
        traces.append(events)
    return dict(x=x, y=y, w=w, h=h, samples=samples, traces=traces)


def cause(event_a, event_b, prefix_draws_match):
    kinds = {e[1] for e in (event_a, event_b) if e}
    flags_or = 0
    objects = []
    plane = False
    bounce = 0
    for e in (event_a, event_b):
        if not e:
            continue
        flags_or |= e[2]
        objects.append(e[3])
        bounce = e[0]
        if e[1] == 0 and (e[2] & 1):
            plane = True
    if not prefix_draws_match:
        return "stream_shift"
    if 5 in kinds or 6 in kinds:
        return "scattering_walk"
    if 2 in kinds and (flags_or & 4):
        return "glass_refraction"
    if 4 in kinds or (2 in kinds and (flags_or & 2)):
        return "glossy_lobe"
    if plane or any(0x80000000 <= o < 0xffffff00 for o in objects):
        return "plane_hit"
    if 3 in kinds:
        return "shadow_visibility"
    if 0 in kinds or 1 in kinds:
        # A later hit or miss is a visibility change of a continuation ray.
        return "other" if bounce == 0 else "shadow_visibility"
    return "other"


def first_difference(a, b):
    n = min(len(a), len(b))
    for i in range(n):
        if a[i] != b[i]:
            return i, a[i], b[i], a[i][5] == b[i][5]
    if len(a) != len(b):
        prev_draws_match = True if n == 0 else a[n - 1][5] == b[n - 1][5]
        return n, a[n] if len(a) > n else None, b[n] if len(b) > n else None, prev_draws_match
    return None


def compare(before, after):
    ha, hb = read_hashes(before), read_hashes(after)
    if (ha["width"], ha["height"], ha["samples"]) != (hb["width"], hb["height"], hb["samples"]):
        raise ValueError("trace dimensions differ")
    matching = sum(x == y for x, y in zip(ha["hashes"], hb["hashes"]))
    total = len(ha["hashes"])
    pixel_match = 0
    samples = ha["samples"]
    pixels = ha["width"] * ha["height"]
    for p in range(pixels):
        sl = slice(p * samples, (p + 1) * samples)
        if ha["hashes"][sl] == hb["hashes"][sl]:
            pixel_match += 1
    first_hit_match = sum(x == y for x, y in zip(ha["objects"], hb["objects"]))
    report = dict(
        width=ha["width"], height=ha["height"], samples=samples,
        matching_samples=matching, total_samples=total,
        matching_share=matching / total if total else 0.0,
        matching_pixels=pixel_match, total_pixels=pixels,
        first_hit_match_share=first_hit_match / total if total else 0.0,
    )
    ea = read_events(Path(before).with_suffix(".events"))
    eb = read_events(Path(after).with_suffix(".events"))
    causes = Counter()
    first_bounce = Counter()
    first_kind = Counter()
    examples = []
    mismatches = 0
    stream_shift = 0
    genuine = 0
    for i, (ta, tb) in enumerate(zip(ea["traces"], eb["traces"])):
        if ta == tb:
            continue
        mismatches += 1
        diff = first_difference(ta, tb)
        if not diff:
            causes["other"] += 1
            continue
        index, eva, evb, draws_match = diff
        label = cause(eva, evb, draws_match)
        causes[label] += 1
        event = eva or evb
        first_bounce[int(event[0])] += 1
        first_kind[KIND.get(event[1], "other")] += 1
        if label == "stream_shift":
            stream_shift += 1
        else:
            genuine += 1
        if len(examples) < 12:
            pix = i // ea["samples"]
            sample = i % ea["samples"]
            examples.append(dict(
                x=ea["x"] + pix % ea["w"], y=ea["y"] + pix // ea["w"], sample=sample,
                event=index, cause=label, draws_match=draws_match,
                a=None if not eva else dict(bounce=eva[0], kind=KIND.get(eva[1]),
                                            flags=eva[2], object=eva[3], prim=eva[4], draws=eva[5]),
                b=None if not evb else dict(bounce=evb[0], kind=KIND.get(evb[1]),
                                            flags=evb[2], object=evb[3], prim=evb[4], draws=evb[5]),
            ))
    report.update(
        detail_rect=[ea["x"], ea["y"], ea["w"], ea["h"]],
        detail_mismatches=mismatches,
        causes=dict(causes),
        first_bounce={str(k): v for k, v in sorted(first_bounce.items())},
        first_kind=dict(first_kind),
        stream_shift_mismatches=stream_shift,
        genuine_mismatches=genuine,
        examples=examples,
    )
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path, help="frame 0 .hashes file")
    parser.add_argument("after", type=Path, help="frame 1 .hashes file")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    report = compare(args.before, args.after)
    text = json.dumps(report, indent=2)
    print(text)
    if args.output:
        args.output.write_text(text + "\n")


if __name__ == "__main__":
    main()
