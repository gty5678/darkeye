"""Check the fixed-open Metal capture matrix and print per-count GPU deltas."""
import argparse
import json
import math
from pathlib import Path

from qrhi3d_performance_report import CONTRACT_KEYS, validate_v2_document


LIMITS = {"ltc": 0.5, "pcss": 1.0, "gtao": 1.0, "discOptics": 0.5, "keyCoat": 0.5}
COUNTS = (1, 10, 100, 500, 1000)
VARIANTS = {"parent": (), "legacy": (), "ltc": ("ltc",), "pcss": ("pcss",),
            "gtao": ("gtao",), "disc-optics": ("discOptics",), "key-coat": ("keyCoat",),
            "combined": tuple(LIMITS)}


def check(condition, reason):
    if not condition:
        raise ValueError(reason)


def measure(row):
    samples = []
    peak = 0
    for run in row["rounds"]:
        native = run["metalCommandBuffer"]
        times = native["completedMs"]
        check(native["source"] == "MTLCommandBuffer GPUEndTime - GPUStartTime, MTLDevice currentAllocatedSize",
              "unknown GPU measurement source")
        check(native["submitted"] >= len(times) >= max(20, native["submitted"] * 0.95),
              "insufficient completed command buffers")
        check(all(math.isfinite(v) and v > 0 for v in times), "invalid GPU time")
        samples.extend(times)
        peak = max(peak, native["peakDeviceAllocatedBytes"])
    check(peak > 0, "missing Metal allocation data")
    return sorted(samples)[math.ceil(len(samples) * 0.95)-1], peak, len(samples)


def compare(directory):
    data = {key: json.loads((directory / (key + ".json")).read_text(encoding="utf-8"))
            for key in VARIANTS}
    base = data["legacy"]
    check(base["backend"] == "Metal" and base["scene"]["pose"] == "fixed-open", "unexpected scene")
    check(base["lighting"]["shadows"] and base["lighting"]["ao"], "PCF and SSAO required")
    metrics = {}
    for name, flags in VARIANTS.items():
        doc = data[name]
        rows, errors = validate_v2_document(doc, name)
        check(not errors and doc["passed"] and set(rows) == set(COUNTS), (name, errors))
        for key in CONTRACT_KEYS:
            if key != "lighting":
                check(doc[key] == base[key], (name, key))
        expected = dict(base["lighting"])
        for flag in LIMITS:
            if name == "parent":
                expected.pop(flag)
            else:
                expected[flag] = flag in flags
        if name == "parent":
            expected.pop("requestedButInactive")
        else:
            check(doc["build"]["commit"] == base["build"]["commit"] and not doc["build"]["dirty"],
                  (name, "inconsistent build"))
            check(not doc["lighting"]["requestedButInactive"], (name, "fallback"))
        check(doc["lighting"] == expected, (name, "unexpected lighting difference"))
        for count, row in rows.items():
            check((row["pixelWidth"], row["pixelHeight"], row["samples"]) == (1920, 1080, 4),
                  (name, count, "surface mismatch"))
            metrics[name, count] = (row, *measure(row))
    print("mode,count,samples,gpuP95Ms,deltaMs,limitMs,result,peakDeviceMiB,textureDeltaMiB,cpuP95Ms,intervalP95Ms")
    for name, flags in VARIANTS.items():
        for count in COUNTS:
            row, gpu, peak, samples = metrics[name, count]
            ref, baseline, _, _ = metrics["legacy", count]
            limit = min(2, baseline * 0.10) if name == "combined" else LIMITS[flags[0]] if flags else None
            delta = gpu - baseline
            memory = (row["textureEstimateBytes"] - ref["textureEstimateBytes"]) / 2**20
            result = "reference" if limit is None else "pass" if delta <= limit else "over"
            print(f"{name},{count},{samples},{gpu:.4f},{delta:.4f},{limit or 0:.4f},{result},"
                  f"{peak / 2**20:.3f},{memory:.4f},{row['p95CpuSubmissionMs']:.3f},"
                  f"{row['p95FrameIntervalMs']:.3f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    compare(parser.parse_args().directory)
